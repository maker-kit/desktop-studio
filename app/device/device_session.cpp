#include "app/device/device_session.h"
#include "app/device/iot_app_worker.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>

namespace {

QString iotAppLibraryPath()
{
    const auto configured = qEnvironmentVariable("CAVO_IOT_APP_LIBRARY");
    if (!configured.isEmpty())
        return configured;
    const auto bundled = QDir(QCoreApplication::applicationDirPath())
        .absoluteFilePath(QStringLiteral("../Frameworks/")
                          + QStringLiteral(CAVO_IOT_APP_LIBRARY_NAME));
    return QFileInfo::exists(bundled) ? bundled : QString{};
}

} // namespace

namespace cavo::device {

DeviceSession::DeviceSession(QObject *parent) : QObject(parent)
{
    IotAppWorker::Config config{
        iotAppLibraryPath(),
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
        m_cameraId.clear();
        m_cameraRuntimeId.clear();
        m_cameraDeviceSeq = -1;
        m_jobRuntimeId.clear();
        m_jobDeviceSeq = -1;
        // A closed transport is not an authoritative terminal for a dispatched job.
        if (!m_jobDispatchActive) {
            m_activeJobId.clear();
            m_currentJobId.clear();
        }
        m_simulated = false;
        m_jobPhase = QStringLiteral("none");
        m_jobProgress = -1;
        emit stateChanged();
        emit jobChanged();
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
bool DeviceSession::simulated() const { return m_simulated; }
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
    if (jobRequest.value(QStringLiteral("file_url")).toString().isEmpty()) {
        emit operationRejected(QStringLiteral("job_ticket_required"),
                               QStringLiteral("加工未执行：下载票据缺少 file_url"));
        return;
    }
    m_jobDispatchActive = true;
    m_activeJobId.clear();
    m_currentJobId.clear();
    emit mainRequest(QStringLiteral("device.job.download"), jobRequest);
}

void DeviceSession::setAdapterUnavailable(QString reason)
{
    m_connectionState = QStringLiteral("unavailable");
    m_statusLabel = std::move(reason);
    m_cameraAvailable = false;
    m_jobPhase = QStringLiteral("none");
    m_jobProgress = -1;
    m_simulated = false;
    m_jobDispatchActive = false;
    m_activeJobId.clear();
    m_currentJobId.clear();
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
        const auto reason = message.value(QStringLiteral("reason"));
        auto errorMessage = reason.toObject().value(QStringLiteral("message")).toString();
        if (errorMessage.isEmpty())
            errorMessage = reason.toString(QStringLiteral("IoT 请求失败"));
        handleFailure(QStringLiteral("iot_request_failed"), errorMessage);
        return;
    }
    if (type == QStringLiteral("response")) {
        const auto requestMethod = message.value(QStringLiteral("_request_method")).toString();
        const auto response = message.value(QStringLiteral("response")).toObject();
        if (channel == QStringLiteral("main") && m_jobDispatchActive
            && requestMethod == QStringLiteral("device.job.download")) {
            if (response.value(QStringLiteral("accepted")).toString()
                    != QStringLiteral("download")
                || response.value(QStringLiteral("job_id")).toString().isEmpty()) {
                m_jobDispatchActive = false;
                m_activeJobId.clear();
                handleFailure(QStringLiteral("job_download_rejected"),
                              QStringLiteral("设备未返回已受理的作业标识"));
                return;
            }
            m_activeJobId = response.value(QStringLiteral("job_id")).toString();
            emit jobDispatchAccepted(m_activeJobId);
            if (m_jobPhase == QStringLiteral("downloaded")
                && m_currentJobId == m_activeJobId)
                emit mainRequest(QStringLiteral("device.job.load"), {});
        }
        return;
    }
    if (type != QStringLiteral("event") && type != QStringLiteral("response"))
        return;

    const auto method = message.value(QStringLiteral("method")).toString();
    const auto params = message.value(QStringLiteral("params")).toObject();
    if (channel == QStringLiteral("camera") && method == QStringLiteral("device.camera.state")) {
        const auto cameraId = params.value(QStringLiteral("camera_id")).toString();
        const auto runtimeId = params.value(QStringLiteral("runtime_id")).toString();
        const auto deviceSeq = params.value(QStringLiteral("device_seq")).toInteger(-1);
        if (!cameraId.isEmpty() && !runtimeId.isEmpty() && deviceSeq >= 0) {
            if (cameraId == m_cameraId && runtimeId == m_cameraRuntimeId
                && deviceSeq <= m_cameraDeviceSeq)
                return;
            if (cameraId != m_cameraId || runtimeId != m_cameraRuntimeId)
                m_cameraDeviceSeq = -1;
            m_cameraId = cameraId;
            m_cameraRuntimeId = runtimeId;
            m_cameraDeviceSeq = deviceSeq;
        }
        m_cameraAvailable = params.contains(QStringLiteral("available"))
            ? params.value(QStringLiteral("available")).toBool()
            : true;
        const auto phase = params.value(QStringLiteral("phase")).toString();
        m_connectionState = QStringLiteral("connected");
        m_statusLabel = QStringLiteral("设备 A · 相机状态：%1").arg(phase.isEmpty() ? QStringLiteral("ready") : phase);
        emit stateChanged();
        emit cameraStateReceived(params);
    } else if (method == QStringLiteral("device.job.state") || method == QStringLiteral("job.state")) {
        const auto runtimeId = params.value(QStringLiteral("runtime_id")).toString();
        const auto deviceSeq = params.value(QStringLiteral("device_seq")).toInteger(-1);
        if (!runtimeId.isEmpty() && deviceSeq >= 0) {
            if (runtimeId == m_jobRuntimeId && deviceSeq <= m_jobDeviceSeq)
                return;
            if (runtimeId != m_jobRuntimeId)
                m_jobDeviceSeq = -1;
            m_jobRuntimeId = runtimeId;
            m_jobDeviceSeq = deviceSeq;
        }
        m_connectionState = QStringLiteral("connected");
        m_jobPhase = params.value(QStringLiteral("phase")).toString(QStringLiteral("unknown"));
        const auto progress = params.value(QStringLiteral("progress")).toObject();
        m_jobProgress = progress.value(QStringLiteral("mode")).toString()
                == QStringLiteral("determinate")
            ? progress.value(QStringLiteral("percent")).toInt(-1) : -1;
        m_simulated = params.value(QStringLiteral("simulated")).toBool(false);
        const auto currentJobId = params.value(QStringLiteral("job_id")).toString();
        m_currentJobId = currentJobId;
        const auto isActiveJob = m_jobDispatchActive && !m_activeJobId.isEmpty()
            && currentJobId == m_activeJobId;
        if (isActiveJob && m_jobPhase == QStringLiteral("downloaded"))
            emit mainRequest(QStringLiteral("device.job.load"), {});
        else if (isActiveJob && m_jobPhase == QStringLiteral("loaded"))
            emit mainRequest(QStringLiteral("device.job.start"), {});
        else if (isActiveJob && (m_jobPhase == QStringLiteral("finished")
                 || m_jobPhase == QStringLiteral("failed")
                 || m_jobPhase == QStringLiteral("cancelled"))) {
            m_jobDispatchActive = false;
            m_activeJobId.clear();
        }
        emit stateChanged();
        emit jobChanged();
        emit jobStateReceived(params, isActiveJob);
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
    if (!m_jobDispatchActive) {
        m_activeJobId.clear();
        m_currentJobId.clear();
    }
    emit stateChanged();
    emit operationRejected(code, message);
}

} // namespace cavo::device
