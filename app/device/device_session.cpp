#include "app/device/device_session.h"
#include "app/device/iot_app_worker.h"

#include <QJsonDocument>

namespace cavo::device {

DeviceSession::DeviceSession(QObject *parent) : QObject(parent)
{
    IotAppWorker::Config config{
        qEnvironmentVariable("CAVO_IOT_APP_LIBRARY"),
        qEnvironmentVariable("CAVO_IOT_APP_CONFIG").toUtf8(),
        qEnvironmentVariable("CAVO_IOT_MAIN_TARGET").toUtf8(),
        qEnvironmentVariable("CAVO_IOT_CAMERA_TARGET").toUtf8()};
    m_configured = !config.libraryPath.isEmpty() && !config.appConfig.isEmpty()
        && !config.mainTarget.isEmpty() && !config.cameraTarget.isEmpty();
    if (!m_configured)
        return;

    m_worker = new IotAppWorker(std::move(config));
    m_worker->moveToThread(&m_workerThread);
    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(this, &DeviceSession::connectRequested, m_worker, &IotAppWorker::connectHandles);
    connect(this, &DeviceSession::closeRequested, m_worker, &IotAppWorker::close);
    connect(this, &DeviceSession::mainRequest, m_worker, &IotAppWorker::sendMain);
    connect(this, &DeviceSession::cameraRequest, m_worker, &IotAppWorker::sendCamera);
    connect(m_worker, &IotAppWorker::connected, this, [this] {
        m_connectionState = QStringLiteral("recovering");
        m_statusLabel = QStringLiteral("已连接，正在读取设备权威快照");
        emit stateChanged();
    });
    connect(m_worker, &IotAppWorker::closed, this, [this] {
        m_connectionState = QStringLiteral("disconnected");
        m_statusLabel = QStringLiteral("设备连接已关闭");
        m_cameraAvailable = false;
        emit stateChanged();
    });
    connect(m_worker, &IotAppWorker::failed, this, &DeviceSession::handleFailure);
    connect(m_worker, &IotAppWorker::messageReceived, this, &DeviceSession::handleMessage);
    m_connectionState = QStringLiteral("disconnected");
    m_statusLabel = QStringLiteral("IoT App SDK 已配置，等待连接");
    m_workerThread.start();
}

DeviceSession::~DeviceSession()
{
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker, &IotAppWorker::close, Qt::BlockingQueuedConnection);
        m_workerThread.quit();
        m_workerThread.wait();
    }
}
QString DeviceSession::connectionState() const { return m_connectionState; }
QString DeviceSession::statusLabel() const { return m_statusLabel; }
bool DeviceSession::cameraAvailable() const { return m_cameraAvailable; }
QString DeviceSession::jobPhase() const { return m_jobPhase; }
int DeviceSession::jobProgress() const { return m_jobProgress; }
bool DeviceSession::configured() const { return m_configured; }

void DeviceSession::connectDevice()
{
    if (!m_configured) {
        rejectUnavailable(QStringLiteral("连接设备"));
        return;
    }
    m_connectionState = QStringLiteral("connecting");
    m_statusLabel = QStringLiteral("正在连接主设备与相机");
    emit stateChanged();
    emit connectRequested();
}

void DeviceSession::disconnectDevice()
{
    if (m_worker)
        emit closeRequested();
}

void DeviceSession::capturePhoto(const QJsonObject &captureRequest)
{
    if (m_connectionState != QStringLiteral("connected") || !m_cameraAvailable) {
        rejectUnavailable(QStringLiteral("设备拍照"));
        return;
    }
    if (captureRequest.isEmpty()) {
        emit operationRejected(QStringLiteral("capture_ticket_required"),
                               QStringLiteral("拍照未执行：需要真实对象存储上传票据"));
        return;
    }
    emit cameraRequest(QStringLiteral("device.camera.capture"), captureRequest);
}

void DeviceSession::startJob(const QJsonObject &jobRequest)
{
    if (m_connectionState != QStringLiteral("connected")) {
        rejectUnavailable(QStringLiteral("开始加工"));
        return;
    }
    if (jobRequest.isEmpty()) {
        emit operationRejected(QStringLiteral("job_artifact_required"),
                               QStringLiteral("加工未执行：需要真实 CAM 产物与计划标识"));
        return;
    }
    emit mainRequest(QStringLiteral("device.job.start"), jobRequest);
}

void DeviceSession::setAdapterUnavailable(QString reason)
{
    m_connectionState = QStringLiteral("unavailable");
    m_statusLabel = std::move(reason);
    m_cameraAvailable = false;
    m_jobPhase = QStringLiteral("none");
    m_jobProgress = -1;
    emit stateChanged();
    emit jobChanged();
}

void DeviceSession::rejectUnavailable(const QString &operation)
{
    const auto message = QStringLiteral("%1未执行：%2").arg(operation, m_statusLabel);
    emit operationRejected(QStringLiteral("iot_unavailable"), message);
}

void DeviceSession::handleMessage(const QString &channel, const QJsonObject &message)
{
    const auto type = message.value(QStringLiteral("type")).toString();
    if (type == QStringLiteral("failed")) {
        handleFailure(QStringLiteral("iot_request_failed"),
                      message.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString());
        return;
    }
    if (type != QStringLiteral("event") && type != QStringLiteral("response"))
        return;

    const auto method = message.value(QStringLiteral("method")).toString();
    const auto params = message.value(QStringLiteral("params")).toObject();
    if (channel == QStringLiteral("camera") && method == QStringLiteral("device.camera.state")) {
        m_cameraAvailable = params.value(QStringLiteral("available")).toBool(true);
        const auto phase = params.value(QStringLiteral("phase")).toString();
        m_connectionState = QStringLiteral("connected");
        m_statusLabel = QStringLiteral("设备 A · 相机状态：%1").arg(phase.isEmpty() ? QStringLiteral("ready") : phase);
        const auto image = params.value(QStringLiteral("image")).toObject();
        const auto calibration = params.value(QStringLiteral("calibration")).toObject();
        if (phase == QStringLiteral("ready") && !image.isEmpty()) {
            const auto label = QStringLiteral("%1 · %2")
                .arg(image.value(QStringLiteral("device_id")).toString(QStringLiteral("设备相机")),
                     image.value(QStringLiteral("captured_at")).toString(QStringLiteral("时间未知")));
            emit photoReady(label, calibration.value(QStringLiteral("valid")).toBool(false));
        }
        emit stateChanged();
    } else if (method == QStringLiteral("device.job.state") || method == QStringLiteral("job.state")) {
        m_connectionState = QStringLiteral("connected");
        m_jobPhase = params.value(QStringLiteral("phase")).toString(QStringLiteral("unknown"));
        m_jobProgress = params.value(QStringLiteral("progress")).toInt(-1);
        emit stateChanged();
        emit jobChanged();
    } else if (type == QStringLiteral("event")) {
        m_connectionState = QStringLiteral("connected");
        m_statusLabel = QStringLiteral("设备已连接并返回权威状态");
        emit stateChanged();
    }
}

void DeviceSession::handleFailure(const QString &code, const QString &message)
{
    m_connectionState = QStringLiteral("error");
    m_statusLabel = message;
    m_cameraAvailable = false;
    emit stateChanged();
    emit operationRejected(code, message);
}

} // namespace cavo::device
