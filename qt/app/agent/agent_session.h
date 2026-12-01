#pragma once

#include <QObject>
#include <QJsonObject>
#include <QString>
#include <QThread>
#include <QVariantList>
#include <QUrl>
#include <memory>
#include <functional>
#include "app/agent/agent_settings.h"
#include "app/agent/agent_diagnostics.h"

class QTemporaryDir;

namespace cavo::agent { class MakoWorker; }

namespace cavo::agent {

class AgentSession final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString statusLabel READ statusLabel NOTIFY stateChanged)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged)
    Q_PROPERTY(bool configured READ configured NOTIFY configurationChanged)
    Q_PROPERTY(bool imageSupport READ imageSupport NOTIFY configurationChanged)
    Q_PROPERTY(QVariantMap imageAttachment READ imageAttachment NOTIFY attachmentChanged)
    Q_PROPERTY(quint64 inputRevision READ inputRevision NOTIFY attachmentChanged)
    Q_PROPERTY(QString draft READ draft WRITE setDraft NOTIFY draftChanged)
    Q_PROPERTY(QVariantList toolSteps READ toolSteps NOTIFY toolStepsChanged)
    Q_PROPERTY(QString lastPrompt READ lastPrompt NOTIFY toolStepsChanged)
    Q_PROPERTY(QVariantMap reference READ reference NOTIFY referenceChanged)
    Q_PROPERTY(QString turnId READ turnId NOTIFY toolStepsChanged)
    Q_PROPERTY(QString activityLabel READ activityLabel NOTIFY activityChanged)
    Q_PROPERTY(QString actualModel READ actualModel NOTIFY activityChanged)
    Q_PROPERTY(QString modelNotice READ modelNotice NOTIFY activityChanged)
    Q_PROPERTY(QVariantMap outcome READ outcome NOTIFY stateChanged)

public:
    explicit AgentSession(QObject *parent = nullptr, QString taskDirectory = {}, AgentSettings *settings = nullptr,
                          const QJsonObject &furnitureDiscoverySchema = {});
    ~AgentSession() override;

    [[nodiscard]] QString state() const;
    [[nodiscard]] QString statusLabel() const;
    [[nodiscard]] QVariantList messages() const;
    [[nodiscard]] bool configured() const;
    bool imageSupport() const { return m_settings->imageSupport(); }

    [[nodiscard]] QVariantMap imageAttachment() const;
    [[nodiscard]] quint64 inputRevision() const;
    Q_INVOKABLE bool attachImage(const QUrl &source, quint64 expectedRevision);
    Q_INVOKABLE void clearImage();
    Q_INVOKABLE void invalidateImagePicker();
    QString draft() const { return m_draft; }
    QVariantList toolSteps() const { return m_toolSteps; }
    QString lastPrompt() const { return m_lastPrompt; }
    QJsonObject turnContext() const { return m_turnContext; }
    QVariantMap reference() const { return m_reference; }
    QString turnId() const { return m_turnId; }
    QString activityLabel() const { return m_activityLabel; }
    QString actualModel() const { return m_actualModel; }
    QString modelNotice() const { return m_modelNotice; }
    QVariantMap outcome() const { return m_outcome.toVariantMap(); }
    Q_INVOKABLE void quoteMessage(const QString &id, const QString &text);
    Q_INVOKABLE void clearReference();
    void setDraft(const QString &text);
    Q_INVOKABLE bool submit(const QString &text);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE bool startNewConversation();
    void completeHostTool(const QString &requestId, const QJsonObject &result);
    void recordHostStage(const QString &requestId, const QString &stage);
    void recordProposalDecision(const QString &proposalId, const QString &decision);
    void setUnavailable(QString reason);
    void setContextProvider(std::function<QJsonObject()> provider) { m_contextProvider = std::move(provider); }

signals:
    void stateChanged();
    void configurationChanged();
    void messagesChanged();
    void attachmentChanged();
    void draftChanged();
    void toolStepsChanged();
    void referenceChanged();
    void activityChanged();
    void submissionStarted(const QString &text);
    void submissionRejected(const QString &code, const QString &message);
    void hostToolRequested(const QString &requestId, const QString &tool, const QJsonObject &arguments);
    void hostToolCancelled(const QString &requestId);

    void submitRequested(const QString &text, const QByteArray &image, const QString &mime,
                          const cavo::agent::AgentConfiguration &configuration, const QJsonObject &context);
    void cancelRequested();
    void closeRequested();
    void newConversationRequested();
    void toolCompletionRequested(const QString &requestId, const QJsonObject &result);

private:
    void beginToolStep(const QString &id, const QString &tool, const QJsonObject &arguments);
    void settleToolStep(const QString &id, const QJsonObject &result);
    void archiveTurn();
    QJsonObject executionOutcome() const;
    void finishToolSteps(const QString &state, const QString &message, const QString &requestId = {});
    void setActivity(const QString &label);
    void failTurn(const QJsonObject &failure);
    void finishStreamingMessage();
    AgentDiagnostics m_diagnostics;
    QJsonObject m_outcome;
    QJsonObject m_terminalHostFailure;
    QString m_activityLabel;
    QString m_actualModel, m_modelNotice;
    bool m_routeFailed = false;
    QHash<QString, QElapsedTimer> m_modelTimers;
    QJsonObject m_modelDiagnostic;
    QHash<QString, QElapsedTimer> m_toolTimers;
    QString m_state = QStringLiteral("unavailable");
    QString m_statusLabel = QStringLiteral("mako-core 运行库尚未连接");
    QVariantList m_messages;
    QThread m_workerThread;
    MakoWorker *m_worker = nullptr;
    AgentSettings *m_settings;
    std::function<QJsonObject()> m_contextProvider;
    QJsonObject m_turnContext;
    QString m_turnId;
    QVariantMap m_reference;
    QVariantMap m_submittedReference;
    quint64 m_referenceRevision = 0;
    quint64 m_submittedReferenceRevision = 0;
    bool m_configured = false;
    bool m_inFlight = false;
    QVariantMap m_imageAttachment;
    QByteArray m_imageBytes;
    quint64 m_inputRevision = 0;
    quint64 m_submittedRevision = 0;
    QString m_submittedText;
    QString m_draft;
    quint64 m_draftRevision = 0;
    quint64 m_submittedDraftRevision = 0;
    QString m_lastPrompt;
    QVariantList m_toolSteps;
    QVariantMap m_submittedImage;
    std::unique_ptr<QTemporaryDir> m_imageDirectory;
};

} // namespace cavo::agent
