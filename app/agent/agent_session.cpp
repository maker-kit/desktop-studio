#include "app/agent/agent_session.h"
#include "app/agent/mako_worker.h"
#include "app/agent/agent_tool_manifest.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUuid>
#include <utility>

namespace cavo::agent {

namespace {

QVariantMap chatMessage(const QString &role, const QString &text)
{
    return {{"id", QUuid::createUuid().toString(QUuid::WithoutBraces)}, {"role", role}, {"text", text}};
}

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
                                         : m_settings->connectionConfigured() ? QStringLiteral("连接已保存，请在设置 → AI 模型中选择模型")
                                         : QStringLiteral("请在设置 → AI 模型中完成连接配置");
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
    MakoWorker::Config config{libraryPath, taskDirectory, studioToolManifest()};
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
        auto message = chatMessage("user", m_submittedText);
        if (!m_submittedReference.isEmpty()) message.insert("reference", m_submittedReference);
        if (m_referenceRevision == m_submittedReferenceRevision) clearReference();
        m_submittedReference.clear();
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
        if (m_draftRevision == m_submittedDraftRevision && m_draft.trimmed() == m_submittedText.trimmed()) setDraft({});
        emit submissionStarted(m_submittedText);
        m_submittedText.clear();
    });
    connect(m_worker, &MakoWorker::hostToolRequested, this,
        [this](const QString &id, const QString &tool, const QJsonObject &arguments) {
            m_toolSteps.append(QVariantMap{{"id", id}, {"tool", tool}, {"state", "running"},
                {"revision", arguments.value("expected_revision").toInteger()}, {"message", QStringLiteral("正在执行 SDK 操作")}});
            emit toolStepsChanged();
        });
    connect(m_worker, &MakoWorker::hostToolRequested, this, &AgentSession::hostToolRequested);
    connect(m_worker, &MakoWorker::hostToolCancelled, this, [this](const QString &id) {
        finishToolSteps(QStringLiteral("cancelled"), QStringLiteral("操作已停止"), id);
    });
    connect(m_worker, &MakoWorker::hostToolCancelled, this, &AgentSession::hostToolCancelled);
    connect(m_worker, &MakoWorker::failed, this, [this](const QString &code, const QString &message) {
        m_inFlight = false;
        m_submittedImage.clear();
        m_submittedText.clear();
        m_state = QStringLiteral("error");
        m_statusLabel = message;
        finishToolSteps(QStringLiteral("error"), message);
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
                    auto message = chatMessage("assistant", text);
                    message.insert("streaming", true);
                    m_messages.append(message);
                }
            }
            emit messagesChanged();
        } else if (type == QStringLiteral("stream_reset")) {
            if (!m_messages.isEmpty() && m_messages.last().toMap().value(QStringLiteral("streaming")).toBool())
                m_messages.removeLast();
            emit messagesChanged();
        } else if (type == QStringLiteral("done")) {
            m_inFlight = false;
            finishToolSteps(m_cancelPending ? QStringLiteral("cancelled") : QStringLiteral("error"),
                m_cancelPending ? QStringLiteral("操作已停止") : QStringLiteral("操作未返回执行结果"));
            const auto answer = event.value(QStringLiteral("answer")).toString();
            if (!m_messages.isEmpty() && m_messages.last().toMap().value(QStringLiteral("streaming")).toBool()) {
                auto last = m_messages.last().toMap();
                last[QStringLiteral("text")] = answer;
                last[QStringLiteral("streaming")] = false;
                m_messages.last() = last;
            } else {
                m_messages.append(chatMessage("assistant", answer));
            }
            m_state = QStringLiteral("ready");
            m_statusLabel = QStringLiteral("AI 回合已完成");
            emit messagesChanged();
            emit stateChanged();
        } else if (type == QStringLiteral("error")) {
            m_inFlight = false;
            m_state = QStringLiteral("error");
            m_statusLabel = event.value(QStringLiteral("message")).toString();
            finishToolSteps(m_cancelPending ? QStringLiteral("cancelled") : QStringLiteral("error"), m_statusLabel);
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
    ++m_draftRevision;
    emit draftChanged();
}

void AgentSession::quoteMessage(const QString &id, const QString &text)
{
    if (id.isEmpty()) return;
    QString body = text, source = QStringLiteral("Cavo");
    bool found = false;
    for (const auto &value : std::as_const(m_messages)) {
        const auto message = value.toMap();
        if (message.value("id") != id) continue;
        source = message.value("role") == "user" ? QStringLiteral("你") : QStringLiteral("Cavo");
        if (!message.value("text").toString().isEmpty()) body = message.value("text").toString();
        found = true;
        break;
    }
    // Supplemental cards belong to this session's displayed task/proposal, not another engine.
    if (!found && id != "welcome" && id != "task-" + m_turnId && !id.startsWith("proposal-")) return;
    if (body.trimmed().isEmpty()) return;
    m_reference = {{"id", id}, {"source", source}, {"text", body}, {"summary", body.simplified().left(512)}};
    ++m_referenceRevision;
    emit referenceChanged();
}

void AgentSession::clearReference()
{
    m_reference.clear();
    ++m_referenceRevision;
    emit referenceChanged();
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
    m_turnContext = m_contextProvider ? m_contextProvider() : QJsonObject{};
    m_submittedReference = m_reference;
    m_submittedReferenceRevision = m_referenceRevision;
    auto excerpt = m_reference.value("summary").toString().left(256);
    while (excerpt.toUtf8().size() > 256) excerpt.chop(1);
    if (!excerpt.isEmpty() && excerpt.back().isHighSurrogate()) excerpt.chop(1);
    if (!m_reference.isEmpty()) m_turnContext.insert("quoted_message", QJsonObject{
        {"source", m_reference.value("source").toString()}, {"text", excerpt}});
    m_inFlight = true;
    m_cancelPending = false;
    m_lastPrompt = text;
    m_turnId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_toolSteps.clear();
    emit toolStepsChanged();
    m_submittedText = text;
    m_submittedDraftRevision = m_draftRevision;
    m_submittedImage = m_imageAttachment;
    m_submittedRevision = ++m_inputRevision;
    m_state = QStringLiteral("running");
    m_statusLabel = QStringLiteral("Cavo 正在思考并调用同一组宿主能力");
    emit attachmentChanged();
    emit stateChanged();
    emit submitRequested(text, m_imageBytes, m_imageAttachment.value(QStringLiteral("mime")).toString(),
                          m_settings->configuration(), m_turnContext);
    return true;
}

void AgentSession::cancel()
{
    if (m_inFlight) m_cancelPending = true;
    ++m_inputRevision;
    emit attachmentChanged();
    if (m_worker)
        emit cancelRequested();
}

void AgentSession::finishToolSteps(const QString &state, const QString &message, const QString &requestId)
{
    bool changed = false;
    for (auto &value : m_toolSteps) {
        auto step = value.toMap();
        if (step.value("state") != "running" || (!requestId.isEmpty() && step.value("id") != requestId)) continue;
        step["state"] = state;
        step["message"] = message;
        value = step;
        changed = true;
    }
    if (changed) emit toolStepsChanged();
}

void AgentSession::completeHostTool(const QString &requestId, const QJsonObject &result)
{
    for (auto &value : m_toolSteps) {
        auto step = value.toMap();
        if (step.value("id") != requestId) continue;
        step["state"] = result.value("ok").toBool() ? "done" : "error";
        step["message"] = result.value("ok").toBool() ? QStringLiteral("SDK 操作已完成")
            : result.value("error").toObject().value("message").toString();
        value = step;
        emit toolStepsChanged();
        break;
    }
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
