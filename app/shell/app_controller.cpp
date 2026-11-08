#include "app/shell/app_controller.h"
#include "app/project/maker_sdk_adapter.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUuid>

namespace cavo::shell {

AppController::AppController(QObject *parent)
    : QObject(parent),
      m_project(std::make_unique<project::MakerSdkAdapter>(
          qEnvironmentVariable("CAVO_MAKER_SDK_LIBRARY", QStringLiteral(CAVO_DEFAULT_MAKER_SDK_LIBRARY))), this),
      m_layout(this),
      m_process(this),
      m_community(this),
      m_device(this),
      m_agent(this)
{
    m_community.setEndpoint(qEnvironmentVariable("CAVO_COMMUNITY_MCP_URL"));
    m_community.setAccessToken(qEnvironmentVariable("CAVO_COMMUNITY_ACCESS_TOKEN"));

    connect(&m_layout, &layout::LayoutSession::layoutInvalidated,
            &m_process, &process::ProcessSession::invalidate);
    connect(&m_project, &project::ProjectSession::projectChanged, this,
            [this] { m_process.invalidate(QStringLiteral("工程修订已变化")); });
    connect(&m_project, &project::ProjectSession::camGenerated,
            &m_process, &process::ProcessSession::markReady);
    connect(&m_project, &project::ProjectSession::commandFailed, this,
            [this](const QString &, const QString &message) { showToast(message); });
    connect(&m_device, &device::DeviceSession::operationRejected, this,
            [this](const QString &, const QString &message) { showToast(message); });
    connect(&m_device, &device::DeviceSession::photoReady,
            &m_layout, &layout::LayoutSession::setPhoto);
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
device::DeviceSession *AppController::device() { return &m_device; }
agent::AgentSession *AppController::agent() { return &m_agent; }
bool AppController::darkMode() const { return m_darkMode; }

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
    if (m_project.revision() == 0) {
        showToast(QStringLiteral("请先创建或打开工程"));
        return;
    }
    m_process.requestGenerate();
    QJsonObject context{{QStringLiteral("layoutLocked"), true},
                        {QStringLiteral("profileId"), QStringLiteral("cavo-virtual-c-v1")},
                        {QStringLiteral("profileVersion"), QStringLiteral("1")},
                        {QStringLiteral("toleranceMm"), 0.05}};
    if (!m_project.generateCam(context))
        m_process.setUnavailable(m_project.statusMessage());
}

void AppController::createProject()
{
    const auto root = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
        + QStringLiteral("/Cavo Projects/Untitled-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    if (!m_project.createProject(root))
        showToast(m_project.statusMessage());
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
    if (!m_project.applyCommand(QStringLiteral("addObject"),
                                {{QStringLiteral("object"), object}}))
        showToast(m_project.statusMessage());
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
