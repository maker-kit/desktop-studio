#pragma once

#include <QObject>
#include <QJsonObject>
#include <QString>
#include <QThread>
#include <QVariantList>

namespace cavo::agent { class MakoWorker; }

namespace cavo::agent {

class AgentSession final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString statusLabel READ statusLabel NOTIFY stateChanged)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged)
    Q_PROPERTY(bool configured READ configured CONSTANT)

public:
    explicit AgentSession(QObject *parent = nullptr);
    ~AgentSession() override;

    [[nodiscard]] QString state() const;
    [[nodiscard]] QString statusLabel() const;
    [[nodiscard]] QVariantList messages() const;
    [[nodiscard]] bool configured() const;

    Q_INVOKABLE void submit(const QString &text);
    Q_INVOKABLE void cancel();
    void completeHostTool(const QString &requestId, const QJsonObject &result);
    void setUnavailable(QString reason);

signals:
    void stateChanged();
    void messagesChanged();
    void submissionRejected(const QString &code, const QString &message);
    void hostToolRequested(const QString &requestId, const QString &tool, const QJsonObject &arguments);

    void submitRequested(const QString &text);
    void cancelRequested();
    void closeRequested();
    void toolCompletionRequested(const QString &requestId, const QJsonObject &result);

private:
    QString m_state = QStringLiteral("unavailable");
    QString m_statusLabel = QStringLiteral("mako-core 运行库尚未连接");
    QVariantList m_messages;
    QThread m_workerThread;
    MakoWorker *m_worker = nullptr;
    bool m_configured = false;
};

} // namespace cavo::agent
