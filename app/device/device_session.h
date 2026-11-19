#pragma once

#include <QObject>
#include <QJsonObject>
#include <QString>
#include <QThread>
#include <QSet>
#include <QTimer>

#include <memory>

namespace cavo::device { class IotAppWorker; }

namespace cavo::device {

class DeviceSession final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString connectionState READ connectionState NOTIFY stateChanged)
    Q_PROPERTY(QString statusLabel READ statusLabel NOTIFY stateChanged)
    Q_PROPERTY(bool cameraAvailable READ cameraAvailable NOTIFY stateChanged)
    Q_PROPERTY(QString jobPhase READ jobPhase NOTIFY jobChanged)
    Q_PROPERTY(int jobProgress READ jobProgress NOTIFY jobChanged)
    Q_PROPERTY(bool simulated READ simulated NOTIFY jobChanged)
    Q_PROPERTY(bool configured READ configured NOTIFY stateChanged)
    Q_PROPERTY(QString dispatchStage READ dispatchStage NOTIFY jobChanged)
    Q_PROPERTY(QString deviceId READ deviceId NOTIFY stateChanged)
    Q_PROPERTY(QString runtimeId READ runtimeId NOTIFY stateChanged)
    Q_PROPERTY(QString connectionErrorCode READ connectionErrorCode NOTIFY stateChanged)
    Q_PROPERTY(QString diagnosticLogPath READ diagnosticLogPath CONSTANT)
    Q_PROPERTY(QString dispatchStatusLabel READ dispatchStatusLabel NOTIFY jobChanged)
    Q_PROPERTY(qint64 downloadReceived READ downloadReceived NOTIFY jobChanged)
    Q_PROPERTY(qint64 downloadTotal READ downloadTotal NOTIFY jobChanged)

public:
    explicit DeviceSession(QObject *parent = nullptr);
    ~DeviceSession() override;

    [[nodiscard]] QString connectionState() const;
    [[nodiscard]] QString statusLabel() const;
    [[nodiscard]] bool cameraAvailable() const;
    [[nodiscard]] QString jobPhase() const;
    [[nodiscard]] int jobProgress() const;
    [[nodiscard]] bool simulated() const;
    [[nodiscard]] bool configured() const;
    bool switchingBlocked() const;
    bool jobSwitchingBlocked() const;
    bool configureAccount(const QJsonObject &config, const QString &deviceId);
    bool configureDemo();
    bool clearConfiguration();
    bool jobDispatchPending() const { return m_jobDispatchActive; }
    bool preparationNotStarted() const { return m_jobDispatchActive && !m_startSent; }
    QString dispatchStage() const;
    QString deviceId() const { return m_deviceId; }
    QString runtimeId() const { return m_jobRuntimeId; }
    QString connectionErrorCode() const { return m_connectionErrorCode; }
    QString diagnosticLogPath() const;
    QString dispatchStatusLabel() const;
    qint64 downloadReceived() const { return m_downloadReceived; }
    qint64 downloadTotal() const { return m_downloadTotal; }
    bool canAbandonPreparation() const;
    bool abandonPreparation();
    void logJobDiagnostic(const QString &event, const QJsonObject &metadata = {}) const;
    bool startReady() const { return startGuardValid()
        && (m_dispatchStage == DispatchStage::ReadyToStart || m_dispatchStage == DispatchStage::AwaitingStartConfirmation); }
    Q_INVOKABLE bool requestStartConfirmation();
    bool confirmStart(const QString &jobId);
    Q_INVOKABLE void cancelStartConfirmation();
    Q_INVOKABLE void cancelJob();

    Q_INVOKABLE void connectDevice();
    Q_INVOKABLE bool synchronizeState();
    Q_INVOKABLE void disconnectDevice();
    Q_INVOKABLE void capturePhoto(const QJsonObject &captureRequest = {});
    Q_INVOKABLE void startJob(const QJsonObject &jobRequest = {});
    void setAdapterUnavailable(QString reason);

signals:
    void stateChanged();
    void jobChanged();
    void operationRejected(const QString &code, const QString &message);
    void cameraStateReceived(const QJsonObject &state);
    void jobStateReceived(const QJsonObject &state, bool activeDispatch);
    void jobDispatchAccepted(const QString &jobId);
    void startConfirmationRequested(const QString &jobId);

    void connectRequested();
    void closeRequested();
    void mainRequest(const QString &method, const QJsonObject &params);
    void cameraRequest(const QString &method, const QJsonObject &params);

private:
    void applyConfiguration(const QByteArray &app, const QByteArray &main, const QByteArray &camera);
    void stopWorker();
    void rejectUnavailable(const QString &operation);
    void beginRecovery();
    void markDispatchUnknown(const QString &reason = "transport_lost");
    bool acceptMainState(const QJsonObject &params, bool position);
    void updateConnection();
    void advanceDispatch();
    void failDispatch(const QString &code, const QString &message);
    bool startGuardValid() const;
    void recordDiagnostic(const QString &event, const QString &code = {}, const QString &method = {}, qint64 requestId = -1,
                          const QJsonObject &metadata = {}) const;

private slots:
    void handleConnected();
    void transportClosed();
    void handleMessage(const QString &channel, const QJsonObject &message);
    void snapshotTimedOut();
    void dispatchTimedOut();
    void handleFailure(const QString &code, const QString &message);

private:
    QThread m_workerThread;
    IotAppWorker *m_worker = nullptr;
    quint64 m_workerGeneration = 0;
    QByteArray m_demoApp, m_demoMain, m_demoCamera;
    QString m_connectionState = QStringLiteral("unavailable");
    QString m_statusLabel = QStringLiteral("IoT App SDK 原生边界尚未连接");
    QString m_connectionErrorCode;
    QString m_dispatchReason;
    qint64 m_downloadReceived = -1;
    qint64 m_downloadTotal = -1;
    bool m_startSent = false;
    QTimer m_snapshotTimer;
    QTimer m_dispatchTimer;
    bool m_hasLibrary = false;
    bool m_hasAppConfig = false;
    bool m_hasMainTarget = false;
    QString m_jobPhase = QStringLiteral("none");
    QString m_cameraId;
    QString m_cameraRuntimeId;
    QString m_jobRuntimeId;
    QString m_dispatchRuntimeId;
    QString m_deviceId;
    QString m_homing;
    QString m_homingReason;
    QJsonObject m_lastJobState;
    QSet<QString> m_retiredRuntimes;
    QString m_activeJobId;
    QString m_currentJobId;
    qint64 m_cameraDeviceSeq = -1;
    qint64 m_jobDeviceSeq = -1;
    qint64 m_positionDeviceSeq = -1;
    qint64 m_homeAfterSeq = -1;
    int m_jobProgress = -1;
    bool m_cameraAvailable = false;
    bool m_simulated = false;
    bool m_jobDispatchActive = false;
    bool m_haveJobSnapshot = false;
    bool m_havePositionSnapshot = false;
    bool m_observationOnly = false;
    bool m_ownershipConflicted = false;
    bool m_cancelRequested = false;
    bool m_cancelSent = false;
    enum class DispatchStage {
        None, AwaitingAcceptance, AwaitingDownloaded, AwaitingLoaded, AwaitingHomed,
        ReadyToStart, AwaitingStartConfirmation, AwaitingRunning, Running, AwaitingCancelled,
        Finished, Failed, Cancelled, TerminalUnknown
    };
    DispatchStage m_dispatchStage = DispatchStage::None;
    bool m_configured = false;
};

} // namespace cavo::device
