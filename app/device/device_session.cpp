#include "app/device/device_session.h"
#include "app/device/iot_app_worker.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QDateTime>
#include <QFile>
#include <QMutex>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QScopeGuard>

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
    m_snapshotTimer.setSingleShot(true);
    m_snapshotTimer.setInterval(10000);
    connect(&m_snapshotTimer, &QTimer::timeout, this, &DeviceSession::snapshotTimedOut);
    m_dispatchTimer.setSingleShot(true);
    m_dispatchTimer.setInterval(15000);
    connect(&m_dispatchTimer, &QTimer::timeout, this, &DeviceSession::dispatchTimedOut);
    m_demoApp = qEnvironmentVariable("CAVO_IOT_APP_CONFIG").toUtf8();
    m_demoMain = qEnvironmentVariable("CAVO_IOT_MAIN_TARGET").toUtf8();
    m_demoCamera = qEnvironmentVariable("CAVO_IOT_CAMERA_TARGET").toUtf8();
    applyConfiguration(m_demoApp, m_demoMain, m_demoCamera);
}

DeviceSession::~DeviceSession() { stopWorker(); }

void DeviceSession::stopWorker()
{
    ++m_workerGeneration;
    m_snapshotTimer.stop(); m_dispatchTimer.stop();
    if (!m_worker) return;
    disconnect(this, nullptr, m_worker, nullptr);
    disconnect(m_worker, nullptr, this, nullptr);
    QMetaObject::invokeMethod(m_worker, &IotAppWorker::close, Qt::BlockingQueuedConnection);
    m_workerThread.quit(); m_workerThread.wait(); m_worker = nullptr;
}

bool DeviceSession::switchingBlocked() const
{
    return jobSwitchingBlocked() || m_connectionState == "recovering" || m_connectionState == "connecting";
}

bool DeviceSession::jobSwitchingBlocked() const
{
    const auto last = m_lastJobState.value("phase").toString();
    const auto active = [](const QString &phase) {
        return phase == "downloading" || phase == "downloaded" || phase == "loaded" || phase == "running"
            || phase == "unknown" || phase == "terminal_unknown";
    };
    return m_jobDispatchActive || m_dispatchStage == DispatchStage::TerminalUnknown
        || active(m_jobPhase) || active(last);
}

bool DeviceSession::configureAccount(const QJsonObject &config, const QString &deviceId)
{
    static const QRegularExpression id("^[A-Za-z0-9._:-]{1,128}$");
    if (switchingBlocked() || !id.match(deviceId).hasMatch() || config.value("app_id").toString().isEmpty()
        || !config.value("broker").isObject()) return false;
    applyConfiguration(QJsonDocument(config).toJson(QJsonDocument::Compact),
        QJsonDocument(QJsonObject{{"role", "device"}, {"id", deviceId}}).toJson(QJsonDocument::Compact), {});
    return configured();
}

bool DeviceSession::configureDemo()
{
    if (switchingBlocked() || m_demoApp.isEmpty()) return false;
    applyConfiguration(m_demoApp, m_demoMain, m_demoCamera);
    return configured();
}

bool DeviceSession::clearConfiguration()
{
    if (switchingBlocked()) return false;
    applyConfiguration({}, {}, {}); return true;
}

void DeviceSession::applyConfiguration(const QByteArray &app, const QByteArray &main, const QByteArray &camera)
{
    stopWorker();
    m_jobPhase = "none"; m_jobProgress = -1; m_simulated = false;
    m_cameraAvailable = false; m_cameraId.clear(); m_cameraRuntimeId.clear();
    m_jobRuntimeId.clear(); m_dispatchRuntimeId.clear(); m_homing.clear(); m_homingReason.clear();
    m_lastJobState = {}; m_retiredRuntimes.clear(); m_activeJobId.clear(); m_currentJobId.clear();
    m_cameraDeviceSeq = m_jobDeviceSeq = m_positionDeviceSeq = m_homeAfterSeq = -1;
    m_haveJobSnapshot = m_havePositionSnapshot = false;
    m_observationOnly = m_ownershipConflicted = m_cancelRequested = m_cancelSent = false;
    m_startSent = m_jobDispatchActive = false; m_dispatchStage = DispatchStage::None;
    m_downloadReceived = m_downloadTotal = -1; m_dispatchReason.clear();
    m_connectionState = "unavailable"; m_connectionErrorCode.clear();
    IotAppWorker::Config config{iotAppLibraryPath(), app, main, camera};
    m_deviceId = QJsonDocument::fromJson(main).object().value("id").toString();
    m_hasLibrary = QFileInfo::exists(config.libraryPath);
    m_hasAppConfig = !app.isEmpty(); m_hasMainTarget = !m_deviceId.isEmpty();
    m_configured = m_hasLibrary && m_hasAppConfig && m_hasMainTarget;
    if (!m_configured) {
        m_connectionErrorCode = "iot_unconfigured";
        m_statusLabel = QStringLiteral("IoT 未配置：请登录选择设备，或用 run-device-demo.sh 启动开发连接");
        recordDiagnostic("configuration", m_connectionErrorCode);
        emit stateChanged(); emit jobChanged(); return;
    }
    const auto document = QJsonDocument::fromJson(app);
    if (!document.isObject() || document.object().value("app_id").toString().isEmpty()
        || !document.object().value("broker").isObject()) {
        m_configured = false; m_connectionErrorCode = "iot_config_invalid";
        m_statusLabel = QStringLiteral("IoT App 配置格式无效：需要 JSON app_id 与 broker");
        recordDiagnostic("configuration", m_connectionErrorCode);
        emit stateChanged(); emit jobChanged(); return;
    }
    m_worker = new IotAppWorker(std::move(config));
    m_worker->moveToThread(&m_workerThread);
    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(this, &DeviceSession::connectRequested, m_worker, &IotAppWorker::connectHandles);
    connect(this, &DeviceSession::closeRequested, m_worker, &IotAppWorker::close);
    connect(this, &DeviceSession::mainRequest, m_worker, &IotAppWorker::sendMain);
    connect(this, &DeviceSession::cameraRequest, m_worker, &IotAppWorker::sendCamera);
    // Queued deliveries from a released worker cannot mutate the newly selected device.
    const auto generation = m_workerGeneration;
    connect(m_worker, &IotAppWorker::connected, this, [this, generation] {
        if (generation == m_workerGeneration) handleConnected();
    });
    connect(m_worker, &IotAppWorker::closed, this, [this, generation] {
        if (generation == m_workerGeneration) transportClosed();
    });
    connect(m_worker, &IotAppWorker::failed, this, [this, generation](const QString &code, const QString &message) {
        if (generation == m_workerGeneration) handleFailure(code, message);
    });
    connect(m_worker, &IotAppWorker::messageReceived, this, [this, generation](const QString &channel, const QJsonObject &message) {
        if (generation == m_workerGeneration) handleMessage(channel, message);
    });
    connect(m_worker, &IotAppWorker::diagnostic, this,
        [this, generation](const QString &event, const QString &code, const QString &method, qint64 requestId, const QJsonObject &metadata) {
            if (generation == m_workerGeneration) recordDiagnostic(event, code, method, requestId, metadata);
        });
    connect(m_worker, &IotAppWorker::cameraUnavailable, this, [this, generation] {
        if (generation != m_workerGeneration) return;
        m_cameraAvailable = false; emit stateChanged();
    });
    connect(m_worker, &IotAppWorker::cameraConnected, this, [this, generation] {
        if (generation == m_workerGeneration) emit cameraRequest("device.camera.get_status", {});
    });
    m_connectionState = "disconnected";
    m_statusLabel = QStringLiteral("IoT App SDK 已配置，等待连接");
    recordDiagnostic("configuration", "ready");
    m_workerThread.start(); emit stateChanged(); emit jobChanged();
}

QString DeviceSession::connectionState() const { return m_connectionState; }
QString DeviceSession::statusLabel() const { return m_statusLabel; }
bool DeviceSession::cameraAvailable() const { return m_cameraAvailable; }
QString DeviceSession::jobPhase() const { return m_jobPhase; }
int DeviceSession::jobProgress() const { return m_jobProgress; }
bool DeviceSession::simulated() const { return m_simulated; }
bool DeviceSession::configured() const { return m_configured; }

QString DeviceSession::diagnosticLogPath() const
{
    const auto overridePath = qEnvironmentVariable("CAVO_IOT_LOG_PATH");
    return overridePath.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
        + "/logs/iot.jsonl" : overridePath;
}

void DeviceSession::logJobDiagnostic(const QString &event, const QJsonObject &metadata) const
{
    recordDiagnostic(event, {}, {}, -1, metadata);
}

void DeviceSession::recordDiagnostic(const QString &event, const QString &code, const QString &method, qint64 requestId,
                                    const QJsonObject &metadata) const
{
    // Fixed metadata only: never serialize config, error messages, params or URLs.
    QJsonObject record{{"time", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"pid", QCoreApplication::applicationPid()}, {"event", event}, {"code", code},
        {"connection", m_connectionState}, {"dispatch", dispatchStage()}, {"configured", m_configured},
        {"sdk_present", m_hasLibrary}, {"app_config_present", m_hasAppConfig}, {"main_target_present", m_hasMainTarget},
        {"job_snapshot", m_haveJobSnapshot}, {"position_snapshot", m_havePositionSnapshot},
        {"job_watermark", m_jobDeviceSeq}, {"position_watermark", m_positionDeviceSeq},
        {"observation_only", m_observationOnly}, {"ownership_conflicted", m_ownershipConflicted}, {"start_sent", m_startSent}};
    static const QRegularExpression identifier("^[A-Za-z0-9_.:-]{1,128}$");
    if (m_configured && identifier.match(m_deviceId).hasMatch()) record.insert("device_id", m_deviceId);
    if (identifier.match(m_jobRuntimeId).hasMatch()) record.insert("runtime_id", m_jobRuntimeId);
    if (identifier.match(m_activeJobId).hasMatch()) record.insert("job_id", m_activeJobId);
    if (identifier.match(m_dispatchRuntimeId).hasMatch()) record.insert("frozen_runtime_id", m_dispatchRuntimeId);
    if (identifier.match(m_jobPhase).hasMatch()) record.insert("phase", m_jobPhase);
    if (identifier.match(m_dispatchReason).hasMatch()) record.insert("dispatch_reason", m_dispatchReason);
    for (const auto *key : {"owner_context_id", "plan_id", "artifact_sha256", "phase", "homing", "previous_dispatch",
                           "observed_runtime_id", "observed_job_id", "ticket_purpose", "process_state",
                           "correlation_id", "operation", "device_id", "store_operation", "credential_kind"}) {
        const auto value = metadata.value(key).toString();
        if (identifier.match(value).hasMatch()) record.insert(key, value);
    }
    static const QSet<QString> assetFailureCodes{"asset_unconfigured", "asset_busy", "asset_reference_invalid",
        "asset_file_invalid", "asset_file_read", "asset_http", "asset_response_invalid", "upload_ticket_invalid",
        "download_ticket_invalid", "asset_upload_failed", "asset_download_failed", "asset_integrity_failed", "asset_write_failed",
        "asset_auth_changed", "invalid_credentials", "unauthenticated", "login_required", "forbidden",
        "conflict", "expired", "rate_limited", "not_found", "secure_store", "credential_missing", "credential_authorization_cancelled", "busy",
        "untrusted_origin", "invalid_argument", "unconfigured", "invalid_response", "unavailable", "timeout", "name_taken", "account_fields_invalid", "login_validation_required"};
    const auto failureCode = metadata.value("failure_code").toString();
    if (assetFailureCodes.contains(failureCode)) record.insert("failure_code", failureCode);
    for (const auto *key : {"device_seq", "source_revision", "artifact_bytes", "uploaded_bytes", "upload_total_bytes",
                           "bytes_received", "bytes_total", "percent", "http_status", "elapsed_ms", "timeout_ms", "os_status"})
        if (metadata.value(key).isDouble()) record.insert(key, metadata.value(key));
    for (const auto *key : {"active_dispatch", "ticket_valid"})
        if (metadata.value(key).isBool()) record.insert(key, metadata.value(key));
    static const QRegularExpression methodPattern("^[a-z][a-z0-9_]*(\\.[a-z][a-z0-9_]*){2}$");
    if (methodPattern.match(method).hasMatch()) record.insert("method", method);
    if (requestId >= 0) record.insert("request_id", requestId);
    const auto bytes = QJsonDocument(record).toJson(QJsonDocument::Compact) + '\n';
    static QMutex mutex;
    const QMutexLocker locker(&mutex);
    const auto path = diagnosticLogPath();
    if (QDir().mkpath(QFileInfo(path).absolutePath())) {
        if (QFileInfo(path).size() >= 256 * 1024) {
            QFile::remove(path + ".1"); QFile::rename(path, path + ".1");
        }
        QFile file(path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Append)) {
            file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            file.write(bytes);
        }
    }
    qInfo().noquote() << "cavo.iot" << bytes.trimmed();
}
QString DeviceSession::dispatchStage() const
{
    switch (m_dispatchStage) {
    case DispatchStage::None: return "none";
    case DispatchStage::AwaitingAcceptance: return "awaiting_download_acceptance";
    case DispatchStage::AwaitingDownloaded: return "awaiting_downloaded";
    case DispatchStage::AwaitingLoaded: return "awaiting_loaded";
    case DispatchStage::AwaitingHomed: return "awaiting_homed";
    case DispatchStage::ReadyToStart: return "ready_to_start";
    case DispatchStage::AwaitingStartConfirmation: return "awaiting_start_confirmation";
    case DispatchStage::AwaitingRunning: return "awaiting_running";
    case DispatchStage::Running: return "running";
    case DispatchStage::AwaitingCancelled: return "awaiting_cancelled";
    case DispatchStage::Finished: return "finished";
    case DispatchStage::Failed: return "failed";
    case DispatchStage::Cancelled: return "cancelled";
    case DispatchStage::TerminalUnknown: return "terminal_unknown";
    }
    return "none";
}

QString DeviceSession::dispatchStatusLabel() const
{
    if (m_dispatchStage != DispatchStage::TerminalUnknown) return {};
    if (m_dispatchReason == "runtime_changed")
        return QStringLiteral("设备运行实例已变化，旧准备归属失效；请重新同步，确认后重新准备");
    if (m_dispatchReason == "ownership_conflict")
        return QStringLiteral("设备当前作业与旧准备不一致，旧作业终态未知，未继续装载或启动");
    if (m_dispatchReason == "state_timeout")
        return m_startSent ? QStringLiteral("15 秒未收到启动后的设备权威状态，作业结果未知；请重新同步，未重发启动命令")
            : QStringLiteral("15 秒未收到准备阶段的设备权威状态，无法确认下载、装载或回零结果；请重新同步，未重发加工命令");
    return QStringLiteral("旧作业终态未知，请重新同步设备状态；未重放加工命令");
}

bool DeviceSession::canAbandonPreparation() const
{
    return m_jobDispatchActive && m_dispatchStage == DispatchStage::TerminalUnknown
        && m_simulated && !m_startSent && m_connectionState == "connected"
        && m_haveJobSnapshot && m_havePositionSnapshot && !m_dispatchRuntimeId.isEmpty()
        && !m_jobRuntimeId.isEmpty() && m_jobRuntimeId != m_dispatchRuntimeId && m_homing != "homing"
        && QStringList{"empty", "downloaded", "loaded", "finished", "failed", "cancelled"}.contains(m_lastJobState.value("phase").toString());
}

bool DeviceSession::abandonPreparation()
{
    if (!canAbandonPreparation()) return false;
    recordDiagnostic("preparation_abandoned", "explicit_new_attempt");
    m_jobDispatchActive = false; m_dispatchStage = DispatchStage::None;
    emit jobChanged(); return true;
}

void DeviceSession::markDispatchUnknown(const QString &reason)
{
    if (!m_jobDispatchActive) return;
    m_dispatchTimer.stop();
    if (m_dispatchReason.isEmpty() || reason == "runtime_changed") m_dispatchReason = reason;
    m_observationOnly = true;
    m_dispatchStage = DispatchStage::TerminalUnknown;
    m_jobPhase = QStringLiteral("terminal_unknown");
    m_jobProgress = -1;
    recordDiagnostic("dispatch_unknown", m_dispatchReason);
}

void DeviceSession::beginRecovery()
{
    markDispatchUnknown();
    m_connectionState = QStringLiteral("recovering");
    m_statusLabel = QStringLiteral("正在读取作业与位置权威快照");
    m_haveJobSnapshot = false;
    m_havePositionSnapshot = false;
    emit stateChanged();
    emit jobChanged();
}

void DeviceSession::handleConnected()
{
    m_connectionErrorCode.clear();
    beginRecovery();
    recordDiagnostic("mqtt_connected");
    m_snapshotTimer.start();
    emit mainRequest(QStringLiteral("device.device.get_status"), {});
}

void DeviceSession::transportClosed()
{
    m_snapshotTimer.stop();
    m_connectionState = m_connectionErrorCode.isEmpty() ? "disconnected" : "error";
    if (m_connectionErrorCode.isEmpty())
        m_statusLabel = m_jobDispatchActive ? QStringLiteral("设备作业终态未知，请恢复连接读取快照") : QStringLiteral("设备连接已关闭");
    m_cameraAvailable = false;
    m_cameraId.clear(); m_cameraRuntimeId.clear(); m_cameraDeviceSeq = -1;
    m_haveJobSnapshot = m_havePositionSnapshot = false;
    markDispatchUnknown();
    if (!m_jobDispatchActive) { m_jobPhase = "none"; m_jobProgress = -1; }
    recordDiagnostic("transport_closed", m_connectionErrorCode);
    emit stateChanged(); emit jobChanged();
}

void DeviceSession::updateConnection()
{
    const auto previous = m_connectionState;
    m_connectionState = m_haveJobSnapshot && m_havePositionSnapshot ? "connected" : "recovering";
    m_statusLabel = m_connectionState == "connected" ? QStringLiteral("设备权威状态已同步") : QStringLiteral("正在读取作业与位置权威快照");
    if (m_connectionState == "connected") {
        m_snapshotTimer.stop(); m_connectionErrorCode.clear();
        if (previous != "connected") recordDiagnostic("snapshots_ready");
    } else if (!m_snapshotTimer.isActive()) m_snapshotTimer.start();
}

void DeviceSession::snapshotTimedOut()
{
    if (m_connectionState == "recovering") {
        recordDiagnostic("snapshot_timeout", "iot_snapshot_unavailable", {}, -1, {{"timeout_ms", m_snapshotTimer.interval()}});
        handleFailure("iot_snapshot_unavailable", {});
    }
}

bool DeviceSession::synchronizeState()
{
    if (m_connectionState != "connected" && m_connectionState != "recovering") return false;
    beginRecovery();
    recordDiagnostic("snapshot_sync_requested");
    m_snapshotTimer.start();
    emit mainRequest("device.device.get_status", {});
    return true;
}

void DeviceSession::dispatchTimedOut()
{
    if (!m_jobDispatchActive || m_observationOnly) return;
    recordDiagnostic("dispatch_timeout", "state_timeout", {}, -1, {{"timeout_ms", m_dispatchTimer.interval()}});
    markDispatchUnknown("state_timeout");
    emit stateChanged(); emit jobChanged();
}

bool DeviceSession::acceptMainState(const QJsonObject &params, bool position)
{
    const auto runtime = params.value("runtime_id").toString();
    const auto sequence = params.value("device_seq").toInteger(-1);
    const QJsonObject observed{{"observed_runtime_id", runtime}, {"observed_job_id", params.value("job_id")},
        {"device_seq", sequence}, {"phase", params.value("phase")}, {"homing", params.value("homing")}};
    const QString method = position ? "device.jog.position" : "device.job.state";
    if (runtime.isEmpty() || sequence < 0 || m_retiredRuntimes.contains(runtime)) {
        recordDiagnostic("state_rejected", m_retiredRuntimes.contains(runtime) ? "retired_runtime" : "invalid_authority", method, -1, observed);
        return false;
    }
    if (runtime != m_jobRuntimeId) {
        if (!m_jobRuntimeId.isEmpty()) m_retiredRuntimes.insert(m_jobRuntimeId);
        m_jobRuntimeId = runtime;
        m_jobDeviceSeq = m_positionDeviceSeq = -1;
        m_haveJobSnapshot = m_havePositionSnapshot = false;
        m_currentJobId.clear(); m_homing.clear(); m_lastJobState = {};
        if (m_jobDispatchActive && runtime != m_dispatchRuntimeId) markDispatchUnknown("runtime_changed");
        recordDiagnostic("runtime_changed");
    }
    auto &watermark = position ? m_positionDeviceSeq : m_jobDeviceSeq;
    const bool needsSnapshot = position ? !m_havePositionSnapshot : !m_haveJobSnapshot;
    // Reconnecting may return the same committed snapshot, never an older one.
    if (sequence < watermark || (sequence == watermark && !needsSnapshot)) {
        recordDiagnostic("state_rejected", "stale_sequence", method, -1, observed); return false;
    }
    watermark = sequence;
    if (position) m_havePositionSnapshot = true; else m_haveJobSnapshot = true;
    updateConnection();
    return true;
}

void DeviceSession::connectDevice()
{
    if (m_connectionState == "recovering") {
        beginRecovery();
        recordDiagnostic("snapshot_retry_requested");
        m_snapshotTimer.start();
        emit mainRequest(QStringLiteral("device.device.get_status"), {});
        return;
    }
    if (!m_configured) {
        rejectUnavailable(QStringLiteral("连接设备"));
        return;
    }
    if (m_connectionState == "connecting" || m_connectionState == "connected") return;
    m_connectionState = QStringLiteral("connecting");
    m_connectionErrorCode.clear();
    m_statusLabel = QStringLiteral("正在连接主设备");
    recordDiagnostic("connect_requested");
    emit stateChanged();
    emit connectRequested();
}

void DeviceSession::disconnectDevice()
{
    m_connectionErrorCode.clear();
    recordDiagnostic("disconnect_requested");
    if (m_worker)
        emit closeRequested();
    else transportClosed();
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
    if (m_jobDispatchActive) {
        emit operationRejected("job_dispatch_pending", QStringLiteral("原作业尚无权威终态，不能覆盖或重放"));
        return;
    }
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
    m_observationOnly = false;
    m_ownershipConflicted = false;
    m_cancelRequested = m_cancelSent = false;
    m_startSent = false; m_dispatchReason.clear();
    m_downloadReceived = m_downloadTotal = -1;
    m_jobPhase = "unknown"; m_jobProgress = -1;
    m_dispatchStage = DispatchStage::AwaitingAcceptance;
    m_dispatchRuntimeId = m_jobRuntimeId;
    m_activeJobId.clear();
    m_dispatchTimer.start();
    recordDiagnostic("dispatch_started");
    emit jobChanged();
    emit mainRequest(QStringLiteral("device.job.download"), jobRequest);
}

void DeviceSession::failDispatch(const QString &code, const QString &message)
{
    m_dispatchTimer.stop();
    m_jobDispatchActive = false;
    m_dispatchStage = DispatchStage::Failed;
    m_statusLabel = message;
    recordDiagnostic("dispatch_failed", code);
    emit stateChanged(); emit jobChanged(); emit operationRejected(code, message);
}

void DeviceSession::advanceDispatch()
{
    const auto previous = dispatchStage();
    const auto changed = qScopeGuard([this, previous] {
        if (previous == dispatchStage()) return;
        if (m_dispatchStage == DispatchStage::AwaitingLoaded || m_dispatchStage == DispatchStage::AwaitingHomed
            || m_dispatchStage == DispatchStage::AwaitingRunning || m_dispatchStage == DispatchStage::AwaitingCancelled)
            m_dispatchTimer.start();
        else m_dispatchTimer.stop();
        recordDiagnostic("dispatch_transition", {}, {}, -1, {{"previous_dispatch", previous}});
    });
    if (!m_jobDispatchActive || m_ownershipConflicted || m_activeJobId.isEmpty() || m_dispatchRuntimeId != m_jobRuntimeId) return;
    const auto phase = m_lastJobState.value("phase").toString();
    if (m_currentJobId == m_activeJobId && (phase == "finished" || phase == "failed" || phase == "cancelled")) {
        m_dispatchStage = phase == "finished" ? DispatchStage::Finished : phase == "failed" ? DispatchStage::Failed : DispatchStage::Cancelled;
        m_jobDispatchActive = false;
        return;
    }
    if (m_observationOnly) {
        if (phase == "running") m_dispatchStage = DispatchStage::Running;
        return;
    }
    if (m_connectionState != "connected") return;
    const QJsonObject guarded{{"job_id", m_activeJobId}};
    if (m_cancelRequested) {
        if (!m_cancelSent) {
            m_cancelSent = true; m_dispatchStage = DispatchStage::AwaitingCancelled;
            emit mainRequest("device.job.cancel", guarded);
        }
        return;
    }
    if (m_currentJobId != m_activeJobId) return;
    if ((m_dispatchStage == DispatchStage::AwaitingHomed || m_dispatchStage == DispatchStage::ReadyToStart
         || m_dispatchStage == DispatchStage::AwaitingStartConfirmation)
        && m_positionDeviceSeq > m_homeAfterSeq && m_homing == "failed") {
        failDispatch("job_home_failed", m_homingReason.isEmpty() ? QStringLiteral("设备权威状态报告回零失败，未启动作业")
            : QStringLiteral("设备回零失败：%1").arg(m_homingReason));
        return;
    }
    if (m_dispatchStage == DispatchStage::AwaitingDownloaded && phase == "downloaded") {
        m_dispatchStage = DispatchStage::AwaitingLoaded;
        emit mainRequest("device.job.load", guarded);
    } else if (m_dispatchStage == DispatchStage::AwaitingLoaded && phase == "loaded") {
        m_dispatchStage = DispatchStage::AwaitingHomed;
        m_homeAfterSeq = qMax(m_jobDeviceSeq, m_positionDeviceSeq);
        emit mainRequest("device.device.home", {});
    } else if (m_dispatchStage == DispatchStage::AwaitingHomed && phase == "loaded"
               && m_positionDeviceSeq > m_homeAfterSeq) {
        if (m_homing == "homed") {
            m_dispatchStage = DispatchStage::ReadyToStart;
            requestStartConfirmation();
        }
    } else if (m_dispatchStage == DispatchStage::AwaitingRunning && phase == "running") {
        m_dispatchStage = DispatchStage::Running;
    }
}

bool DeviceSession::startGuardValid() const
{
    return m_jobDispatchActive && !m_observationOnly && !m_ownershipConflicted && !m_cancelRequested
        && m_connectionState == "connected" && m_dispatchRuntimeId == m_jobRuntimeId
        && !m_activeJobId.isEmpty() && m_currentJobId == m_activeJobId
        && m_lastJobState.value("phase") == "loaded" && m_homing == "homed" && m_positionDeviceSeq > m_homeAfterSeq;
}

bool DeviceSession::requestStartConfirmation()
{
    if (m_dispatchStage != DispatchStage::ReadyToStart || !startGuardValid()) return false;
    m_dispatchStage = DispatchStage::AwaitingStartConfirmation;
    emit jobChanged(); emit startConfirmationRequested(m_activeJobId);
    return true;
}

bool DeviceSession::confirmStart(const QString &jobId)
{
    if (m_dispatchStage != DispatchStage::AwaitingStartConfirmation || jobId != m_activeJobId || !startGuardValid()) return false;
    m_dispatchStage = DispatchStage::AwaitingRunning;
    m_startSent = true;
    m_dispatchTimer.start();
    recordDiagnostic("start_confirmed");
    emit jobChanged(); emit mainRequest("device.job.start", {{"job_id", m_activeJobId}});
    return true;
}

void DeviceSession::cancelStartConfirmation()
{
    if (m_dispatchStage == DispatchStage::AwaitingStartConfirmation) {
        m_dispatchStage = DispatchStage::ReadyToStart; emit jobChanged();
    }
}

void DeviceSession::cancelJob()
{
    if (!m_jobDispatchActive || m_observationOnly || m_cancelSent) return;
    m_cancelRequested = true;
    advanceDispatch(); emit jobChanged();
}

void DeviceSession::setAdapterUnavailable(QString reason)
{
    m_connectionState = QStringLiteral("unavailable");
    m_statusLabel = std::move(reason);
    m_cameraAvailable = false;
    m_jobPhase = QStringLiteral("none");
    m_jobProgress = -1;
    m_simulated = false;
    markDispatchUnknown();
    emit stateChanged();
    emit jobChanged();
}

void DeviceSession::rejectUnavailable(const QString &operation)
{
    const auto message = QStringLiteral("%1未执行：%2").arg(operation, m_statusLabel);
    recordDiagnostic("operation_unavailable", m_connectionErrorCode.isEmpty() ? "iot_unavailable" : m_connectionErrorCode);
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
        const auto method = message.value("_request_method").toString();
        if (channel == "camera") {
            m_cameraAvailable = false;
            emit stateChanged();
        } else if (method == "device.device.get_status") {
            handleFailure("iot_snapshot_unavailable", errorMessage);
        } else if (method.isEmpty()) {
            handleFailure("iot_request_failed", errorMessage);
        } else if (m_jobDispatchActive && method == "device.job.cancel") {
            markDispatchUnknown();
            m_statusLabel = errorMessage;
            emit jobChanged(); emit stateChanged(); emit operationRejected("iot_request_failed", errorMessage);
        } else if (channel == "main" && m_jobDispatchActive && !m_observationOnly
            && (method == "device.job.download" || method == "device.job.load"
                || method == "device.device.home" || method == "device.job.start"))
            failDispatch("iot_request_failed", errorMessage);
        else {
            m_statusLabel = errorMessage;
            emit stateChanged(); emit operationRejected("iot_request_failed", errorMessage);
        }
        return;
    }
    if (type == QStringLiteral("response")) {
        const auto envelope = message.value(QStringLiteral("response")).toObject();
        if (envelope.contains("err")) {
            auto failure = message;
            failure.insert("type", "failed");
            failure.insert("reason", envelope.value("err"));
            handleMessage(channel, failure);
            return;
        }
        const auto requestMethod = message.value(QStringLiteral("_request_method")).toString();
        const auto response = envelope.value(QStringLiteral("ok")).toObject();
        if (channel == QStringLiteral("main") && m_jobDispatchActive && !m_observationOnly
            && m_dispatchStage == DispatchStage::AwaitingAcceptance
            && requestMethod == QStringLiteral("device.job.download")) {
            if (response.value(QStringLiteral("accepted")).toString()
                    != QStringLiteral("download")
                || response.value(QStringLiteral("job_id")).toString().isEmpty()) {
                failDispatch(QStringLiteral("job_download_rejected"),
                              QStringLiteral("设备未返回已受理的作业标识"));
                return;
            }
            m_activeJobId = response.value(QStringLiteral("job_id")).toString();
            m_dispatchStage = DispatchStage::AwaitingDownloaded;
            m_dispatchTimer.start();
            recordDiagnostic("download_accepted", {}, requestMethod, message.value("request_id").toInteger(-1));
            emit jobDispatchAccepted(m_activeJobId);
            const bool matches = m_currentJobId == m_activeJobId && m_jobRuntimeId == m_dispatchRuntimeId;
            advanceDispatch();
            emit jobChanged();
            if (matches) emit jobStateReceived(m_lastJobState, true);
        } else recordDiagnostic("response_not_advancing", m_observationOnly ? "observation_only" : "not_awaiting_acceptance", requestMethod);
        return;
    }
    if (type != QStringLiteral("event"))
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
        emit stateChanged();
        emit cameraStateReceived(params);
    } else if (channel == "main" && (method == QStringLiteral("device.job.state") || method == QStringLiteral("job.state"))) {
        if (!acceptMainState(params, false)) return;
        m_lastJobState = params;
        m_jobPhase = params.value(QStringLiteral("phase")).toString(QStringLiteral("unknown"));
        const auto progress = params.value(QStringLiteral("progress")).toObject();
        m_jobProgress = progress.value(QStringLiteral("mode")).toString()
                == QStringLiteral("determinate")
            ? progress.value(QStringLiteral("percent")).toInt(-1) : -1;
        m_downloadReceived = progress.value("bytes_received").toInteger(-1);
        m_downloadTotal = progress.value("bytes_total").toInteger(-1);
        if (m_downloadTotal <= 0 || m_downloadReceived < 0 || m_downloadReceived > m_downloadTotal)
            m_downloadTotal = -1;
        m_simulated = params.value(QStringLiteral("simulated")).toBool(false);
        const auto currentJobId = params.value(QStringLiteral("job_id")).toString();
        m_currentJobId = currentJobId;
        const auto isActiveJob = m_jobDispatchActive && !m_ownershipConflicted && !m_activeJobId.isEmpty()
            && currentJobId == m_activeJobId && m_dispatchRuntimeId == m_jobRuntimeId;
        if (isActiveJob && m_dispatchTimer.isActive()) m_dispatchTimer.start();
        if (m_jobDispatchActive && !m_activeJobId.isEmpty() && !isActiveJob) {
            m_ownershipConflicted = true;
            markDispatchUnknown("ownership_conflict");
        }
        // Ownership failure blocks commands, but must not hide current device telemetry.
        m_jobPhase = params.value("phase").toString("unknown");
        m_jobProgress = progress.value("mode") == "determinate" ? progress.value("percent").toInt(-1) : -1;
        recordDiagnostic("state_accepted", {}, "device.job.state", -1,
            {{"observed_job_id", currentJobId}, {"device_seq", params.value("device_seq")},
             {"phase", params.value("phase")}, {"active_dispatch", isActiveJob}, {"percent", m_jobProgress},
             {"bytes_received", m_downloadReceived}, {"bytes_total", m_downloadTotal}});
        advanceDispatch();
        emit stateChanged();
        emit jobChanged();
        emit jobStateReceived(params, isActiveJob);
        if (m_jobPhase == "finished" || m_jobPhase == "failed" || m_jobPhase == "cancelled")
            recordDiagnostic("job_terminal", m_jobPhase);
    } else if (channel == "main" && method == "device.jog.position") {
        if (!acceptMainState(params, true)) return;
        m_homing = params.value("homing").toString();
        if (m_dispatchStage == DispatchStage::AwaitingHomed && m_dispatchTimer.isActive()) m_dispatchTimer.start();
        recordDiagnostic("state_accepted", {}, "device.jog.position", -1,
            {{"device_seq", params.value("device_seq")}, {"homing", m_homing}});
        const auto reason = params.value("reason");
        m_homingReason = reason.isObject() ? reason.toObject().value("message").toString() : reason.toString();
        advanceDispatch();
        emit stateChanged(); emit jobChanged();
    }
}

void DeviceSession::handleFailure(const QString &code, const QString &message)
{
    m_snapshotTimer.stop();
    markDispatchUnknown();
    m_connectionState = QStringLiteral("error");
    if (m_connectionErrorCode.isEmpty()) {
        m_connectionErrorCode = code;
        if (code == "iot_snapshot_unavailable")
            m_statusLabel = QStringLiteral("主设备未响应：MQTT 已连接成功，请检查设备在线状态与授权");
        else if (code == "iot_connect") {
            const auto lower = message.toLower();
            const bool auth = lower.contains("notauthorized") || lower.contains("not authorized")
                || lower.contains("badusernamepassword") || lower.contains("bad user name")
                || lower.contains("rejected the receive topic subscription");
            m_connectionErrorCode = auth ? "mqtt_auth_failed" : "mqtt_connect_failed";
            m_statusLabel = auth ? QStringLiteral("MQTT 鉴权或订阅授权失败，请检查 App 身份与权限")
                                : QStringLiteral("MQTT 连接失败，请检查 broker 服务、地址和网络");
        } else if (code == "iot_library_load" || code == "iot_symbol_missing")
            m_statusLabel = QStringLiteral("IoT SDK 加载失败或版本不兼容，请检查运行库");
        else if (code == "iot_app_create")
            m_statusLabel = QStringLiteral("IoT App 创建失败，请检查启动配置格式");
        else m_statusLabel = QStringLiteral("IoT 连接失效，请检查 MQTT 与设备状态；详见诊断日志");
    }
    m_cameraAvailable = false;
    recordDiagnostic("connection_failed", m_connectionErrorCode);
    m_haveJobSnapshot = m_havePositionSnapshot = false;
    if (m_worker) emit closeRequested();
    emit stateChanged();
    emit jobChanged();
    emit operationRejected(m_connectionErrorCode, m_statusLabel);
}

} // namespace cavo::device
