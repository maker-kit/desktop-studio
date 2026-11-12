#include "app/shell/app_controller.h"
#include "app/shell/runtime_configuration.h"
#include "app/project/maker_sdk_adapter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>
#include <QtMath>
#include <utility>

namespace {

QString makerSdkLibraryPath()
{
    const auto configured = qEnvironmentVariable("CAVO_MAKER_SDK_LIBRARY");
    if (!configured.isEmpty())
        return configured;
    const auto bundled = QDir(QCoreApplication::applicationDirPath())
        .absoluteFilePath(QStringLiteral("../Frameworks/")
                          + QStringLiteral(CAVO_MAKER_SDK_LIBRARY_NAME));
    return QFileInfo::exists(bundled) ? bundled : QStringLiteral(CAVO_DEFAULT_MAKER_SDK_LIBRARY);
}

QString defaultFontPath()
{
    const auto configured = qEnvironmentVariable("CAVO_DEFAULT_FONT_PATH");
    if (!configured.isEmpty())
        return configured;
#ifdef Q_OS_MACOS
    return QStringLiteral("/System/Library/Fonts/Supplemental/Arial Unicode.ttf");
#else
    return {};
#endif
}

QString defaultFontPostscriptName()
{
    return qEnvironmentVariable("CAVO_DEFAULT_FONT_POSTSCRIPT_NAME",
                                QStringLiteral("ArialUnicodeMS"));
}

} // namespace

namespace cavo::shell {

void AppController::configureCommunity()
{
    const auto configuration = loadCommunityRuntimeConfiguration(QProcessEnvironment::systemEnvironment());
    m_community.clearError();
    m_community.setEndpoint(configuration.mcpUrl);
    m_community.setAccessToken(qEnvironmentVariable("CAVO_COMMUNITY_ACCESS_TOKEN"));
    m_community.setCoverConfiguration(configuration.assetHttpUrl, configuration.assetOwnerId);
    m_assets.setConfiguration(configuration.assetHttpUrl, configuration.assetOwnerId);
    if (!configuration.error.isEmpty()) m_community.setConfigurationError(configuration.error);
}

void AppController::refreshCommunity()
{
    if (workflowBusy()) return;
    configureCommunity();
    if (m_community.configured()) m_community.listWorks();
}

AppController::AppController(QObject *parent)
    : QObject(parent),
      m_project(std::make_unique<project::MakerSdkAdapter>(makerSdkLibraryPath()), this),
      m_projectLibrary({}, this),
      m_layout(this),
      m_process(this),
      m_community(this),
      m_assets(this),
      m_device(this),
      m_agent(this)
{
    setupProjectLibrary();
    configureCommunity();

    connect(&m_layout, &layout::LayoutSession::layoutInvalidated,
            &m_process, &process::ProcessSession::invalidate);
    connect(&m_project, &project::ProjectSession::processingChanged, this,
            [this] { m_process.invalidate(QStringLiteral("工程修订已变化")); });
    connect(&m_project, &project::ProjectSession::projectRootChanged, this, [this] {
        if (m_layout.locked())
            m_layout.unlockPlacement();
    });
    connect(&m_project, &project::ProjectSession::sceneChanged, this, [this] {
        if (!m_selectedObjectId.isEmpty() && selectedSceneObject().isEmpty()) {
            m_selectedObjectId.clear();
            emit selectedObjectChanged();
        }
        if (!m_pendingSelectionId.isEmpty() && !sceneObject(m_pendingSelectionId).isEmpty()) {
            const auto id = std::exchange(m_pendingSelectionId, {});
            selectSceneObject(id);
            if (std::exchange(m_editCreatedText, false))
                emit inlineTextEditRequested(id);
        }
    });
    connect(&m_project, &project::ProjectSession::objectAdded, this,
            [this](const QString &id) { m_pendingSelectionId = id; });
    connect(&m_project, &project::ProjectSession::camGenerated,
            &m_process, &process::ProcessSession::markReady);
    connect(&m_project, &project::ProjectSession::camGenerationFailed,
            &m_process, &process::ProcessSession::setUnavailable);
    connect(&m_project, &project::ProjectSession::commandFailed, this,
            [this](const QString &, const QString &message) {
        m_pendingSelectionId.clear();
        m_editCreatedText = false;
        if (m_workflow == Workflow::CommunityImporting
            || (m_workflow >= Workflow::PublishSaving
                && m_workflow <= Workflow::PublishExporting))
            failWorkflow(message);
        else
            showToast(message);
    });
    connect(&m_device, &device::DeviceSession::operationRejected, this,
            [this](const QString &, const QString &message) {
        if (m_workflow == Workflow::CameraTicket
            || m_workflow == Workflow::CameraWaiting
            || m_workflow == Workflow::CameraCompleting
            || m_workflow == Workflow::CameraDownloading
            || m_workflow == Workflow::JobUpload
            || m_workflow == Workflow::JobTicket
            || m_workflow == Workflow::JobRunning)
            failWorkflow(message);
        else
            showToast(message);
    });
    connect(&m_device, &device::DeviceSession::cameraStateReceived,
            this, &AppController::handleCameraState);
    connect(&m_device, &device::DeviceSession::jobStateReceived,
            this, &AppController::handleJobState);
    connect(&m_assets, &community::AssetService::uploadTicketReady,
            this, &AppController::handleUploadTicket);
    connect(&m_assets, &community::AssetService::downloadTicketReady,
            this, &AppController::handleDownloadTicket);
    connect(&m_assets, &community::AssetService::artifactUploaded,
            this, &AppController::handleArtifactUploaded);
    connect(&m_assets, &community::AssetService::artifactDownloaded,
            this, &AppController::handleArtifactDownloaded);
    connect(&m_assets, &community::AssetService::photoCompleted, this,
            [this](const QJsonObject &photo) {
        if (m_workflow != Workflow::CameraCompleting)
            return;
        if (photo.value(QStringLiteral("capture_id")).toString() != m_pendingCaptureId
            || photo.value(QStringLiteral("image_id")).toString() != m_pendingImageId
            || photo.value(QStringLiteral("status")).toString() != QStringLiteral("ready")) {
            failWorkflow(QStringLiteral("云端照片登记结果与本次拍摄不一致"));
            return;
        }
        const auto simulated = photo.value(QStringLiteral("simulated")).toBool();
        m_pendingPhotoLabel = QStringLiteral("%1%2 · %3")
            .arg(simulated ? QStringLiteral("模拟定位 · ") : QString{},
                 photo.value(QStringLiteral("camera_id")).toString(QStringLiteral("设备相机")),
                 photo.value(QStringLiteral("captured_at")).toString(QStringLiteral("时间未知")));
        const auto cacheRoot = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
            + QStringLiteral("/camera");
        if (!QDir().mkpath(cacheRoot)) {
            failWorkflow(QStringLiteral("无法创建相机背景缓存目录"));
            return;
        }
        m_pendingPhotoPath = cacheRoot + QStringLiteral("/photo-")
            + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".jpg");
        m_pendingPhoto = photo;
        const QVariantMap artifact{
            {QStringLiteral("url"), QStringLiteral("cavo-object:")
                                        + photo.value(QStringLiteral("image_id")).toString()},
            {QStringLiteral("kind"), QStringLiteral("camera.background")},
            {QStringLiteral("mime_type"), photo.value(QStringLiteral("content_type")).toString()},
            {QStringLiteral("sha256"), photo.value(QStringLiteral("sha256")).toString()},
            {QStringLiteral("size_bytes"), photo.value(QStringLiteral("size_bytes")).toInteger()}};
        setWorkflow(Workflow::CameraDownloading, QStringLiteral("正在下载并校验真实相机背景"));
        m_assets.downloadArtifact(artifact, m_pendingPhotoPath);
    });
    connect(&m_assets, &community::AssetService::failed, this,
            [this](const QString &, const QString &message) {
        if (m_workflow != Workflow::Idle)
            failWorkflow(message);
        else
            showToast(message);
    });
    connect(&m_project, &project::ProjectSession::projectSaved, this, [this] {
        if (!m_project.coverPending()) continuePublishAfterSave();
    });
    connect(&m_project, &project::ProjectSession::coverFinished, this, &AppController::continuePublishAfterSave);
    connect(&m_project, &project::ProjectSession::workspaceChecked, this,
            [this](const QString &state, const QJsonObject &) {
        if (m_workflow != Workflow::PublishChecking)
            return;
        if (state != QStringLiteral("unchanged")) {
            failWorkflow(state == QStringLiteral("changed")
                ? QStringLiteral("AI 工作区有未刷新修改，请先刷新再发布")
                : QStringLiteral("AI 工作区校验失败，不能发布当前工程"));
            return;
        }
        setWorkflow(Workflow::PublishExporting, QStringLiteral("正在导出当前工程归档"));
        if (!m_project.exportArchive(m_publishArchivePath))
            failWorkflow(QStringLiteral("无法启动 maker-sdk 工程导出"));
    });
    connect(&m_project, &project::ProjectSession::archiveReady, this,
            [this](const QString &path, const QString &sha256, qint64 sizeBytes,
                   int formatVersion) {
        if (m_workflow != Workflow::PublishExporting || path != m_publishArchivePath)
            return;
        if (sha256.size() != 64 || sizeBytes <= 0 || formatVersion <= 0) {
            failWorkflow(QStringLiteral("maker-sdk 导出的工程归档元数据无效"));
            return;
        }
        setWorkflow(Workflow::PublishUploadProject, QStringLiteral("正在上传工程归档"));
        m_assets.uploadFile(QStringLiteral("project"), path, QStringLiteral("application/zip"),
                            formatVersion);
    });
    connect(&m_project, &project::ProjectSession::projectImported, this,
            [this](const QString &root) {
        if (m_workflow == Workflow::LocalImporting && root == m_localImportRoot) {
            m_localImportRoot.clear();
            finishWorkflow(QStringLiteral("本地工程归档已校验并打开"));
            return;
        }
        if (m_workflow != Workflow::CommunityImporting || root != m_communityImportRoot)
            return;
        QFile::remove(m_communityArchivePath);
        m_communityArchivePath.clear();
        m_communityImportRoot.clear();
        finishWorkflow(QStringLiteral("社区工程已下载、校验并作为本地副本打开"));
    });
    connect(&m_community, &community::CommunityService::workPublished, this,
            [this](const QString &workId) {
        if (m_workflow != Workflow::PublishMcp)
            return;
        m_publishedWorkId = workId;
        setWorkflow(Workflow::PublishVerifying, QStringLiteral("正在回读社区作品确认可见"));
        QTimer::singleShot(0, this, [this, workId] { m_community.getWork(workId); });
    });
    connect(&m_community, &community::CommunityService::workDetailChanged,
            this, &AppController::verifyPublishedWork);
    connect(&m_community, &community::CommunityService::stateChanged, this, [this] {
        if ((m_workflow == Workflow::PublishMcp
             || m_workflow == Workflow::PublishVerifying)
            && m_community.state() == QStringLiteral("error"))
            failWorkflow(m_community.statusLabel());
    });
    connect(&m_agent, &agent::AgentSession::submissionRejected, this,
            [this](const QString &, const QString &message) { showToast(message); });
    connect(&m_agent, &agent::AgentSession::hostToolRequested,
            this, &AppController::executeHostTool);
    connect(&m_project, &project::ProjectSession::hostOperationFinished, this,
            [this](const QString &requestId, bool ok, const QString &code,
                   const QString &message, const QJsonObject &payload) {
        if (ok) {
            m_agent.completeHostTool(requestId,
                {{QStringLiteral("ok"), true},
                 {QStringLiteral("content"), payload},
                 {QStringLiteral("summary"), QStringLiteral("maker-sdk project operation completed")},
                 {QStringLiteral("metadata"), QJsonObject{{QStringLiteral("source"), QStringLiteral("maker-sdk")}}}});
        } else {
            m_agent.completeHostTool(requestId,
                {{QStringLiteral("ok"), false},
                 {QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), code},
                                                        {QStringLiteral("message"), message},
                                                        {QStringLiteral("retryable"), code == QStringLiteral("revision_conflict")},
                                                        {QStringLiteral("details"), QJsonObject{}}}}});
        }
    });
}

project::ProjectSession *AppController::project() { return &m_project; }
layout::LayoutSession *AppController::layout() { return &m_layout; }
process::ProcessSession *AppController::process() { return &m_process; }
community::CommunityService *AppController::community() { return &m_community; }
community::AssetService *AppController::assets() { return &m_assets; }
device::DeviceSession *AppController::device() { return &m_device; }
agent::AgentSession *AppController::agent() { return &m_agent; }
bool AppController::darkMode() const { return m_darkMode; }
bool AppController::workflowBusy() const { return m_workflow != Workflow::Idle; }
QString AppController::workflowStatus() const { return m_workflowStatus; }
QString AppController::selectedObjectId() const { return m_selectedObjectId; }

void AppController::setDarkMode(bool darkMode)
{
    if (m_darkMode == darkMode)
        return;
    m_darkMode = darkMode;
    emit darkModeChanged();
}

QString AppController::toast() const { return m_toast; }

void AppController::dismissToast()
{
    if (m_toast.isEmpty())
        return;
    m_toast.clear();
    emit toastChanged();
}

void AppController::generateCam()
{
    const bool surface = m_scene3d.surfaceEditing();
    if (!m_scene3d.nodes().isEmpty() && (!surface || !m_scene3d.surfacePlanSupported())) {
        showToast(QStringLiteral("三维部件与表面专用加工计划尚未接入"));
        return;
    }
    if (m_project.revision() == 0) {
        showToast(QStringLiteral("请先创建或打开工程"));
        return;
    }
    if (!surface && !m_layout.locked()) {
        showToast(QStringLiteral("请先添加材料并确认实际摆放位置"));
        return;
    }
    if (workflowBusy() || m_project.busy()) {
        showToast(QStringLiteral("请等待当前工程操作完成"));
        return;
    }
    if (surface && m_scene3d.surfaceObjects().isEmpty()) {
        showToast(QStringLiteral("请先在上表面添加雕刻内容"));
        return;
    }
    const auto jobRoot = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/jobs");
    if (!QDir().mkpath(jobRoot)) {
        showToast(QStringLiteral("无法创建受控 JobArtifact 输出目录"));
        return;
    }
    m_process.requestGenerate();
    QJsonObject context{{QStringLiteral("layoutLocked"), m_layout.locked()},
                        {QStringLiteral("profileId"), QStringLiteral("cavo-virtual-c-v1")},
                        {QStringLiteral("profileVersion"), QStringLiteral("1")},
                        {QStringLiteral("toleranceMm"), 0.05},
                        {QStringLiteral("jobOutputPath"),
                         jobRoot + QStringLiteral("/job-")
                             + QUuid::createUuid().toString(QUuid::WithoutBraces)
                             + QStringLiteral(".gcode")}};
    if (surface) context.insert("surfaceBindingId", m_scene3d.surfaceContext().value("id"));
    if (!m_project.generateCam(context))
        m_process.setUnavailable(m_project.statusMessage());
}

void AppController::beginProcessEdit()
{
    const auto phase = m_device.jobPhase();
    if (phase == QStringLiteral("downloading") || phase == QStringLiteral("downloaded")
        || phase == QStringLiteral("loaded") || phase == QStringLiteral("running")) {
        showToast(QStringLiteral("设备作业进行中，CAM 参数保持只读"));
        return;
    }
    if (m_process.state() == QStringLiteral("ready"))
        m_process.invalidate(QStringLiteral("已返回参数编辑态"));
}

QString AppController::defaultProjectDirectory() const
{
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
        + QStringLiteral("/Cavo Projects");
}

QString AppController::localPath(const QUrl &url) const
{
    return url.toLocalFile();
}

void AppController::importProjectArchiveNow(const QUrl &source)
{
    if (workflowBusy()) {
        showToast(QStringLiteral("请等待当前操作完成"));
        return;
    }
    const auto archivePath = source.toLocalFile();
    const QFileInfo archive(archivePath);
    if (archivePath.isEmpty() || !archive.isFile() || !archive.isReadable()) {
        showToast(QStringLiteral("请选择可读取的本地 Cavo 工程归档"));
        return;
    }
    m_localImportRoot = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
        + QStringLiteral("/Cavo Projects/Imported-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    setWorkflow(Workflow::LocalImporting, QStringLiteral("正在由 maker-sdk 校验本地工程归档"));
    if (!m_project.importArchive(archivePath, m_localImportRoot))
        failWorkflow(QStringLiteral("无法启动 maker-sdk 本地工程导入"));
}

void AppController::addRectangle()
{
    if (m_project.revision() == 0) {
        showToast(QStringLiteral("请先创建工程"));
        return;
    }
    const auto id = QStringLiteral("path-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QJsonObject object{{QStringLiteral("id"), id},
                       {QStringLiteral("layerId"), QStringLiteral("layer-default")},
                       {QStringLiteral("name"), QStringLiteral("圆角铭牌边框")},
                       {QStringLiteral("transform"), QJsonArray{1.0, 0.0, 0.0, 1.0, 30.0, 30.0}},
                       {QStringLiteral("output"), true},
                       {QStringLiteral("kind"), QStringLiteral("path")},
                       {QStringLiteral("d"), QStringLiteral("M0 4 Q0 0 4 0 L76 0 Q80 0 80 4 L80 42 Q80 46 76 46 L4 46 Q0 46 0 42 Z")},
                       {QStringLiteral("fillRule"), QStringLiteral("nonzero")},
                       {QStringLiteral("laser"), QJsonObject{{QStringLiteral("mode"), QStringLiteral("cut")},
                                                             {QStringLiteral("powerPercent"), 20.0},
                                                             {QStringLiteral("feedMmMin"), 800.0},
                                                             {QStringLiteral("repeat"), 1},
                                                             {QStringLiteral("airAssist"), false}}}};
    if (m_project.addObject(object, m_scene3d.surfaceContext()))
        m_pendingSelectionId = id;
    else
        showToast(m_project.statusMessage());
}

void AppController::addMountainPattern()
{
    if (m_project.revision() == 0) {
        showToast(QStringLiteral("请先创建工程"));
        return;
    }
    const auto id = QStringLiteral("pattern-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QJsonObject object{
        {QStringLiteral("id"), id},
        {QStringLiteral("layerId"), QStringLiteral("layer-default")},
        {QStringLiteral("name"), QStringLiteral("山形图案")},
        {QStringLiteral("transform"), QJsonArray{1.0, 0.0, 0.0, 1.0, 52.0, 52.0}},
        {QStringLiteral("output"), true},
        {QStringLiteral("kind"), QStringLiteral("path")},
        {QStringLiteral("d"),
         QStringLiteral("M0 24 L15 8 L25 18 L39 0 L58 24 Z M11 24 L24 12 L31 19 L39 10 L50 24 Z")},
        {QStringLiteral("fillRule"), QStringLiteral("evenodd")},
        {QStringLiteral("laser"),
         QJsonObject{{QStringLiteral("mode"), QStringLiteral("engraveFill")},
                     {QStringLiteral("powerPercent"), 18.0},
                     {QStringLiteral("feedMmMin"), 1200.0},
                     {QStringLiteral("repeat"), 1},
                     {QStringLiteral("airAssist"), false},
                     {QStringLiteral("lineIntervalMm"), 0.2}}},
        {QStringLiteral("extensions"), QJsonObject{}}};
    if (m_project.addObject(object, m_scene3d.surfaceContext()))
        m_pendingSelectionId = id;
    else
        showToast(m_project.statusMessage());
}

void AppController::addText(const QString &content)
{
    if (m_project.revision() == 0) {
        m_editCreatedText = false;
        showToast(QStringLiteral("请先创建工程"));
        return;
    }
    const auto fontPath = defaultFontPath();
    if (!QFileInfo::exists(fontPath)) {
        m_editCreatedText = false;
        showToast(QStringLiteral("请通过 CAVO_DEFAULT_FONT_PATH 配置可用的 TTF 字体"));
        return;
    }
    if (!m_project.addText(content, fontPath, defaultFontPostscriptName(), m_scene3d.surfaceContext())) {
        m_editCreatedText = false;
        showToast(QStringLiteral("文字内容无效或 maker-sdk 当前不可用"));
    }
}

void AppController::createText()
{
    m_editCreatedText = true;
    addText(QStringLiteral("文字"));
}

void AppController::updateText(const QString &id, const QString &content)
{
    const auto object = sceneObject(id);
    if (object.value(QStringLiteral("content")).toString() == content)
        return;
    if (!m_project.updateText(object, content))
        showToast(QStringLiteral("无法更新这段文字"));
}

void AppController::setSceneObjectTransform(const QString &id, const QVariantList &values)
{
    if (values.size() != 6)
        return;
    for (const auto &value : values)
        if (!qIsFinite(value.toDouble()))
            return;
    auto object = sceneObject(id);
    if (object.isEmpty())
        return;
    object.insert(QStringLiteral("transform"), QJsonArray::fromVariantList(values));
    if (!m_project.replaceObject(object))
        showToast(QStringLiteral("无法提交画布变换"));
}

void AppController::importImage(const QUrl &source)
{
    if (m_project.revision() == 0) {
        showToast(QStringLiteral("请先创建工程"));
        return;
    }
    const auto path = source.toLocalFile();
    QImageReader reader(path);
    const auto pixels = reader.size();
    if (path.isEmpty() || !pixels.isValid() || !reader.canRead()) {
        showToast(QStringLiteral("所选文件不是可读取的 PNG、JPEG 或 WebP 图片"));
        return;
    }
    const auto scale = qMin(80.0 / pixels.width(), 60.0 / pixels.height());
    const auto widthMm = qMax(1.0, pixels.width() * scale);
    const auto heightMm = qMax(1.0, pixels.height() * scale);
    const auto mime = QMimeDatabase().mimeTypeForFile(path, QMimeDatabase::MatchContent).name();
    if (!m_project.importImage(path, mime, widthMm, heightMm, m_scene3d.surfaceContext()))
        showToast(QStringLiteral("图片导入参数无效或 maker-sdk 当前不可用"));
}

void AppController::selectSceneObject(const QString &id)
{
    if (m_selectedObjectId == id)
        return;
    if (!id.isEmpty()) {
        const auto previous = m_selectedObjectId;
        m_selectedObjectId = id;
        if (selectedSceneObject().isEmpty()) {
            m_selectedObjectId = previous;
            return;
        }
    } else {
        m_selectedObjectId.clear();
    }
    emit selectedObjectChanged();
}

void AppController::moveSceneObject(const QString &id, qreal dxMm, qreal dyMm)
{
    if (id.isEmpty() || !qIsFinite(dxMm) || !qIsFinite(dyMm)
        || (qFuzzyIsNull(dxMm) && qFuzzyIsNull(dyMm)))
        return;
    selectSceneObject(id);
    if (m_selectedObjectId != id
        || !m_project.applyCommand(QStringLiteral("translateObjects"),
                                   {{QStringLiteral("ids"), QJsonArray{id}},
                                    {QStringLiteral("dxMm"), dxMm},
                                    {QStringLiteral("dyMm"), dyMm}}))
        showToast(QStringLiteral("无法移动当前对象"));
}

void AppController::scaleSelectedObject(qreal factor)
{
    if (!replaceSelectedTransform(factor, 0.0))
        showToast(QStringLiteral("无法缩放当前对象"));
}

void AppController::rotateSelectedObject(qreal degrees)
{
    if (!replaceSelectedTransform(1.0, degrees))
        showToast(QStringLiteral("无法旋转当前对象"));
}

void AppController::setSelectedTransform(qreal xMm, qreal yMm, qreal scale,
                                         qreal rotationDegrees)
{
    if (m_selectedObjectId.isEmpty() || !qIsFinite(xMm) || !qIsFinite(yMm)
        || !qIsFinite(scale) || scale <= 0.0 || scale > 100.0
        || !qIsFinite(rotationDegrees)) {
        showToast(QStringLiteral("对象位置、缩放或旋转参数无效"));
        return;
    }
    auto object = selectedSceneObject();
    if (object.isEmpty()) {
        showToast(QStringLiteral("当前对象已不存在"));
        return;
    }
    const auto radians = qDegreesToRadians(rotationDegrees);
    const auto cosine = qCos(radians) * scale;
    const auto sine = qSin(radians) * scale;
    object.insert(QStringLiteral("transform"),
                  QJsonArray{cosine, sine, -sine, cosine, xMm, yMm});
    if (!m_project.replaceObject(object))
        showToast(QStringLiteral("无法更新当前对象变换"));
}

void AppController::setSelectedProcess(qreal powerPercent, qreal feedMmMin,
                                       int repeat, qreal lineIntervalMm)
{
    if (m_selectedObjectId.isEmpty() || !qIsFinite(powerPercent)
        || powerPercent < 0.0 || powerPercent > 100.0 || !qIsFinite(feedMmMin)
        || feedMmMin <= 0.0 || feedMmMin > 100000.0 || repeat < 1 || repeat > 100
        || !qIsFinite(lineIntervalMm) || lineIntervalMm < 0.01
        || lineIntervalMm > 10.0) {
        showToast(QStringLiteral("CAM 参数超出有效范围"));
        return;
    }
    auto object = selectedSceneObject();
    auto laser = object.value(QStringLiteral("laser")).toObject();
    if (object.isEmpty() || laser.isEmpty()) {
        showToast(QStringLiteral("当前对象没有可编辑的加工参数"));
        return;
    }
    laser.insert(QStringLiteral("powerPercent"), powerPercent);
    laser.insert(QStringLiteral("feedMmMin"), feedMmMin);
    laser.insert(QStringLiteral("repeat"), repeat);
    if (laser.value(QStringLiteral("lineIntervalMm")).isDouble())
        laser.insert(QStringLiteral("lineIntervalMm"), lineIntervalMm);
    object.insert(QStringLiteral("laser"), laser);
    if (!m_project.replaceObject(object))
        showToast(QStringLiteral("无法更新当前对象加工参数"));
}

void AppController::deleteSelectedObject()
{
    if (m_selectedObjectId.isEmpty()
        || !m_project.deleteObject(m_selectedObjectId))
        showToast(QStringLiteral("无法删除当前对象"));
}

QJsonObject AppController::selectedSceneObject() const
{
    return sceneObject(m_selectedObjectId);
}

QJsonObject AppController::sceneObject(const QString &id) const
{
    for (const auto &value : m_project.sceneObjects()) {
        auto object = QJsonObject::fromVariantMap(value.toMap());
        if (object.value(QStringLiteral("id")).toString() != id)
            continue;
        object.remove(QStringLiteral("pathData"));
        object.remove(QStringLiteral("assetSource"));
        object.remove(QStringLiteral("fontSource"));
        return object;
    }
    return {};
}

bool AppController::replaceSelectedTransform(qreal scale, qreal degrees)
{
    if (m_selectedObjectId.isEmpty() || !qIsFinite(scale) || scale <= 0.0
        || !qIsFinite(degrees))
        return false;
    auto object = selectedSceneObject();
    const auto transform = object.value(QStringLiteral("transform")).toArray();
    if (transform.size() != 6)
        return false;

    const auto radians = qDegreesToRadians(degrees);
    const auto cosine = qCos(radians);
    const auto sine = qSin(radians);
    const auto a = transform.at(0).toDouble();
    const auto b = transform.at(1).toDouble();
    const auto c = transform.at(2).toDouble();
    const auto d = transform.at(3).toDouble();
    object.insert(QStringLiteral("transform"),
                  QJsonArray{scale * (a * cosine + c * sine),
                             scale * (b * cosine + d * sine),
                             scale * (c * cosine - a * sine),
                             scale * (d * cosine - b * sine),
                             transform.at(4), transform.at(5)});
    return m_project.replaceObject(object);
}

void AppController::capturePhoto()
{
    if (workflowBusy()) {
        showToast(QStringLiteral("请等待当前操作完成：%1").arg(m_workflowStatus));
        return;
    }
    if (!m_assets.configured()) {
        showToast(QStringLiteral("请先配置 CAVO_IOT_HTTP_URL 与 CAVO_IOT_OWNER_ID"));
        return;
    }
    if (m_device.connectionState() != QStringLiteral("connected")
        || !m_device.cameraAvailable()) {
        showToast(QStringLiteral("相机尚未连接或权威状态不可用"));
        return;
    }
    m_pendingCaptureId = QStringLiteral("cap-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_pendingImageId.clear();
    setWorkflow(Workflow::CameraTicket, QStringLiteral("正在申请相机照片上传票据"));
    m_assets.requestUploadTicket(QStringLiteral("camera.capture"), QStringLiteral("image/jpeg"));
}

void AppController::startJob()
{
    if (!m_scene3d.nodes().isEmpty()) {
        showToast(QStringLiteral("三维部件与表面尚未开放设备加工"));
        return;
    }
    if (workflowBusy()) {
        showToast(QStringLiteral("请等待当前操作完成：%1").arg(m_workflowStatus));
        return;
    }
    if (!m_process.canStart() || !QFileInfo::exists(m_process.jobPath())) {
        showToast(QStringLiteral("当前 CAM 没有可验证的 JobArtifact"));
        return;
    }
    if (m_device.connectionState() != QStringLiteral("connected")) {
        showToast(QStringLiteral("设备尚未连接，不能下发作业"));
        return;
    }
    if (!m_process.physicalMachine()
        && (m_process.validation() != QStringLiteral("virtual-runtime-only")
            || !m_device.simulated())) {
        showToast(QStringLiteral("虚拟 CAM 只允许下发到明确标记 simulated=true 的设备"));
        return;
    }
    if (!m_assets.configured()) {
        showToast(QStringLiteral("作业下发需要配置 IoT 对象存储服务"));
        return;
    }
    m_jobArtifact.clear();
    setWorkflow(Workflow::JobUpload, QStringLiteral("正在上传 maker-sdk JobArtifact"));
    m_assets.uploadFile(QStringLiteral("job"), m_process.jobPath(), m_process.jobMime());
}

void AppController::openSelectedCommunityWorkNow()
{
    if (workflowBusy()) {
        showToast(QStringLiteral("请等待当前操作完成：%1").arg(m_workflowStatus));
        return;
    }
    if (!m_assets.configured()) {
        showToast(QStringLiteral("社区工程下载需要配置 IoT 对象存储服务"));
        return;
    }
    const auto detail = m_community.workDetail();
    const auto workId = detail.value(QStringLiteral("work_id")).toString();
    QVariantMap projectArtifact;
    int projectCount = 0;
    const auto artifacts = detail.value(QStringLiteral("artifacts")).toList();
    for (const auto &value : artifacts) {
        const auto artifact = value.toMap();
        if (artifact.value(QStringLiteral("kind")).toString() == QStringLiteral("project")) {
            projectArtifact = artifact;
            ++projectCount;
        }
    }
    if (workId.isEmpty() || projectCount != 1 || !m_community.workDetailOpenable()) {
        showToast(QStringLiteral("所选社区作品没有可用的工程归档"));
        return;
    }
    const auto cacheRoot = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/community");
    const auto projectsRoot = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
        + QStringLiteral("/Cavo Projects");
    if (!QDir().mkpath(cacheRoot) || !QDir().mkpath(projectsRoot)) {
        showToast(QStringLiteral("无法创建社区工程的本地目录"));
        return;
    }
    const auto nonce = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_communityArchivePath = cacheRoot + QLatin1Char('/') + nonce + QStringLiteral(".cavo");
    m_communityImportRoot = projectsRoot + QStringLiteral("/Community-") + nonce.left(8);
    setWorkflow(Workflow::CommunityDownloading, QStringLiteral("正在下载并校验社区工程归档"));
    m_assets.downloadArtifact(projectArtifact, m_communityArchivePath);
}

QString AppController::preparePublishThumbnail()
{
    if (workflowBusy()) {
        showToast(QStringLiteral("请等待当前操作完成：%1").arg(m_workflowStatus));
        return {};
    }
    if (m_project.revision() == 0 || !m_project.sdkAvailable()) {
        showToast(QStringLiteral("请先创建或打开 maker-sdk 工程"));
        return {};
    }
    if (!m_community.configured() || !m_community.authenticated()) {
        showToast(QStringLiteral("发布需要配置社区端点和访问令牌"));
        return {};
    }
    if (!m_assets.configured()) {
        showToast(QStringLiteral("发布需要配置 IoT 对象存储服务"));
        return {};
    }
    const auto cacheRoot = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/publish");
    if (!QDir().mkpath(cacheRoot)) {
        showToast(QStringLiteral("无法创建发布临时目录"));
        return {};
    }
    m_preparedThumbnailPath = cacheRoot + QStringLiteral("/thumbnail-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".png");
    return m_preparedThumbnailPath;
}

void AppController::publishCurrentProject(const QString &thumbnailPath)
{
    if (workflowBusy()) {
        showToast(QStringLiteral("请等待当前操作完成：%1").arg(m_workflowStatus));
        return;
    }
    QFile thumbnail(thumbnailPath);
    if (thumbnailPath != m_preparedThumbnailPath || !thumbnail.open(QIODevice::ReadOnly)
        || thumbnail.size() <= 0
        || thumbnail.read(8) != QByteArray::fromHex("89504e470d0a1a0a")) {
        publishThumbnailFailed();
        return;
    }
    thumbnail.close();
    const auto cacheRoot = QFileInfo(thumbnailPath).absolutePath();
    m_publishThumbnailPath = thumbnailPath;
    m_publishArchivePath = cacheRoot + QStringLiteral("/project-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".cavo");
    m_publishProjectArtifact.clear();
    m_publishThumbnailArtifact.clear();
    m_publishedWorkId.clear();
    setWorkflow(Workflow::PublishSaving, QStringLiteral("正在原子保存当前工程"));
    if (!m_project.saveProject())
        failWorkflow(QStringLiteral("无法启动 maker-sdk 工程保存"));
}

void AppController::publishThumbnailFailed()
{
    if (!m_preparedThumbnailPath.isEmpty())
        QFile::remove(m_preparedThumbnailPath);
    m_preparedThumbnailPath.clear();
    showToast(QStringLiteral("无法从真实画布生成 PNG 缩略图，发布已取消"));
}

void AppController::handleCameraState(const QJsonObject &state)
{
    if (m_workflow != Workflow::CameraWaiting)
        return;
    const auto captureId = state.value(QStringLiteral("capture_id")).toString();
    if (captureId != m_pendingCaptureId)
        return;
    const auto phase = state.value(QStringLiteral("phase")).toString();
    if (phase == QStringLiteral("failed") || phase == QStringLiteral("cancelled")) {
        const auto reason = state.value(QStringLiteral("reason")).toObject();
        failWorkflow(reason.value(QStringLiteral("message")).toString(
            phase == QStringLiteral("cancelled") ? QStringLiteral("相机拍摄已取消")
                                                  : QStringLiteral("相机拍摄失败")));
        return;
    }
    if (phase != QStringLiteral("ready"))
        return;
    const auto image = state.value(QStringLiteral("image")).toObject();
    const auto calibration = state.value(QStringLiteral("calibration")).toObject();
    if (image.value(QStringLiteral("image_id")).toString() != m_pendingImageId
        || image.isEmpty() || calibration.isEmpty()) {
        failWorkflow(QStringLiteral("相机 ready 状态与本次上传对象或标定不匹配"));
        return;
    }
    const QJsonObject metadata{
        {QStringLiteral("capture_id"), captureId},
        {QStringLiteral("image_id"), image.value(QStringLiteral("image_id"))},
        {QStringLiteral("camera_id"), state.value(QStringLiteral("camera_id"))},
        {QStringLiteral("device_id"), state.value(QStringLiteral("device_id"))},
        {QStringLiteral("workspace_id"), calibration.value(QStringLiteral("workspace_id"))},
        {QStringLiteral("content_type"), image.value(QStringLiteral("content_type"))},
        {QStringLiteral("width_px"), image.value(QStringLiteral("width_px"))},
        {QStringLiteral("height_px"), image.value(QStringLiteral("height_px"))},
        {QStringLiteral("size_bytes"), image.value(QStringLiteral("size_bytes"))},
        {QStringLiteral("sha256"), image.value(QStringLiteral("sha256"))},
        {QStringLiteral("captured_at"), image.value(QStringLiteral("captured_at"))},
        {QStringLiteral("clock_quality"), image.value(QStringLiteral("clock_quality"))},
        {QStringLiteral("calibration"), calibration},
        {QStringLiteral("placement_revision"), state.value(QStringLiteral("placement_revision"))},
        {QStringLiteral("simulated"), state.value(QStringLiteral("simulated"))}};
    setWorkflow(Workflow::CameraCompleting, QStringLiteral("正在云端核验并登记相机照片"));
    m_assets.completePhoto(metadata);
}

void AppController::handleUploadTicket(const QString &purpose, const QJsonObject &ticket)
{
    if (m_workflow != Workflow::CameraTicket || purpose != QStringLiteral("camera.capture"))
        return;
    const auto objectKey = ticket.value(QStringLiteral("object_key")).toString();
    if (objectKey.isEmpty()) {
        failWorkflow(QStringLiteral("相机上传票据缺少稳定对象标识"));
        return;
    }
    m_pendingImageId = objectKey;
    const QJsonObject upload{{QStringLiteral("url"), ticket.value(QStringLiteral("url"))},
                             {QStringLiteral("method"), ticket.value(QStringLiteral("method"))},
                             {QStringLiteral("headers"), ticket.value(QStringLiteral("headers"))},
                             {QStringLiteral("expires_at"), ticket.value(QStringLiteral("expires_at"))}};
    const QJsonObject request{
        {QStringLiteral("capture_id"), m_pendingCaptureId},
        {QStringLiteral("device_id"), qEnvironmentVariable("CAVO_IOT_DEVICE_ID", QStringLiteral("A"))},
        {QStringLiteral("workspace_id"), qEnvironmentVariable("CAVO_IOT_WORKSPACE_ID", QStringLiteral("bed-main"))},
        {QStringLiteral("image_id"), objectKey},
        {QStringLiteral("upload"), upload}};
    setWorkflow(Workflow::CameraWaiting, QStringLiteral("相机正在拍摄并上传真实 JPEG"));
    m_device.capturePhoto(request);
}

void AppController::handleDownloadTicket(const QString &purpose, const QJsonObject &ticket)
{
    if (m_workflow != Workflow::JobTicket || purpose != QStringLiteral("job.download"))
        return;
    if (ticket.value(QStringLiteral("method")).toString() != QStringLiteral("GET")
        || ticket.value(QStringLiteral("url")).toString().isEmpty()) {
        failWorkflow(QStringLiteral("作业下载票据无效"));
        return;
    }
    setWorkflow(Workflow::JobRunning, QStringLiteral("设备正在下载、装载并运行真实 G-code"));
    m_device.startJob({{QStringLiteral("file_url"), ticket.value(QStringLiteral("url"))}});
}

void AppController::handleArtifactUploaded(const QString &purpose, const QVariantMap &artifact)
{
    if (m_workflow == Workflow::JobUpload && purpose == QStringLiteral("job")) {
        m_jobArtifact = artifact;
        setWorkflow(Workflow::JobTicket, QStringLiteral("正在为设备申请短期作业下载票据"));
        m_assets.requestDownloadTicket(QStringLiteral("job.download"),
                                       artifact.value(QStringLiteral("url")).toString());
        return;
    }
    if (m_workflow == Workflow::PublishUploadProject && purpose == QStringLiteral("project")) {
        m_publishProjectArtifact = artifact;
        setWorkflow(Workflow::PublishUploadThumbnail, QStringLiteral("正在上传真实画布缩略图"));
        m_assets.uploadFile(QStringLiteral("thumbnail"), m_publishThumbnailPath,
                            QStringLiteral("image/png"));
        return;
    }
    if (m_workflow == Workflow::PublishUploadThumbnail
        && purpose == QStringLiteral("thumbnail")) {
        m_publishThumbnailArtifact = artifact;
        setWorkflow(Workflow::PublishMcp, QStringLiteral("正在发布社区作品"));
        m_community.publishWork(
            m_project.title(), QStringLiteral("由 Cavo Studio Qt 铭牌工作台发布"),
            QVariantList{m_publishProjectArtifact, m_publishThumbnailArtifact},
            QUuid::createUuid().toString(QUuid::WithoutBraces));
    }
}

void AppController::handleJobState(const QJsonObject &state, bool activeDispatch)
{
    if (m_workflow != Workflow::JobRunning || !activeDispatch)
        return;
    const auto phase = state.value(QStringLiteral("phase")).toString();
    if (phase == QStringLiteral("failed") || phase == QStringLiteral("cancelled")) {
        const auto reason = state.value(QStringLiteral("reason"));
        auto message = reason.toObject().value(QStringLiteral("message")).toString();
        if (message.isEmpty())
            message = reason.toString(phase == QStringLiteral("cancelled")
                                          ? QStringLiteral("设备作业已取消")
                                          : QStringLiteral("设备作业失败"));
        failWorkflow(message);
        return;
    }
    if (phase == QStringLiteral("finished")) {
        m_jobArtifact.clear();
        finishWorkflow(QStringLiteral("设备权威状态已确认作业完成"));
        return;
    }
    if (!phase.isEmpty())
        setWorkflow(Workflow::JobRunning,
                    QStringLiteral("设备作业阶段：%1").arg(phase));
}

void AppController::handleArtifactDownloaded(const QString &path, const QVariantMap &artifact)
{
    if (m_workflow == Workflow::CameraDownloading && path == m_pendingPhotoPath
        && artifact.value(QStringLiteral("kind")).toString()
            == QStringLiteral("camera.background")) {
        const auto calibration = m_pendingPhoto.value(QStringLiteral("calibration")).toObject();
        if (!m_photoBackgroundPath.isEmpty() && m_photoBackgroundPath != path)
            QFile::remove(m_photoBackgroundPath);
        m_photoBackgroundPath = path;
        m_layout.setPhoto(m_pendingPhotoLabel,
                          calibration.value(QStringLiteral("status")).toString()
                              == QStringLiteral("valid"),
                          QUrl::fromLocalFile(path).toString());
        m_pendingCaptureId.clear();
        m_pendingImageId.clear();
        m_pendingPhotoPath.clear();
        m_pendingPhotoLabel.clear();
        m_pendingPhoto = {};
        finishWorkflow(QStringLiteral("真实相机背景已下载、校验并用于材料定位"));
        return;
    }
    if (m_workflow != Workflow::CommunityDownloading || path != m_communityArchivePath
        || artifact.value(QStringLiteral("kind")).toString() != QStringLiteral("project"))
        return;
    setWorkflow(Workflow::CommunityImporting, QStringLiteral("正在由 maker-sdk 校验并导入社区工程"));
    if (!m_project.importArchive(path, m_communityImportRoot))
        failWorkflow(QStringLiteral("无法启动 maker-sdk 社区工程导入"));
}

void AppController::verifyPublishedWork()
{
    if (m_workflow != Workflow::PublishVerifying)
        return;
    const auto detail = m_community.workDetail();
    if (detail.value(QStringLiteral("work_id")).toString() != m_publishedWorkId) {
        failWorkflow(QStringLiteral("发布后的社区回读返回了其他作品"));
        return;
    }
    bool projectVisible = false;
    bool thumbnailVisible = false;
    for (const auto &value : detail.value(QStringLiteral("artifacts")).toList()) {
        const auto artifact = value.toMap();
        if (artifact.value(QStringLiteral("kind")) == QStringLiteral("project")
            && artifact.value(QStringLiteral("url"))
                == m_publishProjectArtifact.value(QStringLiteral("url")))
            projectVisible = true;
        if (artifact.value(QStringLiteral("kind")) == QStringLiteral("thumbnail")
            && artifact.value(QStringLiteral("url"))
                == m_publishThumbnailArtifact.value(QStringLiteral("url")))
            thumbnailVisible = true;
    }
    if (!projectVisible || !thumbnailVisible) {
        failWorkflow(QStringLiteral("社区回读未包含刚上传的工程与缩略图"));
        return;
    }
    finishWorkflow(QStringLiteral("作品已发布并通过社区回读确认可见"));
}

void AppController::setWorkflow(Workflow workflow, const QString &status)
{
    if (m_workflow == workflow && m_workflowStatus == status)
        return;
    m_workflow = workflow;
    m_workflowStatus = status;
    emit workflowChanged();
}

void AppController::failWorkflow(const QString &message)
{
    m_pendingCaptureId.clear();
    m_pendingImageId.clear();
    if (!m_pendingPhotoPath.isEmpty())
        QFile::remove(m_pendingPhotoPath);
    m_pendingPhotoPath.clear();
    m_pendingPhotoLabel.clear();
    m_pendingPhoto = {};
    clearWorkflowFiles();
    m_communityImportRoot.clear();
    m_publishProjectArtifact.clear();
    m_publishThumbnailArtifact.clear();
    m_jobArtifact.clear();
    m_publishedWorkId.clear();
    setWorkflow(Workflow::Idle, QStringLiteral("操作失败"));
    showToast(message);
}

void AppController::finishWorkflow(const QString &message)
{
    clearWorkflowFiles();
    m_publishProjectArtifact.clear();
    m_publishThumbnailArtifact.clear();
    m_jobArtifact.clear();
    m_publishedWorkId.clear();
    setWorkflow(Workflow::Idle, message);
    showToast(message);
}

void AppController::clearWorkflowFiles()
{
    if (!m_communityArchivePath.isEmpty())
        QFile::remove(m_communityArchivePath);
    if (!m_publishArchivePath.isEmpty())
        QFile::remove(m_publishArchivePath);
    if (!m_publishThumbnailPath.isEmpty())
        QFile::remove(m_publishThumbnailPath);
    if (!m_preparedThumbnailPath.isEmpty()
        && m_preparedThumbnailPath != m_publishThumbnailPath)
        QFile::remove(m_preparedThumbnailPath);
    m_communityArchivePath.clear();
    m_localImportRoot.clear();
    m_publishArchivePath.clear();
    m_publishThumbnailPath.clear();
    m_preparedThumbnailPath.clear();
}

void AppController::showToast(const QString &message)
{
    m_toast = message;
    emit toastChanged();
}

void AppController::executeHostTool(const QString &requestId, const QString &tool,
                                    const QJsonObject &arguments)
{
    QJsonObject content;
    if (tool == QStringLiteral("mako__studio__status")) {
        content = {{QStringLiteral("project"), m_project.title()},
                   {QStringLiteral("revision"), static_cast<qint64>(m_project.revision())},
                   {QStringLiteral("maker_sdk_available"), m_project.sdkAvailable()},
                   {QStringLiteral("workspace_state"), m_project.workspaceState()},
                   {QStringLiteral("layout_locked"), m_layout.locked()},
                   {QStringLiteral("cam_state"), m_process.state()}};
    } else if (tool == QStringLiteral("mako__device__status")) {
        content = {{QStringLiteral("connection_state"), m_device.connectionState()},
                   {QStringLiteral("job_phase"), m_device.jobPhase()},
                   {QStringLiteral("job_progress"), m_device.jobProgress()},
                   {QStringLiteral("camera_available"), m_device.cameraAvailable()}};
    } else if (tool == QStringLiteral("mako__community__status")) {
        content = {{QStringLiteral("state"), m_community.state()},
                   {QStringLiteral("configured"), m_community.configured()},
                   {QStringLiteral("loaded_work_count"), m_community.works().size()}};
    } else if (tool == QStringLiteral("mako__project__apply")) {
        const auto accepted = m_project.applyHostEdits(
            requestId,
            arguments.value(QStringLiteral("expected_revision")).toInteger(),
            arguments.value(QStringLiteral("edits")).toArray());
        if (accepted)
            return;
        content = {{QStringLiteral("error"), QStringLiteral("project or arguments unavailable")}};
    } else if (tool == QStringLiteral("mako__project__scene")) {
        if (m_project.snapshotHostProject(requestId))
            return;
        content = {{QStringLiteral("error"), QStringLiteral("project unavailable")}};
    } else if (tool == QStringLiteral("mako__project__check")) {
        if (m_project.checkHostWorkspace(requestId))
            return;
        content = {{QStringLiteral("error"), QStringLiteral("project unavailable")}};
    } else if (tool == QStringLiteral("mako__project__checkout")) {
        if (m_project.checkoutHostWorkspace(
                requestId, arguments.value(QStringLiteral("expected_revision")).toInteger()))
            return;
        content = {{QStringLiteral("error"), QStringLiteral("project or revision unavailable")}};
    } else if (tool == QStringLiteral("mako__project__refresh")) {
        if (m_project.refreshHostWorkspace(
                requestId,
                arguments.value(QStringLiteral("expected_revision")).toInteger(),
                arguments.value(QStringLiteral("workspace_base_token")).toString()))
            return;
        content = {{QStringLiteral("error"), QStringLiteral("project or workspace token unavailable")}};
    } else {
        m_agent.completeHostTool(requestId,
            {{QStringLiteral("ok"), false},
             {QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), QStringLiteral("tool_not_available")},
                                                    {QStringLiteral("message"), QStringLiteral("宿主未注册该能力")},
                                                    {QStringLiteral("retryable"), false},
                                                    {QStringLiteral("details"), QJsonObject{}}}}});
        return;
    }
    if (content.contains(QStringLiteral("error"))) {
        m_agent.completeHostTool(requestId,
            {{QStringLiteral("ok"), false},
             {QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), QStringLiteral("invalid_host_request")},
                                                    {QStringLiteral("message"), content.value(QStringLiteral("error")).toString()},
                                                    {QStringLiteral("retryable"), false},
                                                    {QStringLiteral("details"), QJsonObject{}}}}});
        return;
    }
    m_agent.completeHostTool(requestId,
        {{QStringLiteral("ok"), true},
         {QStringLiteral("content"), content},
         {QStringLiteral("summary"), QStringLiteral("Read current Cavo Studio state")},
         {QStringLiteral("metadata"), QJsonObject{{QStringLiteral("source"), QStringLiteral("maker-desktop")}}}});
}

} // namespace cavo::shell
