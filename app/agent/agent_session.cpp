#include "app/agent/agent_session.h"
#include "app/agent/mako_worker.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <utility>

namespace cavo::agent {

namespace {

QString makoCoreLibraryPath()
{
    const auto configured = qEnvironmentVariable("CAVO_MAKO_CORE_LIBRARY");
    if (!configured.isEmpty())
        return configured;
    const auto bundled = QDir(QCoreApplication::applicationDirPath())
        .absoluteFilePath(QStringLiteral("../Frameworks/")
                          + QStringLiteral(CAVO_MAKO_CORE_LIBRARY_NAME));
    return QFileInfo::exists(bundled) ? bundled : QString{};
}

} // namespace

AgentSession::AgentSession(QObject *parent, QString taskDirectory, AgentSettings *settings)
    : QObject(parent), m_settings(settings ? settings : AgentSettings::instance())
{
    qRegisterMetaType<AgentConfiguration>();
    connect(m_settings, &AgentSettings::changed, this, [this] {
        emit configurationChanged();
        if (!m_inFlight && m_configured) {
            m_state = configured() ? QStringLiteral("ready") : QStringLiteral("unavailable");
            m_statusLabel = configured() ? QStringLiteral("新配置将在下次发送时生效，会话历史保留")
                                         : QStringLiteral("请在设置 → AI 模型中完成配置");
            emit stateChanged();
        }
    });
    const auto libraryPath = makoCoreLibraryPath();
    m_configured = !libraryPath.isEmpty() && QFileInfo::exists(libraryPath);
    if (!m_configured)
        return;

    if (taskDirectory.isEmpty())
        taskDirectory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
            + QStringLiteral("/agent-task");
    QJsonArray tools{
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__studio__status")},
                    {QStringLiteral("description"), QStringLiteral("Read the current Cavo Studio project and workflow status")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 5000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__device__status")},
                    {QStringLiteral("description"), QStringLiteral("Read the connected device and job state")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 5000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__community__status")},
                    {QStringLiteral("description"), QStringLiteral("Read Cavo Cloud community availability and loaded work count")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 5000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__scene")},
                    {QStringLiteral("description"), QStringLiteral("Read the authoritative scene and revision from the currently open maker-sdk project")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 10000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__apply")},
                    {QStringLiteral("description"), QStringLiteral("Atomically apply structured edits to the currently open maker-sdk project at an expected revision")},
                    {QStringLiteral("input_schema"), QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("object")},
                        {QStringLiteral("required"), QJsonArray{QStringLiteral("expected_revision"), QStringLiteral("edits")}},
                        {QStringLiteral("properties"), QJsonObject{
                            {QStringLiteral("expected_revision"), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                                                              {QStringLiteral("minimum"), 1}}},
                            {QStringLiteral("edits"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                                                  {QStringLiteral("minItems"), 1},
                                                                  {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}}}}}}}},
                    {QStringLiteral("effect"), QStringLiteral("side_effect")},
                    {QStringLiteral("timeout_ms"), 15000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__check")},
                    {QStringLiteral("description"), QStringLiteral("Check whether the maker-sdk AI workspace differs from its checked-out base")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 10000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__checkout")},
                    {QStringLiteral("description"), QStringLiteral("Materialize the current maker-sdk revision into the AI workspace")},
                    {QStringLiteral("input_schema"), QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("object")},
                        {QStringLiteral("required"), QJsonArray{QStringLiteral("expected_revision")}},
                        {QStringLiteral("properties"), QJsonObject{
                            {QStringLiteral("expected_revision"), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                                                              {QStringLiteral("minimum"), 1}}}}}}},
                    {QStringLiteral("effect"), QStringLiteral("side_effect")},
                    {QStringLiteral("timeout_ms"), 15000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__refresh")},
                    {QStringLiteral("description"), QStringLiteral("Refresh validated AI workspace changes into the same maker-sdk project as one undoable checkpoint")},
                    {QStringLiteral("input_schema"), QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("object")},
                        {QStringLiteral("required"), QJsonArray{QStringLiteral("expected_revision"), QStringLiteral("workspace_base_token")}},
                        {QStringLiteral("properties"), QJsonObject{
                            {QStringLiteral("expected_revision"), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                                                              {QStringLiteral("minimum"), 1}}},
                            {QStringLiteral("workspace_base_token"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                                                                  {QStringLiteral("minLength"), 1}}}}}}},
                    {QStringLiteral("effect"), QStringLiteral("side_effect")},
                    {QStringLiteral("timeout_ms"), 15000}}};
    MakoWorker::Config config{libraryPath, taskDirectory,
                              QJsonObject{{QStringLiteral("schema_version"), 1},
                                          {QStringLiteral("provider"), QStringLiteral("mako-tools")},
                                          {QStringLiteral("tools"), tools}}};
    m_worker = new MakoWorker(std::move(config));
    m_worker->moveToThread(&m_workerThread);
    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(this, &AgentSession::submitRequested, m_worker, &MakoWorker::submit);
    connect(this, &AgentSession::cancelRequested, m_worker, &MakoWorker::cancel);
    connect(this, &AgentSession::closeRequested, m_worker, &MakoWorker::close);
    connect(this, &AgentSession::toolCompletionRequested, m_worker, &MakoWorker::completeTool);
    connect(m_worker, &MakoWorker::ready, this, [this] {
        if (m_inFlight)
            return;
        m_state = QStringLiteral("ready");
        m_statusLabel = QStringLiteral("mako-core 已连接");
        emit stateChanged();
    });
    connect(m_worker, &MakoWorker::runStarted, this, [this] {
        QVariantMap message{{QStringLiteral("role"), QStringLiteral("user")},
                            {QStringLiteral("text"), m_submittedText}};
        if (!m_submittedImage.isEmpty())
            message.insert(QStringLiteral("image"), m_submittedImage);
        m_messages.append(message);
        if (m_inputRevision == m_submittedRevision) {
            // Keep the immutable preview alive for its message in the transcript.
            m_imageAttachment.clear();
            m_imageBytes.clear();
            ++m_inputRevision;
            emit attachmentChanged();
        }
        m_submittedImage.clear();
        emit messagesChanged();
        if (m_draft.trimmed() == m_submittedText.trimmed()) setDraft({});
        emit submissionStarted(m_submittedText);
        m_submittedText.clear();
    });
    connect(m_worker, &MakoWorker::hostToolRequested, this, &AgentSession::hostToolRequested);
    connect(m_worker, &MakoWorker::failed, this, [this](const QString &code, const QString &message) {
        m_inFlight = false;
        m_submittedImage.clear();
        m_submittedText.clear();
        m_state = QStringLiteral("error");
        m_statusLabel = message;
        emit stateChanged();
        emit submissionRejected(code, message);
    });
    connect(m_worker, &MakoWorker::eventReceived, this, [this](const QJsonObject &event) {
        const auto type = event.value(QStringLiteral("type")).toString();
        if (type == QStringLiteral("text_delta")) {
            auto text = event.value(QStringLiteral("text")).toString();
            if (!m_messages.isEmpty()) {
                auto last = m_messages.last().toMap();
                if (last.value(QStringLiteral("role")).toString() == QStringLiteral("assistant")
                    && last.value(QStringLiteral("streaming")).toBool()) {
                    last[QStringLiteral("text")] = last.value(QStringLiteral("text")).toString() + text;
                    m_messages.last() = last;
                } else {
                    m_messages.append(QVariantMap{{QStringLiteral("role"), QStringLiteral("assistant")},
                                                  {QStringLiteral("text"), text},
                                                  {QStringLiteral("streaming"), true}});
                }
            }
            emit messagesChanged();
        } else if (type == QStringLiteral("stream_reset")) {
            if (!m_messages.isEmpty() && m_messages.last().toMap().value(QStringLiteral("streaming")).toBool())
                m_messages.removeLast();
            emit messagesChanged();
        } else if (type == QStringLiteral("done")) {
            m_inFlight = false;
            const auto answer = event.value(QStringLiteral("answer")).toString();
            if (!m_messages.isEmpty() && m_messages.last().toMap().value(QStringLiteral("streaming")).toBool()) {
                auto last = m_messages.last().toMap();
                last[QStringLiteral("text")] = answer;
                last[QStringLiteral("streaming")] = false;
                m_messages.last() = last;
            } else {
                m_messages.append(QVariantMap{{QStringLiteral("role"), QStringLiteral("assistant")},
                                              {QStringLiteral("text"), answer}});
            }
            m_state = QStringLiteral("ready");
            m_statusLabel = QStringLiteral("AI 回合已完成");
            emit messagesChanged();
            emit stateChanged();
        } else if (type == QStringLiteral("error")) {
            m_inFlight = false;
            m_state = QStringLiteral("error");
            m_statusLabel = event.value(QStringLiteral("message")).toString();
            emit stateChanged();
        }
    });
    m_state = configured() ? QStringLiteral("ready") : QStringLiteral("unavailable");
    m_statusLabel = configured() ? QStringLiteral("AI 模型已配置，首次发送时启动")
                                 : m_settings->connectionConfigured() ? QStringLiteral("连接已保存，请在设置 → AI 模型中选择模型")
                                 : QStringLiteral("请在设置 → AI 模型中填写 Base URL 和 API Key");
    m_workerThread.start();
}

AgentSession::~AgentSession()
{
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker, &MakoWorker::close, Qt::BlockingQueuedConnection);
        m_workerThread.quit();
        m_workerThread.wait();
    }
}
QString AgentSession::state() const { return m_state; }
QString AgentSession::statusLabel() const { return m_statusLabel; }
QVariantList AgentSession::messages() const { return m_messages; }
bool AgentSession::configured() const { return m_configured && m_settings->configured(); }

void AgentSession::setDraft(const QString &text)
{
    if (m_draft == text) return;
    m_draft = text;
    emit draftChanged();
}

void AgentSession::invalidateImagePicker()
{
    ++m_inputRevision;
    emit attachmentChanged();
}

bool AgentSession::submit(const QString &text)
{
    if (text.trimmed().isEmpty())
        return false;
    if (m_inFlight) {
        emit submissionRejected(QStringLiteral("agent_busy"), QStringLiteral("当前 AI 回合仍在运行"));
        return false;
    }
    if (!m_settings->reload()) {
        m_state = QStringLiteral("error");
        m_statusLabel = m_settings->status();
        emit stateChanged();
        emit submissionRejected(QStringLiteral("agent_configuration_file"), m_statusLabel);
        return false;
    }
    if (!m_settings->configured()) {
        m_state = QStringLiteral("unavailable");
        m_statusLabel = QStringLiteral("连接已保存，请选择或填写模型 ID；当前消息已保留");
        emit stateChanged();
        emit submissionRejected(QStringLiteral("agent_model_missing"), m_statusLabel);
        return false;
    }
    if (!configured()) {
        emit submissionRejected(QStringLiteral("agent_unavailable"),
                                QStringLiteral("消息未发送：%1").arg(m_statusLabel));
        return false;
    }
    if (!m_imageBytes.isEmpty() && !imageSupport()) {
        emit submissionRejected(QStringLiteral("agent_images_disabled"),
                                QStringLiteral("当前模型未启用图片输入，请前往设置或移除图片"));
        return false;
    }
    if (!imageSupport()) {
        for (const auto &message : std::as_const(m_messages)) {
            if (message.toMap().value(QStringLiteral("image")).toMap().isEmpty()) continue;
            emit submissionRejected(QStringLiteral("agent_image_history"),
                                    QStringLiteral("本工程对话历史含图片，请选择支持图像的模型并启用图像输入后继续"));
            return false;
        }
    }
    m_inFlight = true;
    m_submittedText = text;
    m_submittedImage = m_imageAttachment;
    m_submittedRevision = ++m_inputRevision;
    m_state = QStringLiteral("running");
    m_statusLabel = QStringLiteral("Cavo 正在思考并调用同一组宿主能力");
    emit attachmentChanged();
    emit stateChanged();
    emit submitRequested(text, m_imageBytes, m_imageAttachment.value(QStringLiteral("mime")).toString(),
                          m_settings->configuration());
    return true;
}

void AgentSession::cancel()
{
    ++m_inputRevision;
    emit attachmentChanged();
    if (m_worker)
        emit cancelRequested();
}

void AgentSession::completeHostTool(const QString &requestId, const QJsonObject &result)
{
    if (m_worker)
        emit toolCompletionRequested(requestId, result);
}

void AgentSession::setUnavailable(QString reason)
{
    m_state = QStringLiteral("unavailable");
    m_statusLabel = std::move(reason);
    emit stateChanged();
}

} // namespace cavo::agent
