#include "app/project/maker_sdk_adapter.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QThread>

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
        if (!plan.ok)
            return plan;
        result.payload[QStringLiteral("plan")] = plan.payload;
        result.payload[QStringLiteral("planId")] = result.payload.value(QStringLiteral("planHash"));
        releaseTask();
        m_taskKind = TaskKind::None;
    } else if (state == QStringLiteral("failed") || state == QStringLiteral("cancelled")) {
        releaseTask();
        m_taskKind = TaskKind::None;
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
        && resolve(m_library, "maker_project_start_export_archive", m_startExportArchive)
        && resolve(m_library, "maker_sdk_start_import_archive", m_startImportArchive)
        && resolve(m_library, "maker_task_poll", m_taskPoll)
        && resolve(m_library, "maker_task_cancel", m_taskCancel)
        && resolve(m_library, "maker_task_take_plan", m_taskTakePlan)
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
