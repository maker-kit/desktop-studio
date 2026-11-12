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
#include <algorithm>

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

QJsonValue borderDesign(const QJsonValue &value)
{
    if (!value.isObject()) return QJsonValue::Null;
    const auto border = value.toObject();
    return QJsonObject{{"style", border.value("style")}, {"paddingMm", border.value("paddingMm")},
                       {"output", border.value("output")}, {"laser", border.value("laser")}};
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

PortResult MakerSdkAdapter::openProject(const QString &directory)
{
    return openProject(directory, false);
}

PortResult MakerSdkAdapter::createNamedProject(const QString &directory, const QString &title)
{
    return openProject(directory, true, title);
}

PortResult MakerSdkAdapter::openProject(const QString &directory, bool create, const QString &title)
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
    if (result.ok)
        result = jsonResult(m_projectScene(nextProject, &output), output);
    if (result.ok && !title.isEmpty() && result.payload.contains(QStringLiteral("projectTitle"))) {
        const auto revision = result.payload.value(QStringLiteral("revision")).toInteger();
        const auto edit = QJsonDocument(QJsonObject{{"schemaVersion", 1}, {"expectedRevision", revision},
            {"edits", QJsonArray{QJsonObject{{"kind", "setProjectTitle"}, {"title", title}}}}}).toJson(QJsonDocument::Compact);
        result = jsonResult(m_projectApply(nextProject, bytes(edit), &output), output);
        if (result.ok) {
            const auto save = QJsonDocument(QJsonObject{{"schemaVersion", 1},
                {"expectedRevision", result.payload.value("revision")}}).toJson(QJsonDocument::Compact);
            result = jsonResult(m_projectSave(nextProject, bytes(save), &output), output);
        }
        if (result.ok)
            result = jsonResult(m_projectScene(nextProject, &output), output);
    }
    if (!result.ok) {
        if (nextProject)
            m_projectRelease(nextProject);
        return result;
    }
    releaseProject();
    m_project = nextProject;
    m_projectRoot = QFileInfo(directory).canonicalFilePath();
    m_undo.clear();
    m_redo.clear();
    result.payload.insert("supportedBorderStyles", m_capabilities.value("geometry").toObject().value("objectBorders"));
    auto scene3d = m_capabilities.value("scene3d").toObject();
    scene3d.insert("gltfImport", scene3d.value("gltfImport").toBool() && m_startImportGltf && m_openAssetReader);
    result.payload.insert("scene3dCapabilities", scene3d);
    cacheCover(result.payload);
    return result;
}

PortResult MakerSdkAdapter::applyCommands(std::uint64_t expectedRevision, const QJsonObject &batch)
{
    const auto action = batch.value(QStringLiteral("action")).toString();
    if (action == QStringLiteral("undoRefresh") || action == QStringLiteral("redoRefresh"))
        return applyHistory(expectedRevision, action == QStringLiteral("undoRefresh"));
    const auto before = snapshot();
    if (!before.ok)
        return before;
    auto result = applyRaw(expectedRevision, batch);
    if (result.ok) {
        const auto after = snapshot();
        const auto edits = batch.value("edits").toArray();
        const bool creates3d = std::any_of(edits.begin(), edits.end(), [](const QJsonValue &edit) {
            const auto kind = edit.toObject().value("kind").toString();
            return kind == QStringLiteral("add3dNode") || kind == QStringLiteral("add3dDefinition");
        });
        if (creates3d) {
            m_undo.clear();
            m_redo.clear();
            result.payload.insert("historyReset", true);
            return result;
        }
        const bool metadataOnly = !edits.isEmpty() && std::all_of(edits.begin(), edits.end(), [](const QJsonValue &edit) {
            return edit.toObject().value("kind").toString() == QStringLiteral("setProjectTitle");
        });
        const bool borderOnly = !edits.isEmpty() && std::all_of(edits.begin(), edits.end(), [](const QJsonValue &edit) {
            return edit.toObject().value("kind").toString() == QStringLiteral("setObjectBorder");
        });
        const bool nodesOnly = !edits.isEmpty() && std::all_of(edits.begin(), edits.end(), [](const QJsonValue &edit) {
            const auto kind = edit.toObject().value("kind").toString();
            return kind == QStringLiteral("set3dNodeTransform") || kind == QStringLiteral("reparent3dNode");
        });
        m_undo.append({false,
            before.payload.value(QStringLiteral("scene")).toObject().value(QStringLiteral("objects")).toArray(),
            after.payload.value(QStringLiteral("scene")).toObject().value(QStringLiteral("objects")).toArray(),
            before.payload.value("projectTitle"), after.payload.value("projectTitle"), metadataOnly, borderOnly,
            nodesOnly, before.payload.value("scene").toObject().value("space3d"),
            after.payload.value("scene").toObject().value("space3d")});
        result.payload.insert("metadataOnly", metadataOnly);
        m_redo.clear();
    }
    return result;
}

PortResult MakerSdkAdapter::applyHistory(std::uint64_t expectedRevision, bool undo)
{
    auto &source = undo ? m_undo : m_redo;
    auto &destination = undo ? m_redo : m_undo;
    if (source.isEmpty())
        return PortResult::failure(QStringLiteral("not_found"), QStringLiteral("没有可撤销或重做的修改"));
    const auto entry = source.last();
    PortResult result;
    if (entry.refresh) {
        result = applyRaw(expectedRevision, {{QStringLiteral("action"), undo
            ? QStringLiteral("undoRefresh") : QStringLiteral("redoRefresh")}});
    } else {
        const auto current = snapshot();
        if (!current.ok)
            return current;
        const auto objects = current.payload.value(QStringLiteral("scene")).toObject()
                                 .value(QStringLiteral("objects")).toArray();
        const auto expectedTitle = undo ? entry.afterTitle : entry.beforeTitle;
        const auto expected3d = undo ? entry.after3d : entry.before3d;
        if (objects != (undo ? entry.after : entry.before)
            || (!expected3d.isUndefined() && current.payload.value("scene").toObject().value("space3d") != expected3d)
            || (!expectedTitle.isUndefined() && current.payload.value("projectTitle") != expectedTitle))
            return PortResult::failure(QStringLiteral("revision_conflict"), QStringLiteral("场景已变化，无法应用历史修改"));
        // Rebuild the object sequence in one SDK transaction to preserve stacking order.
        QJsonArray edits;
        const auto restoredTitle = undo ? entry.beforeTitle : entry.afterTitle;
        if (!restoredTitle.isUndefined() && (entry.metadataOnly || restoredTitle != expectedTitle))
            edits.append(QJsonObject{{"kind", "setProjectTitle"}, {"title", restoredTitle}});
        const auto restored3d = undo ? entry.before3d : entry.after3d;
        if (restored3d != expected3d) {
            QHash<QString, QJsonObject> expectedNodes;
            for (const auto &value : expected3d.toObject().value("nodes").toArray()) {
                const auto node = value.toObject();
                expectedNodes.insert(node.value("id").toString(), node);
            }
            for (const auto &value : restored3d.toObject().value("nodes").toArray()) {
                const auto node = value.toObject();
                if (expectedNodes.value(node.value("id").toString()) == node) continue;
                edits.append(QJsonObject{{"kind", "reparent3dNode"}, {"id", node.value("id")},
                    {"parentId", node.value("parentId").isUndefined() ? QJsonValue::Null : node.value("parentId")},
                    {"localTransform", node.value("localTransform")}});
            }
        }
        if (entry.borderOnly) {
            const auto restored = undo ? entry.before : entry.after;
            for (qsizetype i = 0; i < restored.size(); ++i) {
                const auto object = restored.at(i).toObject();
                if (object.value("border") == objects.at(i).toObject().value("border")) continue;
                edits.append(QJsonObject{{"kind", "setObjectBorder"}, {"id", object.value("id")},
                                         {"border", borderDesign(object.value("border"))}});
            }
        }
        QJsonArray ids;
        for (const auto &object : objects)
            ids.append(object.toObject().value(QStringLiteral("id")));
        if (!entry.metadataOnly && !entry.borderOnly && !entry.nodesOnly && !ids.isEmpty())
            edits.append(QJsonObject{{QStringLiteral("kind"), QStringLiteral("deleteObjects")},
                                      {QStringLiteral("ids"), ids}});
        for (const auto &object : entry.metadataOnly || entry.borderOnly || entry.nodesOnly ? QJsonArray{} : undo ? entry.before : entry.after)
            edits.append(QJsonObject{{QStringLiteral("kind"), QStringLiteral("addObject")},
                                      {QStringLiteral("object"), object}});
        result = applyRaw(expectedRevision, {{QStringLiteral("edits"), edits}});
        result.payload.insert("metadataOnly", entry.metadataOnly);
    }
    if (result.ok) {
        destination.append(source.takeLast());
    }
    return result;
}

PortResult MakerSdkAdapter::applyRaw(std::uint64_t expectedRevision, const QJsonObject &batch)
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
    const auto before = snapshot();
    if (!before.ok)
        return before;
    auto result = projectRequest(m_projectRefresh,
                          {{QStringLiteral("schemaVersion"), 1},
                           {QStringLiteral("expectedRevision"), static_cast<qint64>(expectedRevision)},
                           {QStringLiteral("workspaceBaseToken"), workspaceBaseToken}});
    if (result.ok && result.payload.value(QStringLiteral("changed")).toBool()) {
        auto beforeScene = before.payload.value(QStringLiteral("scene")).toObject();
        const auto after = snapshot();
        auto afterScene = after.payload.value(QStringLiteral("scene")).toObject();
        const auto beforeObjects = beforeScene.take(QStringLiteral("objects")).toArray();
        const auto afterObjects = afterScene.take(QStringLiteral("objects")).toArray();
        // Object-only AI refreshes share manual history; SDK edits clear native refresh redo.
        const bool metadataOnly = beforeScene == afterScene && beforeObjects == afterObjects
            && before.payload.value("projectTitle") != after.payload.value("projectTitle");
        m_undo.append({beforeScene != afterScene, beforeObjects, afterObjects,
                      before.payload.value("projectTitle"), after.payload.value("projectTitle"), metadataOnly});
        result.payload.insert("metadataOnly", metadataOnly);
        m_redo.clear();
    }
    return result;
}

PortResult MakerSdkAdapter::saveProject(std::uint64_t expectedRevision)
{
    auto result = projectRequest(m_projectSave,
                          {{QStringLiteral("schemaVersion"), 1},
                           {QStringLiteral("expectedRevision"), static_cast<qint64>(expectedRevision)}});
    if (result.ok) result.payload.insert("coverSupported", m_startSetCover != nullptr);
    return result;
}

PortResult MakerSdkAdapter::checkoutProject(std::uint64_t expectedRevision)
{
    return projectRequest(m_projectCheckout,
                          {{QStringLiteral("schemaVersion"), 1},
                           {QStringLiteral("expectedRevision"), static_cast<qint64>(expectedRevision)}});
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
        return archivePayload(completedPath, result.payload);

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

PortResult MakerSdkAdapter::archivePayload(const QString &path, QJsonObject completed)
{
    if (completed.value(QStringLiteral("formatVersion")).toInt() <= 0)
        return PortResult::failure(QStringLiteral("unsupported"),
            QStringLiteral("当前 maker-sdk 未提供导出归档的准确格式版本，无法生成发布元数据，请更新 SDK"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return PortResult::failure(QStringLiteral("io_error"), QStringLiteral("无法读取导出的工程归档"));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd())
        hash.addData(file.read(1024 * 1024));
    const auto size = file.size();
    completed.insert(QStringLiteral("archivePath"), path);
    completed.insert(QStringLiteral("sha256"), QString::fromLatin1(hash.result().toHex()));
    completed.insert(QStringLiteral("sizeBytes"), size);
    return PortResult::success(completed);
}

PortResult MakerSdkAdapter::readTaskReader(TaskTakeReaderFn takeReader, QByteArray &output,
                                           qint64 maximumBytes)
{
    maker_reader *reader = nullptr;
    const auto takeStatus = takeReader(m_task, &reader);
    if (takeStatus != MAKER_STATUS_OK || !reader)
        return failure(takeStatus);
    return readReader(reader, output, maximumBytes);
}

PortResult MakerSdkAdapter::readReader(maker_reader *reader, QByteArray &output, qint64 maximumBytes)
{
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
    resolve(m_library, "maker_project_start_set_cover", m_startSetCover);
    resolve(m_library, "maker_project_open_cover_reader", m_openCoverReader);
    resolve(m_library, "maker_sdk_capabilities", m_sdkCapabilities);
    resolve(m_library, "maker_project_start_import_gltf", m_startImportGltf);
    resolve(m_library, "maker_project_open_asset_reader", m_openAssetReader);
    resolve(m_library, "maker_project_start_engrave_points", m_startEngravePoints);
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
    if (m_sdkCapabilities) {
        maker_buffer output{};
        const auto result = jsonResult(m_sdkCapabilities(m_sdk, &output), output);
        if (result.ok) m_capabilities = result.payload;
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
