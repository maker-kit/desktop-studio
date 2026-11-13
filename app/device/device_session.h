#pragma once

#include <QObject>
#include <QJsonObject>
#include <QString>
#include <QThread>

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
    Q_PROPERTY(bool configured READ configured CONSTANT)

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
    bool jobDispatchPending() const { return m_jobDispatchActive; }

    Q_INVOKABLE void connectDevice();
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

    void connectRequested();
    void closeRequested();
    void mainRequest(const QString &method, const QJsonObject &params);
    void cameraRequest(const QString &method, const QJsonObject &params);

private:
    void rejectUnavailable(const QString &operation);

private slots:
    void handleMessage(const QString &channel, const QJsonObject &message);

private:
    void handleFailure(const QString &code, const QString &message);

    QThread m_workerThread;
    IotAppWorker *m_worker = nullptr;
    QString m_connectionState = QStringLiteral("unavailable");
    QString m_statusLabel = QStringLiteral("IoT App SDK 原生边界尚未连接");
    QString m_jobPhase = QStringLiteral("none");
    QString m_cameraId;
    QString m_cameraRuntimeId;
    QString m_jobRuntimeId;
    QString m_activeJobId;
    QString m_currentJobId;
    qint64 m_cameraDeviceSeq = -1;
    qint64 m_jobDeviceSeq = -1;
    int m_jobProgress = -1;
    bool m_cameraAvailable = false;
    bool m_simulated = false;
    bool m_jobDispatchActive = false;
    bool m_configured = false;
};

} // namespace cavo::device
