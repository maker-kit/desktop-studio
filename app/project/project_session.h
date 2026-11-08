#pragma once

#include "app/project/maker_sdk_port.h"

#include <QObject>
#include <QHash>
#include <QThread>
#include <QString>

#include <memory>

namespace cavo::project {

class MakerSdkWorker;

class ProjectSession final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool sdkAvailable READ sdkAvailable NOTIFY sdkAvailableChanged)
    Q_PROPERTY(QString providerName READ providerName NOTIFY sdkAvailableChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(qulonglong revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)

public:
    explicit ProjectSession(std::unique_ptr<MakerSdkPort> port, QObject *parent = nullptr);
    ~ProjectSession() override;

    [[nodiscard]] bool sdkAvailable() const;
    [[nodiscard]] QString providerName() const;
    [[nodiscard]] QString title() const;
    [[nodiscard]] qulonglong revision() const;
    [[nodiscard]] bool dirty() const;
    [[nodiscard]] bool canUndo() const;
    [[nodiscard]] bool canRedo() const;
    [[nodiscard]] QString statusMessage() const;

    Q_INVOKABLE bool createProject(const QString &directory);
    Q_INVOKABLE bool applyCommand(const QString &kind, const QJsonObject &arguments = {});
    Q_INVOKABLE bool generateCam(const QJsonObject &context);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

signals:
    void sdkAvailableChanged();
    void titleChanged();
    void revisionChanged();
    void dirtyChanged();
    void historyChanged();
    void statusMessageChanged();
    void projectChanged(qulonglong revision);
    void commandFailed(const QString &code, const QString &message);
    void camGenerated(const QString &planId, const QString &artifactHash,
                      bool physicalMachine, const QString &validation);
    void createRequested(quint64 requestId, const QString &directory);
    void applyRequested(quint64 requestId, quint64 expectedRevision, const QJsonObject &request);
    void camRequested(quint64 requestId, quint64 revision, const QJsonObject &context);

private:
    void setStatusMessage(const QString &message);
    void handleOperation(quint64 requestId, const QString &operation, bool ok,
                         const QString &code, const QString &message, const QJsonObject &payload);

    QThread m_workerThread;
    MakerSdkWorker *m_worker = nullptr;
    QHash<quint64, QString> m_pendingKinds;
    QString m_title = QStringLiteral("未打开工程");
    QString m_statusMessage = QStringLiteral("等待 maker-sdk 运行库");
    std::uint64_t m_revision = 0;
    int m_undoDepth = 0;
    int m_redoDepth = 0;
    bool m_dirty = false;
    bool m_sdkAvailable = false;
    QString m_providerName;
    quint64 m_nextRequestId = 0;
};

} // namespace cavo::project
