#include "app/device/device_session.h"
#include <QSignalSpy>
#include <QTest>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QScopeGuard>

using cavo::device::DeviceSession;

namespace {
bool deliverEvent(DeviceSession &device, const QString &method, QJsonObject params, const QString &channel = "main")
{
    return QMetaObject::invokeMethod(&device, "handleMessage", Qt::DirectConnection,
        Q_ARG(QString, channel), Q_ARG(QJsonObject, QJsonObject({{"type", "event"}, {"method", method}, {"params", params}})));
}
bool response(DeviceSession &device, const QString &method, QJsonObject payload, bool failed = false)
{
    return QMetaObject::invokeMethod(&device, "handleMessage", Qt::DirectConnection,
        Q_ARG(QString, QString("main")), Q_ARG(QJsonObject, QJsonObject({{"type", "response"},
            {"_request_method", method}, {"response", QJsonObject{{failed ? "err" : "ok", payload}}}})));
}
bool job(DeviceSession &device, qint64 seq, const QString &phase, const QString &id = "job-1", const QString &runtime = "boot-1", int percent = -1)
{
    return deliverEvent(device, "device.job.state", {{"runtime_id", runtime}, {"device_seq", seq}, {"job_id", id},
        {"phase", phase}, {"simulated", true}, {"progress", QJsonObject{{"mode", percent < 0 ? "indeterminate" : "determinate"}, {"percent", percent}}}});
}
bool position(DeviceSession &device, qint64 seq, const QString &homing, const QString &runtime = "boot-1", const QString &reason = {})
{
    return deliverEvent(device, "device.jog.position", {{"runtime_id", runtime}, {"device_seq", seq},
        {"x", 0}, {"y", 0}, {"z", 0}, {"homing", homing}, {"reason", reason}, {"simulated", true}});
}
void ready(DeviceSession &device)
{
    QVERIFY(job(device, 1, "empty", "")); QVERIFY(position(device, 1, "unknown"));
    QCOMPARE(device.connectionState(), "connected");
}
void download(DeviceSession &device)
{
    device.startJob({{"file_url", "http://127.0.0.1/isolated-fixture.gcode"}});
    QVERIFY(response(device, "device.job.download", {{"accepted", "download"}, {"job_id", "job-1"}}));
    QVERIFY(job(device, 2, "downloaded"));
}
void home(DeviceSession &device)
{
    download(device); QVERIFY(job(device, 3, "loaded"));
    QCOMPARE(device.dispatchStage(), "awaiting_homed");
}
}

class DeviceDispatchTests : public QObject {
    Q_OBJECT
    QTemporaryDir m_logs;
private slots:
    void initTestCase()
    {
        qunsetenv("CAVO_IOT_APP_CONFIG");
        qputenv("CAVO_IOT_LOG_PATH", m_logs.filePath("iot.jsonl").toUtf8());
    }
    void missingAndMalformedConfigurationAreExplicit()
    {
        DeviceSession missing;
        QCOMPARE(missing.connectionErrorCode(), "iot_unconfigured");
        QVERIFY(missing.statusLabel().contains("run-device-demo.sh"));
        QSignalSpy requests(&missing, &DeviceSession::connectRequested);
        missing.connectDevice(); QCOMPARE(requests.size(), 0);
        const auto reset = qScopeGuard([] {
            qunsetenv("CAVO_IOT_APP_CONFIG"); qunsetenv("CAVO_IOT_APP_LIBRARY"); qunsetenv("CAVO_IOT_MAIN_TARGET");
        });
        qputenv("CAVO_IOT_APP_LIBRARY", QCoreApplication::applicationFilePath().toUtf8());
        qputenv("CAVO_IOT_MAIN_TARGET", R"({"role":"device","id":"not-logged-target"})");
        qputenv("CAVO_IOT_APP_CONFIG", "invalid-secret-config-marker");
        DeviceSession invalid;
        QCOMPARE(invalid.connectionErrorCode(), "iot_config_invalid"); QVERIFY(!invalid.configured());
        QFile log(invalid.diagnosticLogPath()); QVERIFY(log.open(QIODevice::ReadOnly));
        const auto bytes = log.readAll();
        QVERIFY(!bytes.contains("invalid-secret-config-marker")); QVERIFY(!bytes.contains("not-logged-target"));
        QVERIFY(bytes.contains("app_config_present"));
    }
    void deviceSelectionCannotDiscardAnObservedOrOwnedJob()
    {
        DeviceSession device;
        ready(device);
        QVERIFY(job(device, 2, "running"));
        QVERIFY(device.switchingBlocked());
        const QJsonObject config{{"app_id", "isolated-app"}, {"broker", QJsonObject{{"host", "127.0.0.1"}, {"port", 1}}}};
        QSignalSpy requests(&device, &DeviceSession::mainRequest);
        QVERIFY(!device.configureAccount(config, "other-device"));
        QVERIFY(!device.clearConfiguration());
        QVERIFY(QMetaObject::invokeMethod(&device, "transportClosed", Qt::DirectConnection));
        QVERIFY(device.switchingBlocked());
        QVERIFY(!device.configureAccount(config, "other-device"));
        QVERIFY(job(device, 3, "finished")); QVERIFY(position(device, 3, "homed"));
        QVERIFY(!device.switchingBlocked());
        QVERIFY(job(device, 4, "unknown")); QVERIFY(device.switchingBlocked());
        QVERIFY(job(device, 5, "empty", "")); QVERIFY(!device.switchingBlocked());
        QCOMPARE(requests.size(), 0);
        QVERIFY(device.clearConfiguration());
        QVERIFY(device.deviceId().isEmpty());
        QVERIFY(!device.configured());
    }
    void connectionFailureSurvivesCloseWithoutSecretDiagnostics()
    {
        DeviceSession device; ready(device);
        QSignalSpy errors(&device, &DeviceSession::operationRejected);
        QVERIFY(QMetaObject::invokeMethod(&device, "handleFailure", Qt::DirectConnection,
            Q_ARG(QString, QString("iot_connect")),
            Q_ARG(QString, QString("MQTT NotAuthorized secret-error-marker https://example.invalid/?signature=private"))));
        QCOMPARE(device.connectionErrorCode(), "mqtt_auth_failed");
        const auto label = device.statusLabel(); QVERIFY(label.contains("鉴权"));
        QVERIFY(QMetaObject::invokeMethod(&device, "handleMessage", Qt::DirectConnection,
            Q_ARG(QString, QString("main")), Q_ARG(QJsonObject, QJsonObject({{"type", "failed"}, {"reason", "secondary error"}}))));
        QCOMPARE(device.statusLabel(), label);
        device.disconnectDevice(); // Explicit disconnect clears the error; native cleanup must not.
        QVERIFY(QMetaObject::invokeMethod(&device, "handleFailure", Qt::DirectConnection,
            Q_ARG(QString, QString("iot_connect")), Q_ARG(QString, QString("connection refused"))));
        QCOMPARE(device.connectionErrorCode(), "mqtt_connect_failed");
        const auto networkLabel = device.statusLabel();
        QVERIFY(QMetaObject::invokeMethod(&device, "transportClosed", Qt::DirectConnection));
        QCOMPARE(device.connectionState(), "error"); QCOMPARE(device.statusLabel(), networkLabel);
        QFile log(device.diagnosticLogPath()); QVERIFY(log.open(QIODevice::ReadOnly));
        const auto bytes = log.readAll();
        QVERIFY(!bytes.contains("secret-error-marker")); QVERIFY(!bytes.contains("signature"));
        QVERIFY(bytes.contains("mqtt_auth_failed")); QVERIFY(bytes.contains("mqtt_connect_failed"));
        QVERIFY(!errors[0][1].toString().contains("secret-error-marker"));
    }
    void snapshotTimeoutAndRecoveryDoNotReplayJob()
    {
        DeviceSession device; ready(device); home(device);
        QSignalSpy outgoing(&device, &DeviceSession::mainRequest);
        QVERIFY(QMetaObject::invokeMethod(&device, "handleConnected", Qt::DirectConnection));
        QCOMPARE(device.connectionState(), "recovering");
        device.connectDevice(); // The same button must retry snapshots while recovering.
        QCOMPARE(outgoing.size(), 2);
        QVERIFY(QMetaObject::invokeMethod(&device, "snapshotTimedOut", Qt::DirectConnection));
        QCOMPARE(device.connectionErrorCode(), "iot_snapshot_unavailable");
        QCOMPARE(device.connectionState(), "error"); QVERIFY(device.statusLabel().contains("MQTT"));
        QVERIFY(device.jobDispatchPending()); QVERIFY(!device.confirmStart("job-1"));
        QVERIFY(QMetaObject::invokeMethod(&device, "handleConnected", Qt::DirectConnection));
        QVERIFY(job(device, 3, "loaded")); QVERIFY(position(device, 5, "homed"));
        QCOMPARE(device.connectionState(), "connected"); QVERIFY(device.connectionErrorCode().isEmpty());
        QCOMPARE(outgoing.size(), 3);
        for (const auto &args : outgoing) QCOMPARE(args[0].toString(), "device.device.get_status");
        QVERIFY(!device.confirmStart("job-1"));
    }
    void diagnosticsRotateWithinPrivateBound()
    {
        const auto path = m_logs.filePath("rotation.jsonl");
        qputenv("CAVO_IOT_LOG_PATH", path.toUtf8());
        const auto reset = qScopeGuard([this] { qputenv("CAVO_IOT_LOG_PATH", m_logs.filePath("iot.jsonl").toUtf8()); });
        QFile old(path); QVERIFY(old.open(QIODevice::WriteOnly)); old.write(QByteArray(256 * 1024, 'x')); old.close();
        DeviceSession device;
        QVERIFY(QFileInfo(path + ".1").exists()); QVERIFY(QFileInfo(path).size() < 2048);
        QFile log(path); QVERIFY(log.open(QIODevice::ReadOnly));
        QVERIFY(QJsonDocument::fromJson(log.readAll().trimmed()).isObject());
        QVERIFY(!(log.permissions() & (QFileDevice::ReadOther | QFileDevice::WriteOther)));
    }
    void runtimeChangeRequiresExplicitNewAttempt_data()
    {
        QTest::addColumn<bool>("ackFirst");
        QTest::newRow("ack-before-new-runtime") << true;
        QTest::newRow("new-runtime-before-late-ack") << false;
    }
    void runtimeChangeRequiresExplicitNewAttempt()
    {
        QFETCH(bool, ackFirst); DeviceSession device; ready(device);
        QSignalSpy requests(&device, &DeviceSession::mainRequest);
        device.startJob({{"file_url", "http://127.0.0.1/fixture"}});
        if (ackFirst) QVERIFY(response(device, "device.job.download", {{"accepted", "download"}, {"job_id", "old-job"}}));
        QVERIFY(job(device, 1, "downloaded", "new-job", "boot-2"));
        QVERIFY(!device.canAbandonPreparation());
        QVERIFY(position(device, 1, "unknown", "boot-2"));
        if (!ackFirst) QVERIFY(response(device, "device.job.download", {{"accepted", "download"}, {"job_id", "old-job"}}));
        QCOMPARE(device.dispatchStage(), "terminal_unknown");
        QVERIFY(device.dispatchStatusLabel().contains("运行实例"));
        QCOMPARE(device.jobPhase(), "downloaded"); QCOMPARE(requests.size(), 1);
        QVERIFY(device.canAbandonPreparation()); QVERIFY(!device.confirmStart("new-job"));
        QVERIFY(device.abandonPreparation()); QVERIFY(!device.abandonPreparation());
        QCOMPARE(device.jobPhase(), "downloaded"); QCOMPARE(requests.size(), 1);
        device.startJob({{"file_url", "http://127.0.0.1/new-attempt"}});
        QCOMPARE(device.jobPhase(), "unknown"); QCOMPARE(device.jobProgress(), -1);
        QCOMPARE(requests.size(), 2); QCOMPARE(requests.last()[0].toString(), "device.job.download");
        QVERIFY(response(device, "device.job.download", {{"accepted", "download"}, {"job_id", "fresh-job"}}));
        QVERIFY(job(device, 2, "downloaded", "fresh-job", "boot-2"));
        QVERIFY(job(device, 3, "loaded", "fresh-job", "boot-2"));
        QVERIFY(position(device, 4, "homed", "boot-2"));
        QCOMPARE(requests.size(), 4); QCOMPARE(device.dispatchStage(), "awaiting_start_confirmation");
        QVERIFY(device.confirmStart("fresh-job")); QCOMPARE(requests.size(), 5);
    }
    void abandonRejectsUnsafeDeviceState_data()
    {
        QTest::addColumn<QString>("change");
        for (const auto *change : {"physical", "started", "same-runtime", "downloading", "loading", "running", "unknown", "homing", "disconnected"})
            QTest::newRow(change) << QString(change);
    }
    void abandonRejectsUnsafeDeviceState()
    {
        QFETCH(QString, change); DeviceSession device; ready(device); home(device);
        if (change == "started") { QVERIFY(position(device, 4, "homed")); QVERIFY(device.confirmStart("job-1")); }
        const auto runtime = change == "same-runtime" ? "boot-1" : "boot-2";
        const auto phase = QStringList{"downloading", "loading", "running", "unknown"}.contains(change) ? change : "downloaded";
        QVERIFY(deliverEvent(device, "device.job.state", {{"runtime_id", runtime}, {"device_seq", 10},
            {"job_id", "other-job"}, {"phase", phase}, {"simulated", change != "physical"}}));
        QVERIFY(position(device, 10, change == "homing" ? "homing" : "unknown", runtime));
        if (change == "disconnected") device.disconnectDevice();
        QSignalSpy requests(&device, &DeviceSession::mainRequest);
        QVERIFY(!device.canAbandonPreparation()); QVERIFY(!device.abandonPreparation());
        QVERIFY(device.jobDispatchPending()); QVERIFY(requests.isEmpty());
        if (change == "running") { QCOMPARE(device.jobPhase(), "running"); }
    }
    void missingStateTimesOutWithoutReplay()
    {
        DeviceSession device; ready(device); QSignalSpy requests(&device, &DeviceSession::mainRequest);
        device.startJob({{"file_url", "http://127.0.0.1/fixture"}});
        QVERIFY(response(device, "device.job.download", {{"accepted", "download"}, {"job_id", "job-1"}}));
        QVERIFY(QMetaObject::invokeMethod(&device, "dispatchTimedOut", Qt::DirectConnection));
        QCOMPARE(device.dispatchStage(), "terminal_unknown"); QVERIFY(device.dispatchStatusLabel().contains("15 秒"));
        QVERIFY(device.jobDispatchPending()); QVERIFY(!device.canAbandonPreparation()); QCOMPARE(requests.size(), 1);
        QVERIFY(device.synchronizeState()); QCOMPARE(requests.size(), 2);
        QCOMPARE(requests.last()[0].toString(), "device.device.get_status");
        QVERIFY(job(device, 2, "loaded")); QVERIFY(position(device, 3, "homed"));
        QCOMPARE(requests.size(), 2); QVERIFY(!device.confirmStart("job-1"));
    }
    void byteProgressAndDiagnosticsKeepOnlyAllowedMetadata()
    {
        const auto path = m_logs.filePath("progress.jsonl"); qputenv("CAVO_IOT_LOG_PATH", path.toUtf8());
        const auto reset = qScopeGuard([this] { qputenv("CAVO_IOT_LOG_PATH", m_logs.filePath("iot.jsonl").toUtf8()); });
        DeviceSession device; ready(device);
        const auto progress = [&](int seq, const QJsonObject &value) {
            return deliverEvent(device, "device.job.state", {{"runtime_id", "boot-1"}, {"device_seq", seq},
                {"job_id", "observed"}, {"phase", "downloading"}, {"simulated", true}, {"progress", value}});
        };
        QVERIFY(progress(2, {{"mode", "indeterminate"}, {"bytes_received", 50}}));
        QCOMPARE(device.downloadReceived(), 50); QCOMPARE(device.downloadTotal(), -1);
        QVERIFY(progress(3, {{"mode", "determinate"}, {"bytes_received", 50}, {"bytes_total", 100}, {"percent", 50}}));
        QCOMPARE(device.downloadTotal(), 100);
        QVERIFY(progress(2, {{"mode", "determinate"}, {"bytes_received", 10}, {"bytes_total", 100}}));
        QCOMPARE(device.downloadReceived(), 50);
        device.logJobDiagnostic("host_fixture", {{"artifact_sha256", QString(64, 'a')}, {"artifact_bytes", 100},
            {"url", "https://secret.invalid/?signature=private"}, {"params", QJsonObject{{"secret", "private"}}},
            {"plan_id", "https://secret.invalid/"}, {"failure_code", "asset_upload_failed"},
            {"correlation_id", "qa-request-1"}, {"elapsed_ms", 42}, {"timeout_ms", 15000},
            {"token", "private-jwt"}, {"pin", "01234567"}});
        device.logJobDiagnostic("rejected_failure_code", {{"failure_code", "secret-raw-error-marker"}});
        QFile file(path); QVERIFY(file.open(QIODevice::ReadOnly)); const auto log = file.readAll();
        QVERIFY(log.contains("stale_sequence")); QVERIFY(log.contains("bytes_total")); QVERIFY(log.contains("artifact_sha256"));
        QVERIFY(log.contains("asset_upload_failed")); QVERIFY(!log.contains("secret.invalid")); QVERIFY(!log.contains("private"));
        QVERIFY(!log.contains("secret-raw-error-marker"));
        QVERIFY(log.contains("qa-request-1")); QVERIFY(log.contains("elapsed_ms"));
        QVERIFY(!log.contains("private-jwt")); QVERIFY(!log.contains("01234567"));
    }
    void recoveryRequiresBothIndependentProjections()
    {
        DeviceSession device;
        QVERIFY(deliverEvent(device, "device.camera.state", {{"available", true}}, "camera"));
        QVERIFY(device.connectionState() != "connected");
        QVERIFY(job(device, 10, "empty", "")); QCOMPARE(device.connectionState(), "recovering");
        QVERIFY(position(device, 10, "unknown")); QCOMPARE(device.connectionState(), "connected");
        QVERIFY(position(device, 20, "homed"));
        QVERIFY(job(device, 11, "downloaded", "foreign")); QCOMPARE(device.jobPhase(), "downloaded");
        QVERIFY(job(device, 11, "finished", "foreign")); QCOMPARE(device.jobPhase(), "downloaded");
        QVERIFY(job(device, 1, "empty", "", "boot-2")); QCOMPARE(device.connectionState(), "recovering");
        QVERIFY(position(device, 100, "homed", "boot-1")); QCOMPARE(device.connectionState(), "recovering");
        QVERIFY(position(device, 1, "unknown", "boot-2")); QCOMPARE(device.connectionState(), "connected");
    }
    void completedByteProgressAdvancesOnlyWithDownloadedState()
    {
        DeviceSession device; ready(device);
        QSignalSpy outgoing(&device, &DeviceSession::mainRequest);
        QSignalSpy confirmations(&device, &DeviceSession::startConfirmationRequested);
        device.startJob({{"file_url", "http://127.0.0.1/isolated-fixture.gcode"}});
        QVERIFY(response(device, "device.job.download", {{"accepted", "download"}, {"job_id", "job-1"}}));
        QVERIFY(deliverEvent(device, "device.job.state", {{"runtime_id", "boot-1"}, {"device_seq", 20},
            {"job_id", "job-1"}, {"phase", "downloading"}, {"simulated", true},
            {"progress", QJsonObject{{"mode", "determinate"}, {"percent", 100},
                                    {"bytes_received", 33762}, {"bytes_total", 33762}}}}));
        QCOMPARE(device.downloadReceived(), 33762); QCOMPARE(device.downloadTotal(), 33762);
        QCOMPARE(device.jobPhase(), "downloading"); QCOMPARE(device.dispatchStage(), "awaiting_downloaded");
        QCOMPARE(outgoing.size(), 1); QCOMPARE(confirmations.size(), 0);

        QVERIFY(job(device, 23, "downloaded"));
        QCOMPARE(outgoing.size(), 2); QCOMPARE(outgoing.last()[0].toString(), "device.job.load");
        QCOMPARE(outgoing.last()[1].toJsonObject().value("job_id").toString(), "job-1");
        QVERIFY(job(device, 24, "loaded"));
        QCOMPARE(outgoing.size(), 3); QCOMPARE(outgoing.last()[0].toString(), "device.device.home");
        QVERIFY(position(device, 25, "homed"));
        QCOMPARE(device.dispatchStage(), "awaiting_start_confirmation");
        QCOMPARE(confirmations.size(), 1); QCOMPARE(outgoing.size(), 3);
    }
    void guardedCommandsAreOneShotAndHomeIsAuthoritative()
    {
        DeviceSession device; ready(device);
        QSignalSpy outgoing(&device, &DeviceSession::mainRequest), accepted(&device, &DeviceSession::jobDispatchAccepted), confirmations(&device, &DeviceSession::startConfirmationRequested);
        device.startJob({{"file_url", "http://127.0.0.1/isolated-fixture.gcode"}});
        QCOMPARE(outgoing.size(), 1); QCOMPARE(device.dispatchStage(), "awaiting_download_acceptance");
        QVERIFY(job(device, 2, "downloaded")); QCOMPARE(outgoing.size(), 1);
        QVERIFY(response(device, "device.job.download", {{"accepted", "download"}, {"job_id", "job-1"}}));
        QCOMPARE(outgoing.size(), 2); QCOMPARE(outgoing[1][0].toString(), "device.job.load");
        QCOMPARE(outgoing[1][1].toJsonObject(), QJsonObject({{"job_id", "job-1"}}));
        QVERIFY(response(device, "device.job.download", {{"accepted", "download"}, {"job_id", "stale-id"}}));
        QCOMPARE(accepted.size(), 1);
        QVERIFY(job(device, 2, "downloaded")); QVERIFY(job(device, 3, "downloaded")); QCOMPARE(outgoing.size(), 2);
        QVERIFY(response(device, "device.job.load", {{"accepted", "load"}})); QCOMPARE(outgoing.size(), 2);
        QVERIFY(job(device, 4, "loaded")); QCOMPARE(outgoing.size(), 3);
        QCOMPARE(outgoing[2][0].toString(), "device.device.home"); QVERIFY(outgoing[2][1].toJsonObject().isEmpty());
        QVERIFY(response(device, "device.device.home", {{"accepted", "home"}})); QCOMPARE(outgoing.size(), 3);
        QVERIFY(position(device, 4, "homed")); QCOMPARE(outgoing.size(), 3);
        QVERIFY(position(device, 5, "unknown")); QCOMPARE(outgoing.size(), 3);
        QVERIFY(job(device, 5, "loaded")); QCOMPARE(outgoing.size(), 3);
        QVERIFY(position(device, 6, "homed")); QCOMPARE(outgoing.size(), 3);
        QCOMPARE(device.dispatchStage(), "awaiting_start_confirmation"); QCOMPARE(confirmations.size(), 1);
        QVERIFY(!device.confirmStart("wrong-job")); QCOMPARE(outgoing.size(), 3);
        QVERIFY(device.confirmStart("job-1")); QCOMPARE(outgoing.size(), 4);
        QVERIFY(!device.confirmStart("job-1"));
        QCOMPARE(outgoing[3][0].toString(), "device.job.start");
        QCOMPARE(outgoing[3][1].toJsonObject(), QJsonObject({{"job_id", "job-1"}}));
        QVERIFY(position(device, 6, "homed")); QVERIFY(position(device, 7, "homed"));
        QVERIFY(job(device, 6, "loaded")); QCOMPARE(outgoing.size(), 4);
        QVERIFY(response(device, "device.job.start", {{"accepted", "start"}}));
        QCOMPARE(device.dispatchStage(), "awaiting_running");
        QVERIFY(job(device, 7, "running", "job-1", "boot-1", 100));
        QVERIFY(device.jobDispatchPending()); QCOMPARE(device.dispatchStage(), "running");
        QVERIFY(job(device, 8, "finished", "job-1", "boot-1", 100));
        QVERIFY(!device.jobDispatchPending()); QCOMPARE(device.dispatchStage(), "finished"); QCOMPARE(outgoing.size(), 4);
    }
    void homingFailureEndsAttemptWithoutStart()
    {
        DeviceSession device; ready(device); QSignalSpy outgoing(&device, &DeviceSession::mainRequest), errors(&device, &DeviceSession::operationRejected);
        home(device); QVERIFY(position(device, 4, "failed", "boot-1", "fixture limit failure"));
        QCOMPARE(outgoing.size(), 3); QCOMPARE(device.dispatchStage(), "failed"); QVERIFY(!device.jobDispatchPending());
        QCOMPARE(errors.size(), 1); QCOMPARE(errors[0][0].toString(), "job_home_failed");
        QVERIFY(device.statusLabel().contains("fixture limit failure"));
        QVERIFY(position(device, 5, "homed")); QCOMPARE(outgoing.size(), 3);
    }
    void cameraFailureDoesNotInvalidateMainOrConfirmation()
    {
        DeviceSession device; ready(device); home(device);
        QVERIFY(position(device, 4, "homed"));
        QVERIFY(QMetaObject::invokeMethod(&device, "handleMessage", Qt::DirectConnection,
            Q_ARG(QString, QString("camera")), Q_ARG(QJsonObject, QJsonObject({{"type", "failed"}, {"reason", "camera unavailable"}}))));
        QCOMPARE(device.connectionState(), "connected"); QVERIFY(!device.cameraAvailable());
        QVERIFY(device.confirmStart("job-1"));
    }
    void rejectedCancelKeepsOwnershipUntilTerminal()
    {
        DeviceSession device; ready(device); home(device);
        device.cancelJob();
        QVERIFY(response(device, "device.job.cancel", {{"message", "cancel rejected"}}, true));
        QVERIFY(device.jobDispatchPending()); QCOMPARE(device.dispatchStage(), "terminal_unknown");
        QVERIFY(job(device, 5, "cancelled")); QVERIFY(!device.jobDispatchPending());
        QCOMPARE(device.dispatchStage(), "cancelled");
    }
    void failedCommandDoesNotRetry_data()
    {
        QTest::addColumn<QString>("method");
        QTest::newRow("download") << QString("device.job.download");
        QTest::newRow("load") << QString("device.job.load");
        QTest::newRow("home") << QString("device.device.home");
        QTest::newRow("start") << QString("device.job.start");
    }
    void failedCommandDoesNotRetry()
    {
        QFETCH(QString, method); DeviceSession device; ready(device); QSignalSpy outgoing(&device, &DeviceSession::mainRequest);
        if (method == "device.job.download") device.startJob({{"file_url", "http://127.0.0.1/fixture"}});
        else if (method == "device.job.load") download(device);
        else { home(device); if (method == "device.job.start") { QVERIFY(position(device, 4, "homed")); QVERIFY(device.confirmStart("job-1")); } }
        const auto count = outgoing.size();
        QVERIFY(response(device, method, {{"message", "fixture command rejected"}}, true));
        QCOMPARE(device.dispatchStage(), "failed"); QVERIFY(!device.jobDispatchPending());
        QVERIFY(job(device, 10, "loaded")); QVERIFY(position(device, 11, "homed")); QCOMPARE(outgoing.size(), count);
    }
    void disconnectPreservesOwnershipWithoutReplay_data()
    {
        QTest::addColumn<QString>("phase");
        for (const auto *phase : {"download", "home", "start", "running"}) QTest::newRow(phase) << QString(phase);
    }
    void disconnectPreservesOwnershipWithoutReplay()
    {
        QFETCH(QString, phase); DeviceSession device; ready(device); QSignalSpy outgoing(&device, &DeviceSession::mainRequest);
        if (phase == "download") download(device);
        else { home(device); if (phase != "home") { QVERIFY(position(device, 4, "homed")); QVERIFY(device.confirmStart("job-1")); }
            if (phase == "running") QVERIFY(job(device, 5, "running")); }
        const auto count = outgoing.size(); device.disconnectDevice();
        QCOMPARE(device.jobPhase(), "terminal_unknown"); QCOMPARE(device.dispatchStage(), "terminal_unknown");
        QVERIFY(device.jobDispatchPending()); QCOMPARE(outgoing.size(), count);
        device.startJob({{"file_url", "http://127.0.0.1/other"}}); QCOMPARE(outgoing.size(), count);
        QVERIFY(QMetaObject::invokeMethod(&device, "handleConnected", Qt::DirectConnection));
        QCOMPARE(outgoing.size(), count + 1); QCOMPARE(outgoing.last()[0].toString(), "device.device.get_status");
        QVERIFY(job(device, 6, phase == "running" ? "running" : "loaded"));
        QCOMPARE(device.connectionState(), "recovering");
        QVERIFY(position(device, 6, "homed")); QCOMPARE(device.connectionState(), "connected");
        QCOMPARE(outgoing.size(), count + 1); QVERIFY(device.jobDispatchPending());
        QVERIFY(job(device, 7, "running")); QCOMPARE(outgoing.size(), count + 1);
        QVERIFY(job(device, 8, "finished")); QVERIFY(!device.jobDispatchPending()); QCOMPARE(device.dispatchStage(), "finished");
    }
    void conflictingRecoveryStaysUnknown_data()
    {
        QTest::addColumn<QString>("runtime"); QTest::addColumn<QString>("id");
        QTest::newRow("reboot") << QString("boot-2") << QString("job-1");
        QTest::newRow("missing-job") << QString("boot-1") << QString{};
        QTest::newRow("different-job") << QString("boot-1") << QString("other-job");
    }
    void conflictingRecoveryStaysUnknown()
    {
        QFETCH(QString, runtime); QFETCH(QString, id); DeviceSession device; ready(device); home(device);
        QSignalSpy outgoing(&device, &DeviceSession::mainRequest); device.disconnectDevice();
        QVERIFY(QMetaObject::invokeMethod(&device, "handleConnected", Qt::DirectConnection));
        QVERIFY(job(device, 10, "loaded", id, runtime)); QVERIFY(position(device, 10, "homed", runtime));
        QCOMPARE(device.dispatchStage(), "terminal_unknown"); QVERIFY(device.jobDispatchPending()); QCOMPARE(outgoing.size(), 1);
        QVERIFY(job(device, 11, "finished")); QVERIFY(device.jobDispatchPending()); QCOMPARE(device.dispatchStage(), "terminal_unknown");
    }
    void reconnectAcceptsEqualSnapshotButRejectsOlderState()
    {
        DeviceSession device; ready(device); home(device); QVERIFY(position(device, 4, "homing"));
        device.disconnectDevice(); QVERIFY(QMetaObject::invokeMethod(&device, "handleConnected", Qt::DirectConnection));
        QVERIFY(job(device, 2, "finished")); QVERIFY(position(device, 3, "homed"));
        QCOMPARE(device.connectionState(), "recovering"); QVERIFY(device.jobDispatchPending());
        QVERIFY(job(device, 3, "loaded")); QCOMPARE(device.connectionState(), "recovering");
        QVERIFY(position(device, 4, "homing")); QCOMPARE(device.connectionState(), "connected");
        QVERIFY(device.jobDispatchPending());
    }
    void lostDownloadAcceptanceCannotAdoptSnapshotJob()
    {
        DeviceSession device; ready(device);
        device.startJob({{"file_url", "http://127.0.0.1/fixture"}}); device.disconnectDevice();
        QSignalSpy outgoing(&device, &DeviceSession::mainRequest);
        QVERIFY(QMetaObject::invokeMethod(&device, "handleConnected", Qt::DirectConnection));
        QVERIFY(job(device, 3, "finished")); QVERIFY(position(device, 3, "homed"));
        QVERIFY(response(device, "device.job.download", {{"accepted", "download"}, {"job_id", "job-1"}}));
        QVERIFY(device.jobDispatchPending()); QCOMPARE(device.dispatchStage(), "terminal_unknown"); QCOMPARE(outgoing.size(), 1);
    }
    void cancelledConfirmationDoesNotRepromptOrStart()
    {
        DeviceSession device; ready(device); QSignalSpy outgoing(&device, &DeviceSession::mainRequest), prompts(&device, &DeviceSession::startConfirmationRequested);
        home(device); QVERIFY(position(device, 4, "homed")); QCOMPARE(prompts.size(), 1);
        device.cancelStartConfirmation(); QCOMPARE(device.dispatchStage(), "ready_to_start");
        QVERIFY(position(device, 5, "homed")); QVERIFY(job(device, 5, "loaded"));
        QCOMPARE(prompts.size(), 1); QCOMPARE(outgoing.size(), 3); QVERIFY(!device.confirmStart("job-1"));
        QVERIFY(device.requestStartConfirmation()); QCOMPARE(prompts.size(), 2);
        QVERIFY(device.confirmStart("job-1")); QCOMPARE(outgoing.size(), 4);
    }
    void confirmationRechecksAuthority_data()
    {
        QTest::addColumn<QString>("change");
        for (const auto *change : {"disconnect", "runtime", "job", "not-homed", "not-loaded"}) QTest::newRow(change) << QString(change);
    }
    void confirmationRechecksAuthority()
    {
        QFETCH(QString, change); DeviceSession device; ready(device); home(device); QVERIFY(position(device, 4, "homed"));
        QSignalSpy outgoing(&device, &DeviceSession::mainRequest);
        if (change == "disconnect") device.disconnectDevice();
        else if (change == "runtime") QVERIFY(position(device, 1, "homed", "boot-2"));
        else if (change == "job") QVERIFY(job(device, 5, "loaded", "other"));
        else if (change == "not-homed") QVERIFY(position(device, 5, "homing"));
        else QVERIFY(job(device, 5, "downloading"));
        QVERIFY(!device.confirmStart("job-1")); QVERIFY(outgoing.isEmpty());
    }
    void cancellationIsGuardedAndAwaitsDeviceTerminal()
    {
        DeviceSession device; ready(device); home(device); QSignalSpy outgoing(&device, &DeviceSession::mainRequest);
        device.cancelJob(); device.cancelJob(); QCOMPARE(outgoing.size(), 1);
        QCOMPARE(outgoing[0][0].toString(), "device.job.cancel"); QCOMPARE(outgoing[0][1].toJsonObject(), QJsonObject({{"job_id", "job-1"}}));
        QVERIFY(response(device, "device.job.cancel", {{"accepted", "cancel"}})); QVERIFY(device.jobDispatchPending());
        QVERIFY(position(device, 4, "homed")); QCOMPARE(outgoing.size(), 1);
        QVERIFY(job(device, 5, "cancelled")); QVERIFY(!device.jobDispatchPending()); QCOMPARE(device.dispatchStage(), "cancelled");
    }
};
QTEST_GUILESS_MAIN(DeviceDispatchTests)
#include "device_dispatch_tests.moc"
