#include "app/project/maker_sdk_adapter.h"

#include <QCborStreamReader>
#include <QCborValue>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QThread>
#include <QUuid>

namespace cavo::project {
namespace {

template<typename Function>
bool resolve(QLibrary &library, const char *symbol, Function &function)
{
    function = reinterpret_cast<Function>(library.resolve(symbol));
    return function != nullptr;
}

QString statusCode(maker_status status)
{
    switch (status) {
    case MAKER_STATUS_INVALID_ARGUMENT: return QStringLiteral("invalid_argument");
    case MAKER_STATUS_NOT_FOUND: return QStringLiteral("not_found");
    case MAKER_STATUS_CONFLICT: return QStringLiteral("revision_conflict");
    case MAKER_STATUS_INVALID_PROJECT: return QStringLiteral("invalid_project");
    case MAKER_STATUS_IO: return QStringLiteral("io_error");
    case MAKER_STATUS_UNSUPPORTED: return QStringLiteral("unsupported");
    case MAKER_STATUS_BUSY: return QStringLiteral("busy");
    case MAKER_STATUS_CANCELLED: return QStringLiteral("cancelled");
    default: return QStringLiteral("internal");
    }
}

} // namespace

MakerSdkAdapter::MakerSdkAdapter(QString libraryPath) : m_library(std::move(libraryPath))
{
    m_library.setLoadHints(QLibrary::PreventUnloadHint);
    load();
}

MakerSdkAdapter::~MakerSdkAdapter()
{
    if (m_task && m_taskCancel)
        m_taskCancel(m_task);
    for (int attempt = 0; m_task && attempt < 5000; ++attempt) {
        releaseTask();
        if (m_task)
            QThread::msleep(1);
    }
    releaseProject();
    if (m_sdk && m_sdkRelease)
        m_sdkRelease(m_sdk);
}

bool MakerSdkAdapter::available() const
{
    return m_library.isLoaded() && m_abiVersion == MAKER_ABI_VERSION;
}

QString MakerSdkAdapter::providerName() const
{
    if (available())
        return QStringLiteral("maker-sdk ABI %1.%2")
            .arg(m_abiVersion >> 16).arg(m_abiVersion & 0xffffu);
    return m_loadError.isEmpty() ? QStringLiteral("maker-sdk 不可用") : m_loadError;
}

std::uint32_t MakerSdkAdapter::abiVersion() const { return m_abiVersion; }

PortResult MakerSdkAdapter::createProject(const QString &directory)
{
    return openProject(directory, true);
}

PortResult MakerSdkAdapter::openProject(const QString &directory, bool create)
{
    if (!ensureSdk())
        return PortResult::failure(QStringLiteral("sdk_unavailable"), providerName());
    if (m_task)
        return PortResult::failure(QStringLiteral("busy"), QStringLiteral("maker-sdk 后台任务仍在运行"));
    const auto request = QJsonDocument(QJsonObject{{QStringLiteral("schemaVersion"), 1},
                                                    {QStringLiteral("root"), directory},
                                                    {QStringLiteral("create"), create}})
                             .toJson(QJsonDocument::Compact);
    maker_project *nextProject = nullptr;
    maker_buffer output{};
    const auto status = m_projectOpen(m_sdk, bytes(request), &nextProject, &output);
    auto result = jsonResult(status, output);
    if (!result.ok) {
        if (nextProject)
            m_projectRelease(nextProject);
        return result;
    }
    releaseProject();
    m_project = nextProject;
    return result;
}

PortResult MakerSdkAdapter::applyCommands(std::uint64_t expectedRevision, const QJsonObject &batch)
{
    if (!m_project)
        return PortResult::failure(QStringLiteral("no_project"), QStringLiteral("尚未打开 maker-sdk 工程"));
    auto request = batch;
    request[QStringLiteral("schemaVersion")] = 1;
    request[QStringLiteral("expectedRevision")] = static_cast<qint64>(expectedRevision);
    const auto requestBytes = QJsonDocument(request).toJson(QJsonDocument::Compact);
    maker_buffer output{};
    const auto status = m_projectApply(m_project, bytes(requestBytes), &output);
    return jsonResult(status, output);
}

PortResult MakerSdkAdapter::snapshot()
{
    if (!m_project)
        return PortResult::failure(QStringLiteral("no_project"), QStringLiteral("尚未打开 maker-sdk 工程"));
    maker_buffer output{};
    return jsonResult(m_projectScene(m_project, &output), output);
}

PortResult MakerSdkAdapter::checkProject()
{
    if (!m_project)
        return PortResult::failure(QStringLiteral("no_project"), QStringLiteral("尚未打开 maker-sdk 工程"));
    maker_buffer output{};
    return jsonResult(m_projectCheck(m_project, &output), output);
}

PortResult MakerSdkAdapter::refreshProject(std::uint64_t expectedRevision,
                                           const QString &workspaceBaseToken)
{
    return projectRequest(m_projectRefresh,
                          {{QStringLiteral("schemaVersion"), 1},
                           {QStringLiteral("expectedRevision"), static_cast<qint64>(expectedRevision)},
                           {QStringLiteral("workspaceBaseToken"), workspaceBaseToken}});
}

PortResult MakerSdkAdapter::saveProject(std::uint64_t expectedRevision)
{
    return projectRequest(m_projectSave,
                          {{QStringLiteral("schemaVersion"), 1},
                           {QStringLiteral("expectedRevision"), static_cast<qint64>(expectedRevision)}});
}

PortResult MakerSdkAdapter::checkoutProject(std::uint64_t expectedRevision)
{
    return projectRequest(m_projectCheckout,
                          {{QStringLiteral("schemaVersion"), 1},
                           {QStringLiteral("expectedRevision"), static_cast<qint64>(expectedRevision)}});
}

PortResult MakerSdkAdapter::addText(std::uint64_t expectedRevision, const QString &content,
                                    const QString &fontPath, const QString &postscriptName)
{
    if (content.trimmed().isEmpty() || postscriptName.trimmed().isEmpty())
        return PortResult::failure(QStringLiteral("invalid_argument"),
                                   QStringLiteral("文字内容与字体名称不能为空"));
    auto font = importAsset(expectedRevision, fontPath, QStringLiteral("font/ttf"),
                            QStringLiteral("font"));
    if (!font.ok)
        return font;
    const auto revision = static_cast<std::uint64_t>(
        font.payload.value(QStringLiteral("revision")).toInteger(expectedRevision));
    const auto assetHash = font.payload.value(QStringLiteral("assetHash")).toString();
    if (assetHash.isEmpty())
        return PortResult::failure(QStringLiteral("invalid_result"),
                                   QStringLiteral("maker-sdk 字体导入未返回资产摘要"));

    const QJsonObject request{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("sourceRevision"), static_cast<qint64>(revision)},
        {QStringLiteral("content"), content},
        {QStringLiteral("fontRef"), QJsonObject{{QStringLiteral("assetHash"), assetHash},
                                                 {QStringLiteral("postscriptName"), postscriptName},
                                                 {QStringLiteral("faceIndex"), 0}}},
        {QStringLiteral("sizeMm"), 12.0},
        {QStringLiteral("lineHeight"), 1.2},
        {QStringLiteral("letterSpacingMm"), 0.2},
        {QStringLiteral("alignment"), QStringLiteral("start")},
        {QStringLiteral("direction"), QStringLiteral("auto")},
        {QStringLiteral("language"), QStringLiteral("zh-CN")},
        {QStringLiteral("fillRule"), QStringLiteral("nonzero")}};
    const auto requestBytes = QJsonDocument(request).toJson(QJsonDocument::Compact);
    const auto startStatus = m_startShapeText(m_project, bytes(requestBytes), &m_task);
    if (startStatus != MAKER_STATUS_OK)
        return failure(startStatus);
    m_taskKind = TaskKind::Json;
    auto shaped = runJsonTask();
    if (!shaped.ok)
        return shaped;
    if (shaped.payload.value(QStringLiteral("stale")).toBool())
        return PortResult::failure(QStringLiteral("revision_conflict"),
                                   QStringLiteral("文字轮廓生成期间工程修订已变化"));
    auto object = shaped.payload.value(QStringLiteral("text")).toObject();
    if (object.value(QStringLiteral("kind")).toString() != QStringLiteral("text"))
        return PortResult::failure(QStringLiteral("invalid_result"),
                                   QStringLiteral("maker-sdk 未返回有效文字对象"));
    const auto objectId = QStringLiteral("text-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    object.insert(QStringLiteral("id"), objectId);
    object.insert(QStringLiteral("layerId"), QStringLiteral("layer-default"));
    object.insert(QStringLiteral("name"), content.left(32));
    object.insert(QStringLiteral("transform"), QJsonArray{1.0, 0.0, 0.0, 1.0, 48.0, 56.0});
    object.insert(QStringLiteral("output"), true);
    object.insert(QStringLiteral("laser"),
                  QJsonObject{{QStringLiteral("mode"), QStringLiteral("engraveFill")},
                              {QStringLiteral("powerPercent"), 18.0},
                              {QStringLiteral("feedMmMin"), 1200.0},
                              {QStringLiteral("repeat"), 1},
                              {QStringLiteral("airAssist"), false},
                              {QStringLiteral("lineIntervalMm"), 0.2}});
    object.insert(QStringLiteral("extensions"), QJsonObject{});
    auto applied = applyCommands(
        revision, {{QStringLiteral("edits"),
                    QJsonArray{QJsonObject{{QStringLiteral("kind"), QStringLiteral("addObject")},
                                           {QStringLiteral("object"), object}}}}});
    if (applied.ok)
        applied.payload.insert(QStringLiteral("sceneObjectId"), objectId);
    return applied;
}

PortResult MakerSdkAdapter::importImage(std::uint64_t expectedRevision, const QString &path,
                                        const QString &mimeType, double widthMm, double heightMm)
{
    if (mimeType.trimmed().isEmpty() || widthMm <= 0.0 || heightMm <= 0.0)
        return PortResult::failure(QStringLiteral("invalid_argument"),
                                   QStringLiteral("图片 MIME 与毫米尺寸无效"));
    auto imported = importAsset(expectedRevision, path, mimeType, QStringLiteral("source-image"));
    if (!imported.ok)
        return imported;
    const auto revision = static_cast<std::uint64_t>(
        imported.payload.value(QStringLiteral("revision")).toInteger(expectedRevision));
    const auto assetHash = imported.payload.value(QStringLiteral("assetHash")).toString();
    if (assetHash.isEmpty())
        return PortResult::failure(QStringLiteral("invalid_result"),
                                   QStringLiteral("maker-sdk 图片导入未返回资产摘要"));
    const auto objectId = QStringLiteral("image-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QJsonObject object{
        {QStringLiteral("id"), objectId},
        {QStringLiteral("layerId"), QStringLiteral("layer-default")},
        {QStringLiteral("name"), QFileInfo(path).fileName()},
        {QStringLiteral("transform"), QJsonArray{1.0, 0.0, 0.0, 1.0, 48.0, 48.0}},
        {QStringLiteral("output"), true},
        {QStringLiteral("kind"), QStringLiteral("image")},
        {QStringLiteral("assetHash"), assetHash},
        {QStringLiteral("widthMm"), widthMm},
        {QStringLiteral("heightMm"), heightMm},
        {QStringLiteral("adjustments"),
         QJsonObject{{QStringLiteral("cropNormalized"), QJsonValue::Null},
                     {QStringLiteral("brightness"), 0.0},
                     {QStringLiteral("contrast"), 0.0},
                     {QStringLiteral("gamma"), 1.0},
                     {QStringLiteral("grayscale"), false},
                     {QStringLiteral("invert"), false}}},
        {QStringLiteral("laser"),
         QJsonObject{{QStringLiteral("mode"), QStringLiteral("raster")},
                     {QStringLiteral("powerPercent"), 22.0},
                     {QStringLiteral("feedMmMin"), 1000.0},
                     {QStringLiteral("repeat"), 1},
                     {QStringLiteral("airAssist"), false},
                     {QStringLiteral("lineIntervalMm"), 0.2}}},
        {QStringLiteral("extensions"), QJsonObject{}}};
    auto applied = applyCommands(
        revision, {{QStringLiteral("edits"),
                    QJsonArray{QJsonObject{{QStringLiteral("kind"), QStringLiteral("addObject")},
                                           {QStringLiteral("object"), object}}}}});
    if (applied.ok) {
        applied.payload.insert(QStringLiteral("sceneObjectId"), objectId);
        applied.payload.insert(QStringLiteral("assetHash"), assetHash);
    }
    return applied;
}

PortResult MakerSdkAdapter::importAsset(std::uint64_t expectedRevision, const QString &path,
                                        const QString &mimeType, const QString &purpose)
{
    if (!m_project)
        return PortResult::failure(QStringLiteral("no_project"), QStringLiteral("尚未打开 maker-sdk 工程"));
    if (m_task)
        return PortResult::failure(QStringLiteral("busy"), QStringLiteral("已有 maker-sdk 后台任务正在运行"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0
        || file.size() > 256LL * 1024 * 1024) {
        return PortResult::failure(QStringLiteral("asset_file_invalid"),
                                   QStringLiteral("导入资产不可读、为空或超过 256 MiB"));
    }
    const auto data = file.readAll();
    if (data.size() != file.size())
        return PortResult::failure(QStringLiteral("asset_file_read"),
                                   QStringLiteral("未能完整读取导入资产"));
    const QJsonObject request{{QStringLiteral("schemaVersion"), 1},
                              {QStringLiteral("expectedRevision"), static_cast<qint64>(expectedRevision)},
                              {QStringLiteral("name"), QFileInfo(path).fileName()},
                              {QStringLiteral("mime"), mimeType},
                              {QStringLiteral("purpose"), purpose}};
    const auto requestBytes = QJsonDocument(request).toJson(QJsonDocument::Compact);
    const auto status = m_startImportAsset(m_project, bytes(requestBytes), bytes(data), &m_task);
    if (status != MAKER_STATUS_OK)
        return failure(status);
    m_taskKind = TaskKind::Json;
    return runJsonTask();
}

PortResult MakerSdkAdapter::runJsonTask()
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 60000) {
        maker_buffer output{};
        auto polled = jsonResult(m_taskPoll(m_task, &output), output);
        if (!polled.ok)
            return polled;
        const auto state = polled.payload.value(QStringLiteral("state")).toString();
        if (state == QStringLiteral("queued") || state == QStringLiteral("running")) {
            QThread::msleep(2);
            continue;
        }
        if (state != QStringLiteral("succeeded")) {
            const auto message = polled.payload.value(QStringLiteral("error")).toString(state);
            releaseTask();
            m_taskKind = TaskKind::None;
            return PortResult::failure(state.isEmpty() ? QStringLiteral("task_failed") : state,
                                       message);
        }
        maker_buffer resultBuffer{};
        auto result = jsonResult(m_taskTakeJsonResult(m_task, &resultBuffer), resultBuffer);
        releaseTask();
        m_taskKind = TaskKind::None;
        return result;
    }
    m_taskCancel(m_task);
    for (int attempt = 0; m_task && attempt < 5000; ++attempt) {
        maker_buffer ignored{};
        const auto status = m_taskPoll(m_task, &ignored);
        if (ignored.ptr)
            m_bufferFree(m_sdk, &ignored);
        releaseTask();
        if (m_task && status == MAKER_STATUS_OK)
            QThread::msleep(1);
    }
    m_taskKind = TaskKind::None;
    return PortResult::failure(QStringLiteral("task_timeout"),
                               QStringLiteral("maker-sdk 后台任务超时"));
}

PortResult MakerSdkAdapter::projectRequest(ProjectRequestFn function, const QJsonObject &request)
{
    if (!m_project)
        return PortResult::failure(QStringLiteral("no_project"), QStringLiteral("尚未打开 maker-sdk 工程"));
    const auto requestBytes = QJsonDocument(request).toJson(QJsonDocument::Compact);
    maker_buffer output{};
    return jsonResult(function(m_project, bytes(requestBytes), &output), output);
}

PortResult MakerSdkAdapter::startCam(std::uint64_t revision, const QJsonObject &context)
{
    if (!m_project)
        return PortResult::failure(QStringLiteral("no_project"), QStringLiteral("尚未打开 maker-sdk 工程"));
    if (m_task)
        return PortResult::failure(QStringLiteral("busy"), QStringLiteral("已有 CAM 任务正在运行"));
    const auto profileId = context.value(QStringLiteral("profileId")).toString(QStringLiteral("cavo-virtual-c-v1"));
    const auto profileVersion = context.value(QStringLiteral("profileVersion")).toString(QStringLiteral("1"));
    QJsonObject request{{QStringLiteral("schemaVersion"), 1},
                        {QStringLiteral("sourceRevision"), static_cast<qint64>(revision)},
                        {QStringLiteral("machineProfile"), QJsonObject{{QStringLiteral("id"), profileId},
                                                                       {QStringLiteral("version"), profileVersion}}},
                        {QStringLiteral("toleranceMm"), context.value(QStringLiteral("toleranceMm")).toDouble(0.05)}};
    const auto requestBytes = QJsonDocument(request).toJson(QJsonDocument::Compact);
    const auto status = m_startCam(m_project, bytes(requestBytes), &m_task);
    if (status != MAKER_STATUS_OK)
        return failure(status);
    m_taskKind = TaskKind::Cam;
    m_taskPath = context.value(QStringLiteral("jobOutputPath")).toString();
    return PortResult::success({{QStringLiteral("state"), QStringLiteral("running")}});
}

PortResult MakerSdkAdapter::pollCam()
{
    if (!m_task || m_taskKind != TaskKind::Cam)
        return PortResult::failure(QStringLiteral("no_task"), QStringLiteral("没有 CAM 任务"));
    maker_buffer output{};
    auto result = jsonResult(m_taskPoll(m_task, &output), output);
    if (!result.ok)
        return result;
    const auto state = result.payload.value(QStringLiteral("state")).toString();
    if (state == QStringLiteral("succeeded")) {
        maker_buffer planBuffer{};
        auto plan = jsonResult(m_taskTakePlan(m_task, &planBuffer), planBuffer);
        if (!plan.ok) {
            releaseTask();
            m_taskKind = TaskKind::None;
            m_taskPath.clear();
            return plan;
        }
        result.payload[QStringLiteral("plan")] = plan.payload;
        result.payload[QStringLiteral("planId")] = result.payload.value(QStringLiteral("planHash"));
        const auto preview = takePreview(result.payload);
        if (!preview.ok) {
            releaseTask();
            m_taskKind = TaskKind::None;
            m_taskPath.clear();
            return preview;
        }
        const auto job = takeJobArtifact(m_taskPath, result.payload);
        if (!job.ok) {
            releaseTask();
            m_taskKind = TaskKind::None;
            m_taskPath.clear();
            return job;
        }
        releaseTask();
        m_taskKind = TaskKind::None;
        m_taskPath.clear();
    } else if (state == QStringLiteral("failed") || state == QStringLiteral("cancelled")) {
        releaseTask();
        m_taskKind = TaskKind::None;
        m_taskPath.clear();
    }
    return result;
}

PortResult MakerSdkAdapter::cancelCam()
{
    if (!m_task)
        return PortResult::success();
    if (m_taskKind != TaskKind::Cam)
        return PortResult::failure(QStringLiteral("busy"), QStringLiteral("当前运行的不是 CAM 任务"));
    const auto status = m_taskCancel(m_task);
    return status == MAKER_STATUS_OK ? PortResult::success() : failure(status);
}

PortResult MakerSdkAdapter::startExportArchive(const QString &destination)
{
    if (!m_project)
        return PortResult::failure(QStringLiteral("no_project"), QStringLiteral("尚未打开 maker-sdk 工程"));
    if (m_task)
        return PortResult::failure(QStringLiteral("busy"), QStringLiteral("已有 maker-sdk 后台任务正在运行"));
    const auto request = QJsonDocument(QJsonObject{{QStringLiteral("schemaVersion"), 1},
                                                    {QStringLiteral("destination"), destination}})
                             .toJson(QJsonDocument::Compact);
    const auto status = m_startExportArchive(m_project, bytes(request), &m_task);
    if (status != MAKER_STATUS_OK)
        return failure(status);
    m_taskKind = TaskKind::ExportArchive;
    m_taskPath = destination;
    return PortResult::success({{QStringLiteral("state"), QStringLiteral("running")}});
}

PortResult MakerSdkAdapter::startImportArchive(const QString &archive, const QString &root)
{
    if (!ensureSdk())
        return PortResult::failure(QStringLiteral("sdk_unavailable"), providerName());
    if (m_task)
        return PortResult::failure(QStringLiteral("busy"), QStringLiteral("已有 maker-sdk 后台任务正在运行"));
    const auto request = QJsonDocument(QJsonObject{{QStringLiteral("schemaVersion"), 1},
                                                    {QStringLiteral("archive"), archive},
                                                    {QStringLiteral("root"), root}})
                             .toJson(QJsonDocument::Compact);
    const auto status = m_startImportArchive(m_sdk, bytes(request), &m_task);
    if (status != MAKER_STATUS_OK)
        return failure(status);
    m_taskKind = TaskKind::ImportArchive;
    m_taskPath = archive;
    m_importRoot = root;
    return PortResult::success({{QStringLiteral("state"), QStringLiteral("running")}});
}

PortResult MakerSdkAdapter::pollArchive()
{
    if (!m_task || (m_taskKind != TaskKind::ExportArchive && m_taskKind != TaskKind::ImportArchive))
        return PortResult::failure(QStringLiteral("no_task"), QStringLiteral("没有归档任务"));
    maker_buffer output{};
    auto result = jsonResult(m_taskPoll(m_task, &output), output);
    if (!result.ok)
        return result;
    const auto state = result.payload.value(QStringLiteral("state")).toString();
    if (state == QStringLiteral("running") || state == QStringLiteral("queued"))
        return result;

    const auto completedKind = m_taskKind;
    const auto completedPath = m_taskPath;
    const auto importedRoot = m_importRoot;
    releaseTask();
    m_taskKind = TaskKind::None;
    m_taskPath.clear();
    m_importRoot.clear();
    if (state != QStringLiteral("succeeded"))
        return result;
    if (completedKind == TaskKind::ExportArchive)
        return archivePayload(completedPath);

    auto opened = openProject(importedRoot, false);
    if (opened.ok) {
        opened.payload[QStringLiteral("state")] = QStringLiteral("succeeded");
        opened.payload[QStringLiteral("operation")] = QStringLiteral("importArchive");
        opened.payload[QStringLiteral("archivePath")] = completedPath;
        opened.payload[QStringLiteral("root")] = importedRoot;
    }
    return opened;
}

PortResult MakerSdkAdapter::cancelArchive()
{
    if (!m_task)
        return PortResult::success();
    if (m_taskKind != TaskKind::ExportArchive && m_taskKind != TaskKind::ImportArchive)
        return PortResult::failure(QStringLiteral("busy"), QStringLiteral("当前运行的不是归档任务"));
    const auto status = m_taskCancel(m_task);
    return status == MAKER_STATUS_OK ? PortResult::success() : failure(status);
}

PortResult MakerSdkAdapter::archivePayload(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return PortResult::failure(QStringLiteral("io_error"), QStringLiteral("无法读取导出的工程归档"));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd())
        hash.addData(file.read(1024 * 1024));
    const auto size = file.size();
    return PortResult::success({{QStringLiteral("state"), QStringLiteral("succeeded")},
                                {QStringLiteral("operation"), QStringLiteral("exportArchive")},
                                {QStringLiteral("archivePath"), path},
                                {QStringLiteral("sha256"), QString::fromLatin1(hash.result().toHex())},
                                {QStringLiteral("sizeBytes"), size},
                                {QStringLiteral("formatVersion"), 3}});
}

PortResult MakerSdkAdapter::readTaskReader(TaskTakeReaderFn takeReader, QByteArray &output,
                                           qint64 maximumBytes)
{
    maker_reader *reader = nullptr;
    const auto takeStatus = takeReader(m_task, &reader);
    if (takeStatus != MAKER_STATUS_OK || !reader)
        return failure(takeStatus);
    QByteArray chunk(64 * 1024, Qt::Uninitialized);
    for (;;) {
        size_t count = 0;
        const maker_mut_bytes destination{
            reinterpret_cast<std::uint8_t *>(chunk.data()), static_cast<size_t>(chunk.size())};
        const auto readStatus = m_readerRead(reader, destination, &count);
        if (readStatus != MAKER_STATUS_OK) {
            m_readerRelease(reader);
            return failure(readStatus);
        }
        if (count == 0)
            break;
        if (count > static_cast<size_t>(chunk.size())
            || output.size() + static_cast<qint64>(count) > maximumBytes) {
            m_readerRelease(reader);
            return PortResult::failure(QStringLiteral("reader_limit"),
                                       QStringLiteral("maker-sdk reader 超过宿主大小限制"));
        }
        output.append(chunk.constData(), static_cast<qsizetype>(count));
    }
    const auto releaseStatus = m_readerRelease(reader);
    return releaseStatus == MAKER_STATUS_OK ? PortResult::success() : failure(releaseStatus);
}

PortResult MakerSdkAdapter::takePreview(QJsonObject &payload)
{
    QByteArray bytes;
    const auto read = readTaskReader(m_taskTakePreviewReader, bytes, 64LL * 1024 * 1024);
    if (!read.ok)
        return read;
    if (bytes.isEmpty())
        return PortResult::failure(QStringLiteral("preview_empty"),
                                   QStringLiteral("maker-sdk CAM 预览为空"));

    qsizetype offset = 0;
    const auto readValue = [&bytes, &offset](QCborValue &value) {
        QCborStreamReader reader(bytes.constData() + offset, bytes.size() - offset);
        value = QCborValue::fromCbor(reader);
        const auto consumed = reader.currentOffset();
        if (reader.lastError() != QCborError::NoError || consumed <= 0)
            return false;
        offset += static_cast<qsizetype>(consumed);
        return true;
    };
    QCborValue headerValue;
    if (!readValue(headerValue) || !headerValue.isMap())
        return PortResult::failure(QStringLiteral("preview_invalid"),
                                   QStringLiteral("maker-sdk CAM 预览头不是有效 CBOR map"));
    const auto header = headerValue.toJsonValue().toObject();
    if (header.value(QStringLiteral("schemaVersion")).toInt() != 1
        || header.value(QStringLiteral("planHash")).toString()
            != payload.value(QStringLiteral("planHash")).toString()) {
        return PortResult::failure(QStringLiteral("preview_mismatch"),
                                   QStringLiteral("CAM 预览与加工计划不匹配"));
    }

    QJsonArray segments;
    QJsonArray rasterRows;
    while (offset < bytes.size()) {
        QCborValue batchValue;
        if (!readValue(batchValue) || !batchValue.isMap()) {
            return PortResult::failure(QStringLiteral("preview_invalid"),
                                       QStringLiteral("maker-sdk CAM 预览批次无效"));
        }
        const auto batch = batchValue.toJsonValue().toObject();
        for (const auto &segment : batch.value(QStringLiteral("segments")).toArray())
            segments.append(segment);
        for (const auto &row : batch.value(QStringLiteral("rasterRows")).toArray())
            rasterRows.append(row);
    }
    payload.insert(QStringLiteral("preview"),
                   QJsonObject{{QStringLiteral("mediaType"),
                                QStringLiteral("application/vnd.cavo.preview+cbor-seq;version=1")},
                               {QStringLiteral("byteSize"), bytes.size()},
                               {QStringLiteral("header"), header},
                               {QStringLiteral("segments"), segments},
                               {QStringLiteral("rasterRows"), rasterRows}});
    return PortResult::success();
}

PortResult MakerSdkAdapter::takeJobArtifact(const QString &path, QJsonObject &payload)
{
    if (path.isEmpty())
        return PortResult::failure(QStringLiteral("job_path_required"),
                                   QStringLiteral("CAM 请求缺少受控 JobArtifact 输出路径"));
    maker_reader *reader = nullptr;
    const auto takeStatus = m_taskTakeJobReader(m_task, &reader);
    if (takeStatus != MAKER_STATUS_OK || !reader)
        return failure(takeStatus);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        m_readerRelease(reader);
        return PortResult::failure(QStringLiteral("io_error"),
                                   QStringLiteral("无法创建 JobArtifact 输出文件"));
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray chunk(64 * 1024, Qt::Uninitialized);
    qint64 total = 0;
    for (;;) {
        size_t count = 0;
        const maker_mut_bytes destination{
            reinterpret_cast<std::uint8_t *>(chunk.data()), static_cast<size_t>(chunk.size())};
        const auto readStatus = m_readerRead(reader, destination, &count);
        if (readStatus != MAKER_STATUS_OK) {
            m_readerRelease(reader);
            file.cancelWriting();
            return failure(readStatus);
        }
        if (count == 0)
            break;
        if (count > static_cast<size_t>(chunk.size())
            || file.write(chunk.constData(), static_cast<qint64>(count)) != static_cast<qint64>(count)) {
            m_readerRelease(reader);
            file.cancelWriting();
            return PortResult::failure(QStringLiteral("io_error"),
                                       QStringLiteral("无法完整写入 JobArtifact"));
        }
        hash.addData(QByteArrayView(chunk.constData(), static_cast<qsizetype>(count)));
        total += static_cast<qint64>(count);
    }
    const auto releaseStatus = m_readerRelease(reader);
    if (releaseStatus != MAKER_STATUS_OK) {
        file.cancelWriting();
        return failure(releaseStatus);
    }
    if (total <= 0 || !file.commit())
        return PortResult::failure(QStringLiteral("io_error"),
                                   QStringLiteral("JobArtifact 为空或无法原子提交"));
    const auto expectedBytes = payload.value(QStringLiteral("jobBytes")).toInteger();
    if (expectedBytes > 0 && total != expectedBytes) {
        QFile::remove(path);
        return PortResult::failure(QStringLiteral("job_size_mismatch"),
                                   QStringLiteral("JobArtifact reader 字节数与 maker-sdk 元数据不一致"));
    }
    payload.insert(QStringLiteral("jobPath"), path);
    payload.insert(QStringLiteral("jobSizeBytes"), total);
    payload.insert(QStringLiteral("jobSha256"), QString::fromLatin1(hash.result().toHex()));
    return PortResult::success();
}

bool MakerSdkAdapter::load()
{
    if (!m_library.load()) {
        m_loadError = m_library.errorString();
        return false;
    }
    const auto valid = resolve(m_library, "maker_abi_version", m_getAbiVersion)
        && resolve(m_library, "maker_sdk_create", m_sdkCreate)
        && resolve(m_library, "maker_sdk_release", m_sdkRelease)
        && resolve(m_library, "maker_project_open", m_projectOpen)
        && resolve(m_library, "maker_project_release", m_projectRelease)
        && resolve(m_library, "maker_project_scene", m_projectScene)
        && resolve(m_library, "maker_project_check", m_projectCheck)
        && resolve(m_library, "maker_project_refresh", m_projectRefresh)
        && resolve(m_library, "maker_project_apply", m_projectApply)
        && resolve(m_library, "maker_project_save", m_projectSave)
        && resolve(m_library, "maker_project_checkout", m_projectCheckout)
        && resolve(m_library, "maker_project_start_cam", m_startCam)
        && resolve(m_library, "maker_project_start_shape_text", m_startShapeText)
        && resolve(m_library, "maker_project_start_import_asset", m_startImportAsset)
        && resolve(m_library, "maker_project_start_export_archive", m_startExportArchive)
        && resolve(m_library, "maker_sdk_start_import_archive", m_startImportArchive)
        && resolve(m_library, "maker_task_poll", m_taskPoll)
        && resolve(m_library, "maker_task_cancel", m_taskCancel)
        && resolve(m_library, "maker_task_take_plan", m_taskTakePlan)
        && resolve(m_library, "maker_task_take_json_result", m_taskTakeJsonResult)
        && resolve(m_library, "maker_task_take_preview_reader", m_taskTakePreviewReader)
        && resolve(m_library, "maker_task_take_job_reader", m_taskTakeJobReader)
        && resolve(m_library, "maker_reader_read", m_readerRead)
        && resolve(m_library, "maker_reader_release", m_readerRelease)
        && resolve(m_library, "maker_task_release", m_taskRelease)
        && resolve(m_library, "maker_last_error", m_lastError)
        && resolve(m_library, "maker_buffer_free", m_bufferFree);
    if (!valid) {
        m_loadError = QStringLiteral("maker-sdk 缺少 ABI major 1 必需符号");
        m_library.unload();
        return false;
    }
    m_abiVersion = m_getAbiVersion();
    if ((m_abiVersion >> 16) != MAKER_ABI_VERSION_MAJOR) {
        m_loadError = QStringLiteral("maker-sdk ABI major 不兼容");
        m_library.unload();
        return false;
    }
    return true;
}

bool MakerSdkAdapter::ensureSdk()
{
    if (!available())
        return false;
    if (m_sdk)
        return true;
    const auto config = QByteArrayLiteral("{\"schemaVersion\":1}");
    if (m_sdkCreate(bytes(config), &m_sdk) != MAKER_STATUS_OK) {
        m_loadError = lastError();
        return false;
    }
    return true;
}

PortResult MakerSdkAdapter::jsonResult(maker_status status, maker_buffer &buffer)
{
    if (status != MAKER_STATUS_OK) {
        if (buffer.ptr)
            m_bufferFree(m_sdk, &buffer);
        return failure(status);
    }
    const QByteArray bytesValue(reinterpret_cast<const char *>(buffer.ptr), buffer.len);
    if (buffer.ptr)
        m_bufferFree(m_sdk, &buffer);
    const auto document = QJsonDocument::fromJson(bytesValue);
    if (!document.isObject())
        return PortResult::failure(QStringLiteral("invalid_response"),
                                   QStringLiteral("maker-sdk 返回了无效 JSON"));
    return PortResult::success(document.object());
}

PortResult MakerSdkAdapter::failure(maker_status status)
{
    return PortResult::failure(statusCode(status), lastError());
}

QString MakerSdkAdapter::lastError()
{
    if (!m_lastError)
        return QStringLiteral("maker-sdk 未提供错误详情");
    maker_buffer buffer{};
    if (m_lastError(&buffer) != MAKER_STATUS_OK)
        return QStringLiteral("读取 maker-sdk 错误失败");
    const auto message = QString::fromUtf8(reinterpret_cast<const char *>(buffer.ptr), buffer.len);
    if (buffer.ptr)
        m_bufferFree(m_sdk, &buffer);
    return message;
}

void MakerSdkAdapter::releaseProject()
{
    if (m_project && m_projectRelease)
        m_projectRelease(m_project);
    m_project = nullptr;
}

void MakerSdkAdapter::releaseTask()
{
    if (!m_task || !m_taskRelease)
        return;
    const auto status = m_taskRelease(m_task);
    if (status == MAKER_STATUS_OK)
        m_task = nullptr;
}

maker_bytes MakerSdkAdapter::bytes(const QByteArray &value)
{
    return {reinterpret_cast<const std::uint8_t *>(value.constData()), static_cast<size_t>(value.size())};
}

} // namespace cavo::project
