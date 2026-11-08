#pragma once

#include "app/project/maker_sdk_port.h"

#include <QObject>
#include <QHash>
#include <QJsonArray>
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
    Q_PROPERTY(QString projectRoot READ projectRoot NOTIFY projectRootChanged)
    Q_PROPERTY(qulonglong revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(QString workspaceState READ workspaceState NOTIFY workspaceStateChanged)

public:
    explicit ProjectSession(std::unique_ptr<MakerSdkPort> port, QObject *parent = nullptr);
    ~ProjectSession() override;

    [[nodiscard]] bool sdkAvailable() const;
    [[nodiscard]] QString providerName() const;
    [[nodiscard]] QString title() const;
    [[nodiscard]] QString projectRoot() const;
    [[nodiscard]] qulonglong revision() const;
    [[nodiscard]] bool dirty() const;
    [[nodiscard]] bool canUndo() const;
    [[nodiscard]] bool canRedo() const;
    [[nodiscard]] QString statusMessage() const;
    [[nodiscard]] QString workspaceState() const;

    Q_INVOKABLE bool createProject(const QString &directory);
    Q_INVOKABLE bool applyCommand(const QString &kind, const QJsonObject &arguments = {});
    Q_INVOKABLE bool generateCam(const QJsonObject &context);
    Q_INVOKABLE bool saveProject();
    Q_INVOKABLE bool checkWorkspace();
    Q_INVOKABLE bool checkoutWorkspace();
    Q_INVOKABLE bool refreshWorkspace();
    Q_INVOKABLE bool exportArchive(const QString &destination);
    Q_INVOKABLE bool importArchive(const QString &archive, const QString &root);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    bool applyHostEdits(const QString &hostRequestId, quint64 expectedRevision,
                        const QJsonArray &edits);
    bool snapshotHostProject(const QString &hostRequestId);
    bool checkHostWorkspace(const QString &hostRequestId);
    bool checkoutHostWorkspace(const QString &hostRequestId, quint64 expectedRevision);
    bool refreshHostWorkspace(const QString &hostRequestId, quint64 expectedRevision,
                              const QString &workspaceBaseToken);

signals:
    void sdkAvailableChanged();
    void titleChanged();
    void projectRootChanged();
    void revisionChanged();
    void dirtyChanged();
    void historyChanged();
    void statusMessageChanged();
    void workspaceStateChanged();
    void projectChanged(qulonglong revision);
    void commandFailed(const QString &code, const QString &message);
    void camGenerated(const QString &planId, const QString &artifactHash,
                      bool physicalMachine, const QString &validation);
    void archiveReady(const QString &path, const QString &sha256, qint64 sizeBytes,
                      int formatVersion);
    void projectImported(const QString &root);
    void hostOperationFinished(const QString &hostRequestId, bool ok,
                               const QString &code, const QString &message,
                               const QJsonObject &payload);
    void createRequested(quint64 requestId, const QString &directory);
    void applyRequested(quint64 requestId, quint64 expectedRevision, const QJsonObject &request);
    void snapshotRequested(quint64 requestId);
    void checkRequested(quint64 requestId);
    void refreshRequested(quint64 requestId, quint64 expectedRevision,
                          const QString &workspaceBaseToken);
    void saveRequested(quint64 requestId, quint64 expectedRevision);
    void checkoutRequested(quint64 requestId, quint64 expectedRevision);
    void camRequested(quint64 requestId, quint64 revision, const QJsonObject &context);
    void exportRequested(quint64 requestId, const QString &destination);
    void importRequested(quint64 requestId, const QString &archive, const QString &root);

private:
    void setStatusMessage(const QString &message);
    quint64 beginOperation(const QString &kind, const QString &hostRequestId = {});
    void handleOperation(quint64 requestId, const QString &operation, bool ok,
                         const QString &code, const QString &message, const QJsonObject &payload);

    QThread m_workerThread;
    MakerSdkWorker *m_worker = nullptr;
    QHash<quint64, QString> m_pendingKinds;
    QHash<quint64, QString> m_hostRequests;
    QString m_title = QStringLiteral("未打开工程");
    QString m_projectRoot;
    QString m_statusMessage = QStringLiteral("等待 maker-sdk 运行库");
    QString m_workspaceState = QStringLiteral("unavailable");
    QString m_workspaceBaseToken;
    std::uint64_t m_revision = 0;
    int m_undoDepth = 0;
    int m_redoDepth = 0;
    bool m_dirty = false;
    bool m_sdkAvailable = false;
    QString m_providerName;
    quint64 m_nextRequestId = 0;
};

} // namespace cavo::project
