#include "app/account/device_access.h"
#include "app/community/asset_service.h"
#include "app/device/device_session.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>
#include <QFile>
#include <QScopeGuard>

using namespace cavo::account;

class MemoryStore final : public CredentialStore {
public:
    QHash<QString, QByteArray> entries;
    bool writable = true;
    QString deniedKind;
    int consentReads = 0, consentStatus = 0, writes = 0, reads = 0, removes = 0;
    std::function<void()> onConsentRead;
    QJsonObject lastDiagnostic;
    QJsonObject diagnostic() const override { return lastDiagnostic; }
    Result read(const QString &key, QByteArray &value) override {
        ++reads;
        const auto kind = key.startsWith("login-v1-") ? "login" : "device_identity";
        if (deniedKind == kind) {
            lastDiagnostic = {{"credential_kind", kind}, {"store_operation", "read"}, {"os_status", -25293}};
            return Result::Error;
        }
        lastDiagnostic = {};
        if (!entries.contains(key)) return Result::Missing;
        value = entries.value(key); return Result::Ready;
    }
    Result readWithUserConsent(const QString &key, QByteArray &value) override {
        ++consentReads;
        value.clear();
        lastDiagnostic = {{"credential_kind", key.startsWith("login-v1-") ? "login" : "device_identity"},
            {"store_operation", "read"}, {"os_status", consentStatus}};
        if (onConsentRead) onConsentRead();
        if (consentStatus == -25300 || !entries.contains(key)) return Result::Missing;
        if (consentStatus != 0) return Result::Error;
        value = entries.value(key); return Result::Ready;
    }
    bool write(const QString &key, const QByteArray &value) override {
        ++writes;
        if (!writable) return false;
        entries.insert(key, value); return true;
    }
    bool remove(const QString &key) override {
        ++removes;
        if (!writable) return false;
        entries.remove(key); return true;
    }
};

class FixtureServer final : public QTcpServer {
public:
    struct Request { QString path; QJsonObject body; QByteArray headers; };
    QList<Request> requests;
    QList<QTcpSocket *> delayed;
    QJsonArray devices;
    QString appId, secret;
    QString registrationError, loginError;
    QString profileError;
    int profileStatus = 200;
    bool holdProfile = false;
    int claimStatus = 200;
    bool holdList = false, malformedBroker = false, sse = false;
    qint64 expiry = QDateTime::currentSecsSinceEpoch() + 3600;
    explicit FixtureServer(QObject *parent = nullptr) : QTcpServer(parent) {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (auto *socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    auto bytes = socket->property("requestBytes").toByteArray() + socket->readAll();
                    socket->setProperty("requestBytes", bytes);
                    const auto end = bytes.indexOf("\r\n\r\n");
                    if (end < 0 || socket->property("handled").toBool()) return;
                    const auto headers = bytes.left(end);
                    int length = 0;
                    for (auto line : headers.split('\n')) if (line.trimmed().toLower().startsWith("content-length:")) length = line.mid(line.indexOf(':') + 1).trimmed().toInt();
                    if (bytes.size() < end + 4 + length) return;
                    socket->setProperty("handled", true);
                    const auto path = QString::fromLatin1(headers.split(' ').value(1));
                    const auto body = QJsonDocument::fromJson(bytes.mid(end + 4, length)).object();
                    requests.append({path, body, headers});
                    if (body.value("method") == "initialize") {
                        send(socket, {{"jsonrpc", "2.0"}, {"id", 1}, {"result", QJsonObject{{"protocolVersion", "2025-11-25"}, {"capabilities", QJsonObject{}}, {"serverInfo", QJsonObject{{"name", "fixture"}, {"version", "1"}}}}}});
                    } else if (body.value("method") == "notifications/initialized") {
                        socket->write("HTTP/1.1 202 Accepted\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"); socket->disconnectFromHost();
                    } else if (body.value("method") == "tools/call") {
                        if (body.value("params").toObject().value("name") == "account.get_profile") {
                            if (holdProfile) { delayed.append(socket); return; }
                            if (profileStatus != 200) { send(socket, {{"code", "unavailable"}}, profileStatus); return; }
                            QJsonObject result = profileError.isEmpty()
                                ? QJsonObject{{"structuredContent", QJsonObject{{"user_id", "fixture-user"}, {"name", "fixture"}, {"display_name", "Fixture"}}}}
                                : QJsonObject{{"isError", true}, {"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", profileError}}}}};
                            send(socket, {{"jsonrpc", "2.0"}, {"id", body.value("id")}, {"result", result}}); return;
                        }
                        if (body.value("params").toObject().value("name") == "account.register") {
                            QJsonObject result;
                            if (registrationError.isEmpty()) result = {{"structuredContent", QJsonObject{{"user_id", "fixture-user"}}}};
                            else result = {{"isError", true}, {"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", registrationError}}}}};
                            send(socket, {{"jsonrpc", "2.0"}, {"id", body.value("id")}, {"result", result}});
                            return;
                        }
                        if (!loginError.isEmpty()) {
                            send(socket, {{"jsonrpc", "2.0"}, {"id", body.value("id")}, {"result", QJsonObject{
                                {"isError", true}, {"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", loginError}}}}}}});
                            return;
                        }
                        const auto token = QString::fromLatin1(QJsonDocument(QJsonObject{{"alg", "EdDSA"}}).toJson(QJsonDocument::Compact).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)) + "."
                            + QString::fromLatin1(QJsonDocument(QJsonObject{{"sub", "fixture-user"}, {"exp", expiry}}).toJson(QJsonDocument::Compact).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)) + ".fixture-signature";
                        send(socket, {{"jsonrpc", "2.0"}, {"id", 2}, {"result", QJsonObject{{"structuredContent", QJsonObject{{"user_id", "fixture-user"}, {"token", token}}}}}});
                    } else if (path == "/v1/device-list") {
                        if (holdList) delayed.append(socket);
                        else send(socket, {{"devices", devices}});
                    } else if (path == "/v1/device-claims" || path == "/v1/device-app-enrollments") {
                        appId = body.value("app_id").toString(); secret = body.value("app_secret").toString();
                        if (claimStatus != 200) send(socket, {{"code", "unauthenticated"}}, claimStatus);
                        else send(socket, {{"device_id", body.value("device_id")}, {"device_name", "Fixture laser"}, {"claim_state", "ready"},
                            {"broker", QJsonObject{{"endpoint", "mqtt://127.0.0.1:1883"}, {"username", "app:" + appId},
                                {"publish_topic", malformedBroker ? "wrong/topic" : "app/" + appId + "/send"}, {"subscribe_topic", "app/" + appId + "/recv"}}}});
                    } else send(socket, {{"method", "PUT"}, {"object_key", "fixture-object"}, {"url", origin().toString() + "/fixture-put"}});
                });
            }
        });
        if (!listen(QHostAddress::LocalHost, 0)) qFatal("Fixture loopback listener unavailable");
    }
    QUrl origin() const { return QUrl(QString("http://127.0.0.1:%1").arg(serverPort())); }
    void send(QTcpSocket *socket, const QJsonObject &value, int status = 200) {
        auto data = QJsonDocument(value).toJson(QJsonDocument::Compact);
        const bool event = sse && value.contains("jsonrpc");
        if (event) data = "event: message\ndata: " + data + "\n\n";
        socket->write("HTTP/1.1 " + QByteArray::number(status) + " Result\r\nContent-Type: "
            + (event ? "text/event-stream" : "application/json") + "\r\nContent-Length: " + QByteArray::number(data.size()) + "\r\nConnection: close\r\n\r\n" + data);
        socket->disconnectFromHost();
    }
};

class DeviceAccessTests : public QObject {
    Q_OBJECT
    QTemporaryDir m_logs;
private slots:
    void initTestCase() {
        qunsetenv("CAVO_IOT_APP_CONFIG"); qunsetenv("CAVO_IOT_MAIN_TARGET");
        qputenv("CAVO_IOT_LOG_PATH", m_logs.filePath("iot.jsonl").toUtf8());
    }
    void loginListPinAndRestartReuseIdentity() {
        FixtureServer server;
        auto store = std::make_shared<MemoryStore>();
        QString firstId, firstSecret;
        for (int attempt = 0; attempt < 2; ++attempt) {
            cavo::device::DeviceSession device;
            cavo::community::AssetService assets;
            DeviceAccess access(&device, &assets, nullptr, store);
            access.setConfiguration(server.origin(), server.origin());
            access.login("fixture", "fixture-password");
            QTRY_VERIFY(!access.busy());
            QVERIFY(access.authenticated()); QCOMPARE(access.listState(), "empty");
            access.claim("fixture-device", "01234567");
            QTRY_VERIFY(!access.busy());
            QVERIFY(access.errorCode().isEmpty());
            QVERIFY(server.appId.startsWith("desktop-"));
            QCOMPARE(QByteArray::fromBase64(server.secret.toLatin1(), QByteArray::Base64UrlEncoding).size(), 32);
            if (attempt == 0) { firstId = server.appId; firstSecret = server.secret; }
            else { QCOMPARE(server.appId, firstId); QCOMPARE(server.secret, firstSecret); }
            QVERIFY(!device.configured()); // Claim success is not a transport connection.
            bool sawPin = false;
            for (const auto &request : server.requests) if (request.path == "/v1/device-claims") {
                QCOMPARE(request.body.value("pin"), "01234567");
                QVERIFY(!request.body.contains("claim_token")); QVERIFY(!request.body.contains("owner"));
                QVERIFY(!request.headers.contains("X-Iot-Owner-Id")); sawPin = true;
            }
            QVERIFY(sawPin);
            access.logout(); QVERIFY(!access.authenticated());
        }
        QCOMPARE(store->entries.size(), 1); // Logout removed only login; device identity remains.
        QFile log(m_logs.filePath("iot.jsonl")); QVERIFY(log.open(QIODevice::ReadOnly));
        const auto bytes = log.readAll();
        QVERIFY(bytes.contains("account_login_accepted")); QVERIFY(bytes.contains("account_claim_accepted"));
        QVERIFY(bytes.contains("correlation_id")); QVERIFY(bytes.contains("elapsed_ms"));
        QVERIFY(!bytes.contains("fixture-password")); QVERIFY(!bytes.contains("01234567"));
        QVERIFY(!bytes.contains(firstSecret.toUtf8())); QVERIFY(!bytes.contains("fixture-signature"));
    }
    void registrationThenLogin_data() {
        QTest::addColumn<bool>("sse");
        QTest::newRow("json") << false;
        QTest::newRow("sse") << true;
    }
    void registrationThenLogin() {
        QFETCH(bool, sse);
        FixtureServer server; server.sse = sse;
        auto store = std::make_shared<MemoryStore>();
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        access.setConfiguration(server.origin(), server.origin());
        access.registerAccount("new-account-fixture", "register-secret-marker");
        QTRY_COMPARE(access.listState(), "empty"); QVERIFY(access.authenticated());
        QStringList tools;
        for (const auto &request : server.requests) {
            if (request.body.value("method") == "tools/call") tools.append(request.body.value("params").toObject().value("name").toString());
        }
        QCOMPARE(tools, QStringList({"account.register", "account.login"}));
        const auto stored = store->entries.values().join(QByteArray{});
        QVERIFY(!stored.contains("register-secret-marker"));
        QFile log(m_logs.filePath("iot.jsonl")); QVERIFY(log.open(QIODevice::ReadOnly));
        const auto bytes = log.readAll(); QVERIFY(bytes.contains("account_registration_accepted"));
        QVERIFY(!bytes.contains("register-secret-marker")); QVERIFY(!bytes.contains("new-account-fixture"));
    }
    void registrationFailureDoesNotLoginOrRetry_data() {
        QTest::addColumn<QString>("remoteError"); QTest::addColumn<QString>("expected");
        QTest::newRow("taken") << QStringLiteral("account: 账号名已存在") << "name_taken";
        QTest::newRow("invalid") << QStringLiteral("account: 账号名或密码不能为空") << "account_fields_invalid";
        QTest::newRow("unavailable") << "private-remote-error-marker" << "unavailable";
    }
    void registrationFailureDoesNotLoginOrRetry() {
        QFETCH(QString, remoteError); QFETCH(QString, expected);
        FixtureServer server; server.registrationError = remoteError;
        auto store = std::make_shared<MemoryStore>();
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        access.setConfiguration(server.origin(), server.origin());
        access.registerAccount("fixture", "register-error-secret");
        QTRY_VERIFY(!access.busy()); QCOMPARE(access.errorCode(), expected);
        QVERIFY(!access.authenticated()); QVERIFY(store->entries.isEmpty());
        int calls = 0;
        for (const auto &request : server.requests) if (request.body.value("method") == "tools/call") {
            ++calls; QCOMPARE(request.body.value("params").toObject().value("name"), "account.register");
        }
        QCOMPARE(calls, 1);
        QFile log(m_logs.filePath("iot.jsonl")); QVERIFY(log.open(QIODevice::ReadOnly));
        const auto bytes = log.readAll(); QVERIFY(!bytes.contains("register-error-secret"));
        QVERIFY(!bytes.contains("private-remote-error-marker"));
    }
    void registrationRejectsBlankInputWithoutRequests() {
        FixtureServer server;
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, std::make_shared<MemoryStore>());
        access.setConfiguration(server.origin(), server.origin());
        access.registerAccount(" ", "password"); QCOMPARE(access.errorCode(), "account_fields_invalid");
        access.registerAccount("fixture", " \t"); QCOMPARE(access.errorCode(), "account_fields_invalid");
        QVERIFY(server.requests.isEmpty());
    }
    void failedLoginNeverRegisters() {
        FixtureServer server; server.loginError = QStringLiteral("account: 账号名或密码错误");
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, std::make_shared<MemoryStore>());
        access.setConfiguration(server.origin(), server.origin());
        access.login("missing-fixture", "wrong-password-marker");
        QTRY_VERIFY(!access.busy()); QCOMPARE(access.errorCode(), "invalid_credentials");
        for (const auto &request : server.requests) if (request.body.value("method") == "tools/call")
            QCOMPARE(request.body.value("params").toObject().value("name"), "account.login");
        QVERIFY(!access.authenticated());
    }
    void secureStorageFailurePreventsClaim() {
        FixtureServer server;
        auto store = std::make_shared<MemoryStore>(); store->writable = false;
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "fixture-password");
        QTRY_VERIFY(!access.busy()); QCOMPARE(access.errorCode(), "secure_store");
        access.claim("fixture-device", "01234567");
        QCOMPARE(access.errorCode(), "secure_store");
        for (const auto &request : server.requests) QVERIFY(request.path != "/v1/device-claims");
    }
    void badPinDoesNotLogoutAndMalformedAccessDoesNotConnect() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "fixture-password");
        QTRY_VERIFY(!access.busy());
        server.claimStatus = 401;
        access.claim("fixture-device", "01234567"); QTRY_VERIFY(!access.busy());
        QCOMPARE(access.errorCode(), "unauthenticated"); QVERIFY(access.authenticated());
        server.claimStatus = 200; server.malformedBroker = true;
        access.claim("fixture-device", "01234567"); QTRY_VERIFY(!access.busy());
        QCOMPARE(access.errorCode(), "invalid_response"); QVERIFY(!device.configured());
    }
    void qrOriginExpiryDuplicatesAndExplicitTokenClaim() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        access.setConfiguration(server.origin(), server.origin());
        QUrl link("cavo://device-claim/v1");
        QUrlQuery query;
        query.addQueryItem("cloud", server.origin().toString()); query.addQueryItem("device_id", "fixture-device");
        query.addQueryItem("claim_token", QString(22, 'a'));
        query.addQueryItem("expires_at", QDateTime::currentDateTimeUtc().addSecs(300).toString(Qt::ISODate));
        link.setQuery(query);
        QVERIFY(access.parseClaimLink(link.toString(QUrl::FullyEncoded)));
        QCOMPARE(access.claimDeviceId(), "fixture-device");
        QCOMPARE(server.requests.size(), 0);
        auto bad = query; bad.addQueryItem("device_id", "other-device"); link.setQuery(bad);
        QVERIFY(!access.parseClaimLink(link.toString(QUrl::FullyEncoded))); QVERIFY(!access.hasClaimToken());
        bad = query; bad.removeAllQueryItems("cloud"); bad.addQueryItem("cloud", "https://untrusted.invalid"); link.setQuery(bad);
        QVERIFY(!access.parseClaimLink(link.toString(QUrl::FullyEncoded))); QCOMPARE(access.errorCode(), "untrusted_origin");
        bad = query; bad.removeAllQueryItems("expires_at"); bad.addQueryItem("expires_at", QDateTime::currentDateTimeUtc().addSecs(-1).toString(Qt::ISODate)); link.setQuery(bad);
        QVERIFY(!access.parseClaimLink(link.toString(QUrl::FullyEncoded))); QCOMPARE(access.errorCode(), "expired");
        access.login("fixture", "fixture-password"); QTRY_VERIFY(!access.busy());
        link.setQuery(query); QVERIFY(access.parseClaimLink(link.toString(QUrl::FullyEncoded)));
        access.claim(access.claimDeviceId(), {}); QTRY_VERIFY(!access.busy());
        QVERIFY(access.errorCode().isEmpty()); QVERIFY(!access.hasClaimToken());
        bool sawToken = false;
        for (const auto &request : server.requests) if (request.path == "/v1/device-claims") {
            QVERIFY(request.body.contains("claim_token")); QVERIFY(!request.body.contains("pin")); sawToken = true;
        }
        QVERIFY(sawToken);
    }
    void expiredJwtAndStaleListCannotRestoreSession() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "fixture-password");
        QTRY_COMPARE(access.listState(), "empty");
        server.holdList = true; access.refresh(); QTRY_COMPARE(server.delayed.size(), 1);
        // Closing the session cancels the old generation even if a response is already in flight.
        access.setChangeGuard([] { return true; });
        access.setConfiguration(server.origin(), server.origin());
        access.logout();
        if (server.delayed[0]->state() == QAbstractSocket::ConnectedState) server.send(server.delayed[0], {{"devices", QJsonArray{}}});
        QTest::qWait(30); QVERIFY(!access.authenticated()); QVERIFY(access.devices().isEmpty());
        server.holdList = false; server.expiry = QDateTime::currentSecsSinceEpoch() - 1;
        access.login("fixture", "fixture-password"); QTRY_VERIFY(!access.busy());
        QVERIFY(!access.authenticated()); QCOMPARE(access.errorCode(), "invalid_response");
    }
    void accountAssetsUseBearerOnlyAndGuardBlocksMutation() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        access.setConfiguration(server.origin(), server.origin());
        access.configureAssets(server.origin().toString(), "demo-owner");
        access.login("fixture", "fixture-password"); QTRY_COMPARE(access.listState(), "empty");
        QSignalSpy ticket(&assets, &cavo::community::AssetService::uploadTicketReady);
        assets.requestUploadTicket("job", "text/plain"); QTRY_COMPARE(ticket.size(), 1);
        const auto request = server.requests.last(); QCOMPARE(request.path, "/v1/files/uploads");
        QVERIFY(request.headers.contains("Authorization: Bearer "));
        QVERIFY(!request.headers.contains("X-Iot-Owner-Id")); QVERIFY(!request.body.contains("owner"));
        access.setChangeGuard([] { return false; });
        const auto count = server.requests.size();
        access.logout(); QVERIFY(access.authenticated()); QCOMPARE(access.errorCode(), "busy");
        access.claim("fixture-device", "01234567"); QCOMPARE(server.requests.size(), count);
        access.selectDevice("fixture-device"); QCOMPARE(server.requests.size(), count);
        access.setChangeGuard([] { return true; }); access.logout(); QVERIFY(!assets.configured());
    }
    void secondClientEnrollmentUsesOwnIdentityAndNoClaimCode() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        server.devices.append(QJsonObject{{"device_id", "already-claimed"}, {"device_name", "Fixture laser"},
            {"lifecycle", "active"}, {"claim_state", "ready"}, {"provisioning_state", "ready"}, {"presence", "online"}});
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "fixture-password");
        QTRY_COMPARE(access.listState(), "ready");
        QCOMPARE(access.devices().size(), 1);
        QVERIFY(device.connectionState() != "connected"); // Cloud presence cannot establish local readiness.
        server.malformedBroker = true;
        access.selectDevice("already-claimed"); QTRY_VERIFY(!access.busy());
        QCOMPARE(access.errorCode(), "invalid_response"); QVERIFY(!device.configured());
        const auto request = server.requests.last();
        QCOMPARE(request.path, "/v1/device-app-enrollments");
        QCOMPARE(request.body.value("device_id"), "already-claimed");
        QCOMPARE(request.body.size(), 4);
        QVERIFY(request.body.contains("token")); QVERIFY(request.body.contains("app_id")); QVERIFY(request.body.contains("app_secret"));
        QVERIFY(!request.body.contains("pin")); QVERIFY(!request.body.contains("claim_token"));
        QVERIFY(!QJsonDocument::fromVariant(access.devices()).toJson().contains(server.secret.toUtf8()));
    }
    void connectionFeedbackSurvivesRefreshAndSameDeviceSelectionIsIdempotent() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        server.devices.append(QJsonObject{{"device_id", "fixture-device"}, {"device_name", "Fixture laser"},
            {"lifecycle", "active"}, {"claim_state", "ready"}, {"provisioning_state", "ready"}, {"presence", "online"}});
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "fixture-password");
        QTRY_COMPARE(access.listState(), "ready");
        store->writable = false;
        access.selectDevice("fixture-device"); QTRY_VERIFY(!access.busy());
        QCOMPARE(access.errorCode(), "secure_store"); QVERIFY(access.connectionFailed());
        QCOMPARE(access.connectionDeviceId(), "fixture-device");
        const auto failure = access.connectionStatus();
        QVERIFY(!access.showAccountStatus()); // The same failure is already shown in its device row.
        access.refresh(); QVERIFY(access.busy()); QCOMPARE(access.connectionStatus(), failure);
        QTRY_VERIFY(!access.busy()); QCOMPARE(access.connectionStatus(), failure);
        QVERIFY(!access.showAccountStatus());
        store->writable = true;
        access.selectDevice("fixture-device"); QTRY_VERIFY(!access.busy());
        // No SDK transport is loaded in this fixture; drive only authoritative session events.
        QVERIFY(QMetaObject::invokeMethod(&device, "handleConnected", Qt::DirectConnection));
        QVERIFY(!access.canChange()); QVERIFY(!access.jobChangeBlocked());
        QVERIFY(access.connectionBusy()); // Busy cannot erase the preceding SDK/configuration failure.
        QVERIFY(access.connectionFailed());
        const auto count = server.requests.size();
        access.selectDevice("fixture-device"); QCOMPARE(server.requests.size(), count);
        QVERIFY(QMetaObject::invokeMethod(&device, "handleMessage", Qt::DirectConnection,
            Q_ARG(QString, QString("main")), Q_ARG(QJsonObject, (QJsonObject{{"type", "event"}, {"method", "device.job.state"},
                {"params", QJsonObject{{"runtime_id", "fixture-boot"}, {"device_seq", 1}, {"phase", "empty"}, {"simulated", true}}}}))));
        QVERIFY(QMetaObject::invokeMethod(&device, "handleMessage", Qt::DirectConnection,
            Q_ARG(QString, QString("main")), Q_ARG(QJsonObject, (QJsonObject{{"type", "event"}, {"method", "device.jog.position"},
                {"params", QJsonObject{{"runtime_id", "fixture-boot"}, {"device_seq", 1}, {"homing", "unknown"}}}}))));
        QCOMPARE(device.connectionState(), "connected");
        QVERIFY(!access.connectionFailed()); QVERIFY(access.connectionStatus().contains(QStringLiteral("已连接")));
        QVERIFY(access.showAccountStatus());
        QSignalSpy connects(&device, &cavo::device::DeviceSession::connectRequested);
        QSignalSpy closes(&device, &cavo::device::DeviceSession::closeRequested);
        access.selectDevice("fixture-device"); access.selectDevice("fixture-device");
        QCOMPARE(server.requests.size(), count); QCOMPARE(connects.size(), 0); QCOMPARE(closes.size(), 0);
        QCOMPARE(device.runtimeId(), "fixture-boot");
        QVERIFY(QMetaObject::invokeMethod(&device, "handleFailure", Qt::DirectConnection,
            Q_ARG(QString, QString("iot_connect")), Q_ARG(QString, QString("NotAuthorized"))));
        QVERIFY(access.connectionFailed());
        const auto transportFailure = access.connectionStatus();
        QVERIFY(transportFailure.contains(QStringLiteral("鉴权")));
        access.refresh(); QTRY_VERIFY(!access.busy()); QCOMPARE(access.connectionStatus(), transportFailure);
    }
    void claimSuccessSignalIsSpecificAndDoesNotFireOnRefreshOrFailure() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        QSignalSpy claimed(&access, &DeviceAccess::claimSucceeded);
        access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "fixture-password");
        QTRY_VERIFY(!access.busy());
        server.claimStatus = 401; access.claim("fixture-device", "01234567");
        QTRY_VERIFY(!access.busy()); QCOMPARE(claimed.size(), 0);
        server.claimStatus = 200; access.claim("fixture-device", "01234567");
        QTRY_VERIFY(!access.busy()); QCOMPARE(claimed.size(), 1);
        QCOMPARE(claimed[0][0].toString(), "fixture-device");
        QVERIFY(access.status().contains(QStringLiteral("认领成功")));
        access.refresh(); QTRY_VERIFY(!access.busy()); QCOMPARE(claimed.size(), 1);
    }
    void savedLoginIsValidatedBeforeAuthorizationWithoutReplayingDeviceEffects() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        {
            cavo::device::DeviceSession device; cavo::community::AssetService assets;
            DeviceAccess access(&device, &assets, nullptr, store);
            access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "no-persist-password-marker");
            QTRY_COMPARE(access.listState(), "empty");
            access.claim("fixture-device", "01234567"); QTRY_VERIFY(!access.busy());
        }
        QCOMPARE(store->entries.size(), 2);
        QString loginKey; QByteArray token;
        for (auto it = store->entries.begin(); it != store->entries.end(); ++it) {
            QVERIFY(!it.value().contains("no-persist-password-marker"));
            if (it.key().startsWith("login-v1-")) { loginKey = it.key(); token = QJsonDocument::fromJson(it.value()).object().value("token").toString().toUtf8(); }
        }
        QVERIFY(!loginKey.isEmpty()); QVERIFY(!token.isEmpty());
        server.holdProfile = true; const auto before = server.requests.size();
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        QSignalSpy effects(&device, &cavo::device::DeviceSession::mainRequest);
        QSignalSpy connects(&device, &cavo::device::DeviceSession::connectRequested);
        DeviceAccess restored(&device, &assets, nullptr, store);
        restored.setConfiguration(server.origin(), server.origin());
        QTRY_COMPARE(server.delayed.size(), 1);
        QVERIFY(!restored.authenticated()); QVERIFY(!assets.configured());
        QCOMPARE(restored.sessionRestoreState(), "checking");
        QCOMPARE(server.requests.last().body.value("params").toObject().value("name"), "account.get_profile");
        QCOMPARE(server.requests.last().body.value("params").toObject().value("arguments").toObject().value("token").toString().toUtf8(), token);
        server.send(server.delayed.takeFirst(), {{"jsonrpc", "2.0"}, {"id", 4}, {"result", QJsonObject{{"structuredContent", QJsonObject{{"user_id", "fixture-user"}, {"name", "fixture"}}}}}});
        QTRY_COMPARE(restored.listState(), "empty"); QVERIFY(restored.authenticated());
        QVERIFY(restored.selectedDeviceId().isEmpty()); // Listing does not require reading the device identity.
        QVERIFY(assets.configured()); QVERIFY(!device.configured()); QCOMPARE(effects.size(), 0); QCOMPARE(connects.size(), 0);
        for (int i = before; i < server.requests.size(); ++i) {
            const auto name = server.requests[i].body.value("params").toObject().value("name").toString();
            QVERIFY(name != "account.login"); QVERIFY(server.requests[i].path != "/v1/device-claims");
        }
        QFile log(m_logs.filePath("iot.jsonl")); QVERIFY(log.open(QIODevice::ReadOnly));
        const auto logged = log.readAll(); QVERIFY(!logged.contains(token)); QVERIFY(!logged.contains("no-persist-password-marker"));
    }
    void savedLoginNetworkFailureIsRetainedAndCanRetryOrLogout() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        {
            cavo::device::DeviceSession device; cavo::community::AssetService assets;
            DeviceAccess access(&device, &assets, nullptr, store);
            access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "private-password");
            QTRY_COMPARE(access.listState(), "empty");
            access.claim("fixture-device", "01234567"); QTRY_VERIFY(!access.busy());
        }
        const auto saved = store->entries;
        server.profileStatus = 503;
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess restored(&device, &assets, nullptr, store);
        restored.setConfiguration(server.origin(), server.origin());
        QTRY_COMPARE(restored.sessionRestoreState(), "retry");
        QVERIFY(!restored.authenticated()); QVERIFY(!assets.configured()); QCOMPARE(store->entries, saved);
        const auto count = server.requests.size();
        restored.refresh(); restored.claim("fixture-device", "01234567");
        QCOMPARE(server.requests.size(), count); QCOMPARE(store->entries, saved);
        server.profileStatus = 200; restored.restoreLogin();
        QTRY_COMPARE(restored.listState(), "empty"); QVERIFY(restored.authenticated());
        store->writable = false; restored.logout();
        QCOMPARE(restored.errorCode(), "secure_store"); QVERIFY(restored.authenticated()); QCOMPARE(store->entries, saved);
        store->writable = true;
        restored.logout(); QVERIFY(!restored.authenticated());
        QCOMPARE(store->entries.size(), 1); QVERIFY(!store->entries.keys().first().startsWith("login-v1-"));
    }
    void savedLoginExpiryAndServiceRejectionClearOnlyLogin_data() {
        QTest::addColumn<bool>("localExpiry");
        QTest::newRow("expired") << true; QTest::newRow("service-invalid-token") << false;
    }
    void savedLoginExpiryAndServiceRejectionClearOnlyLogin() {
        QFETCH(bool, localExpiry);
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        {
            cavo::device::DeviceSession device; cavo::community::AssetService assets;
            DeviceAccess access(&device, &assets, nullptr, store);
            access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "private-password");
            QTRY_COMPARE(access.listState(), "empty");
            access.claim("fixture-device", "01234567"); QTRY_VERIFY(!access.busy());
        }
        if (localExpiry) {
            for (auto it = store->entries.begin(); it != store->entries.end(); ++it) if (it.key().startsWith("login-v1-")) {
                auto value = QJsonDocument::fromJson(it.value()).object();
                auto parts = value.value("token").toString().split('.');
                parts[1] = QString::fromLatin1(QJsonDocument(QJsonObject{{"sub", "fixture-user"}, {"exp", QDateTime::currentSecsSinceEpoch() - 1}}).toJson(QJsonDocument::Compact).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
                value.insert("token", parts.join('.')); it.value() = QJsonDocument(value).toJson(QJsonDocument::Compact);
            }
        } else server.profileError = QStringLiteral("account: 登录状态无效，请重新登录");
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess restored(&device, &assets, nullptr, store);
        restored.setConfiguration(server.origin(), server.origin());
        QTRY_COMPARE(restored.errorCode(), "login_required");
        QVERIFY(!restored.authenticated()); QVERIFY(!assets.configured());
        QCOMPARE(store->entries.size(), 1); QVERIFY(!store->entries.keys().first().startsWith("login-v1-"));
    }
    void savedLoginIsScopedToApplicationAndServices() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        const auto originalName = QCoreApplication::applicationName();
        const auto restoreName = qScopeGuard([&] { QCoreApplication::setApplicationName(originalName); });
        {
            cavo::device::DeviceSession device; cavo::community::AssetService assets;
            DeviceAccess access(&device, &assets, nullptr, store);
            access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "private-password");
            QTRY_COMPARE(access.listState(), "empty");
        }
        const auto saved = store->entries; const auto count = server.requests.size();
        QCoreApplication::setApplicationName(originalName + "-other-app");
        {
            cavo::device::DeviceSession device; cavo::community::AssetService assets;
            DeviceAccess other(&device, &assets, nullptr, store);
            other.setConfiguration(server.origin(), server.origin()); QTest::qWait(20);
            QVERIFY(!other.authenticated()); QCOMPARE(server.requests.size(), count);
            other.logout(); QCOMPARE(store->entries, saved);
        }
        QCoreApplication::setApplicationName(originalName);
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess otherService(&device, &assets, nullptr, store);
        auto otherOrigin = server.origin(); otherOrigin.setPort(server.serverPort() + 1);
        otherService.setConfiguration(server.origin(), otherOrigin); QTest::qWait(20);
        QVERIFY(!otherService.authenticated()); QCOMPARE(server.requests.size(), count); QCOMPARE(store->entries, saved);
    }
    void identityAccessFailureKeepsOriginalIdentityAndExplainsAuthorization() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        {
            cavo::device::DeviceSession device; cavo::community::AssetService assets;
            DeviceAccess access(&device, &assets, nullptr, store);
            access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "private-password");
            QTRY_COMPARE(access.listState(), "empty");
            access.claim("fixture-device", "01234567"); QTRY_VERIFY(!access.busy());
        }
        const auto saved = store->entries; store->deniedKind = "device_identity";
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess restored(&device, &assets, nullptr, store);
        restored.setConfiguration(server.origin(), server.origin());
        QTRY_COMPARE(restored.listState(), "empty"); QVERIFY(restored.errorCode().isEmpty());
        restored.selectDevice("fixture-device"); QCOMPARE(restored.errorCode(), "secure_store");
        QVERIFY(restored.authenticated()); QVERIFY(!device.configured()); QCOMPARE(store->entries, saved);
        QVERIFY(restored.status().contains(QStringLiteral("未授权")));
        QVERIFY(restored.status().contains(QStringLiteral("无需重新认领")));
        QFile log(m_logs.filePath("iot.jsonl")); QVERIFY(log.open(QIODevice::ReadOnly)); const auto bytes = log.readAll();
        QVERIFY(bytes.contains("credential_store_failed")); QVERIFY(bytes.contains("\"os_status\":-25293"));
        QVERIFY(!bytes.contains("private-password"));
    }
    void explicitIdentityAuthorizationReusesOriginalCredentialsWithoutClaim() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        server.devices.append(QJsonObject{{"device_id", "fixture-device"}, {"device_name", "Fixture laser"},
            {"presence", "online"}, {"lifecycle", "active"}, {"claim_state", "ready"}, {"provisioning_state", "ready"}});
        {
            cavo::device::DeviceSession device; cavo::community::AssetService assets;
            DeviceAccess access(&device, &assets, nullptr, store);
            access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "private-password");
            QTRY_COMPARE(access.listState(), "ready");
            access.claim("seed-device", "01234567"); QTRY_VERIFY(!access.busy());
        }
        QJsonObject identity;
        for (auto it = store->entries.cbegin(); it != store->entries.cend(); ++it)
            if (!it.key().startsWith("login-v1-")) identity = QJsonDocument::fromJson(it.value()).object();
        QVERIFY(!identity.isEmpty());
        const auto saved = store->entries; const auto writes = store->writes;
        store->deniedKind = "device_identity"; server.malformedBroker = true;
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        QSignalSpy effects(&device, &cavo::device::DeviceSession::mainRequest);
        QSignalSpy connects(&device, &cavo::device::DeviceSession::connectRequested);
        DeviceAccess restored(&device, &assets, nullptr, store);
        restored.setConfiguration(server.origin(), server.origin());
        QTRY_COMPARE(restored.listState(), "ready");
        restored.selectDevice("fixture-device"); QCOMPARE(restored.errorCode(), "secure_store");
        QVERIFY(restored.credentialAuthorizationNeeded()); QCOMPARE(store->consentReads, 0);
        restored.selectDevice("fixture-device"); QCOMPARE(store->consentReads, 0);
        const auto requests = server.requests.size();
        restored.setChangeGuard([] { return false; }); restored.authorizeCredentialsAndRetry();
        QCOMPARE(store->consentReads, 0); QCOMPARE(server.requests.size(), requests);
        restored.setChangeGuard([] { return true; });
        store->onConsentRead = [&] {
            restored.authorizeCredentialsAndRetry(); // Busy blocks a second click during the same read.
            restored.setChangeGuard([] { return false; });
        };
        restored.authorizeCredentialsAndRetry();
        QCOMPARE(store->consentReads, 1); QCOMPARE(server.requests.size(), requests);
        QCOMPARE(restored.errorCode(), "busy"); QVERIFY(restored.credentialAuthorizationNeeded());
        QCOMPARE(store->entries, saved); QCOMPARE(store->writes, writes);
        store->onConsentRead = {}; restored.setChangeGuard([] { return true; });
        restored.authorizeCredentialsAndRetry();
        QTRY_COMPARE(server.appId, identity.value("app_id").toString());
        QTRY_VERIFY(!restored.busy());
        QCOMPARE(server.secret, identity.value("app_secret").toString());
        QCOMPARE(store->consentReads, 2); QCOMPARE(store->entries, saved); QCOMPARE(store->writes, writes);
        QVERIFY(!restored.credentialAuthorizationNeeded());
        QCOMPARE(restored.errorCode(), "invalid_response"); // The fixture stops before native transport.
        QCOMPARE(effects.size(), 0); QCOMPARE(connects.size(), 0);
        for (int i = requests; i < server.requests.size(); ++i) QVERIFY(server.requests[i].path != "/v1/device-claims");
        restored.authorizeCredentialsAndRetry(); QCOMPARE(store->consentReads, 2);
    }
    void explicitAuthorizationFailurePreservesIdentityAndRetry_data() {
        QTest::addColumn<int>("status"); QTest::addColumn<QString>("error");
        QTest::newRow("cancelled") << -128 << "credential_authorization_cancelled";
        QTest::newRow("denied") << -25293 << "secure_store";
        QTest::newRow("locked") << -25308 << "secure_store";
        QTest::newRow("missing") << -25300 << "credential_missing";
    }
    void explicitAuthorizationFailurePreservesIdentityAndRetry() {
        QFETCH(int, status); QFETCH(QString, error);
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        {
            cavo::device::DeviceSession device; cavo::community::AssetService assets;
            DeviceAccess access(&device, &assets, nullptr, store);
            access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "private-password");
            QTRY_COMPARE(access.listState(), "empty");
            access.claim("fixture-device", "01234567"); QTRY_VERIFY(!access.busy());
        }
        const auto saved = store->entries; const auto writes = store->writes;
        store->deniedKind = "device_identity"; store->consentStatus = status;
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        QSignalSpy effects(&device, &cavo::device::DeviceSession::mainRequest);
        QSignalSpy connects(&device, &cavo::device::DeviceSession::connectRequested);
        DeviceAccess restored(&device, &assets, nullptr, store);
        restored.setConfiguration(server.origin(), server.origin());
        QTRY_COMPARE(restored.listState(), "empty");
        restored.selectDevice("fixture-device"); QCOMPARE(restored.errorCode(), "secure_store");
        const auto requests = server.requests.size();
        QCOMPARE(store->consentReads, 0);
        restored.authorizeCredentialsAndRetry();
        QCOMPARE(restored.errorCode(), error); QVERIFY(!restored.busy());
        QVERIFY(restored.credentialAuthorizationNeeded()); QVERIFY(restored.authenticated());
        QCOMPARE(store->consentReads, 1); QCOMPARE(store->entries, saved); QCOMPARE(store->writes, writes);
        QCOMPARE(server.requests.size(), requests); QCOMPARE(effects.size(), 0); QCOMPARE(connects.size(), 0);
        restored.authorizeCredentialsAndRetry(); QCOMPARE(store->consentReads, 2);
        if (status == -25300) {
            store->deniedKind.clear();
            for (const auto &key : store->entries.keys()) if (!key.startsWith("login-v1-")) store->entries.remove(key);
            restored.claim("fixture-device", "01234567");
            QCOMPARE(restored.errorCode(), "credential_missing"); QCOMPARE(store->writes, writes);
            QCOMPARE(server.requests.size(), requests);
        }
        restored.logout(); QVERIFY(!restored.credentialAuthorizationNeeded());
    }
    void explicitLoginAuthorizationStillRequiresServerValidation() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        {
            cavo::device::DeviceSession device; cavo::community::AssetService assets;
            DeviceAccess access(&device, &assets, nullptr, store);
            access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "private-password");
            QTRY_COMPARE(access.listState(), "empty");
        }
        const auto saved = store->entries; store->deniedKind = "login"; server.holdProfile = true;
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        QSignalSpy effects(&device, &cavo::device::DeviceSession::mainRequest);
        DeviceAccess restored(&device, &assets, nullptr, store);
        restored.setConfiguration(server.origin(), server.origin());
        QTRY_VERIFY(restored.credentialAuthorizationNeeded());
        QVERIFY(!restored.authenticated()); QCOMPARE(store->consentReads, 0);
        restored.authorizeCredentialsAndRetry();
        QTRY_COMPARE(server.delayed.size(), 1);
        QCOMPARE(store->consentReads, 1); QVERIFY(!restored.authenticated()); QVERIFY(!assets.configured());
        server.send(server.delayed.takeFirst(), {{"jsonrpc", "2.0"}, {"id", 4}, {"result", QJsonObject{{"structuredContent", QJsonObject{{"user_id", "fixture-user"}, {"name", "fixture"}}}}}});
        QTRY_COMPARE(restored.listState(), "empty");
        QVERIFY(restored.authenticated()); QVERIFY(!restored.credentialAuthorizationNeeded());
        QCOMPARE(store->entries, saved); QCOMPARE(effects.size(), 0);
        for (const auto &request : server.requests) QVERIFY(request.path != "/v1/device-claims");
    }
    void ownedDevicesListWithoutIdentityEvenWhenLoginCannotBeSaved_data() {
        QTest::addColumn<bool>("writable");
        QTest::newRow("identity-unreadable") << true; QTest::newRow("login-unwritable") << false;
    }
    void ownedDevicesListWithoutIdentityEvenWhenLoginCannotBeSaved() {
        QFETCH(bool, writable);
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        store->writable = writable; store->deniedKind = "device_identity";
        server.devices.append(QJsonObject{{"device_id", "already-owned"}, {"device_name", "Owned laser"},
            {"presence", "online"}, {"lifecycle", "active"}, {"claim_state", "ready"}, {"provisioning_state", "ready"}});
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "private-password");
        QTRY_COMPARE(access.listState(), "ready"); QVERIFY(access.authenticated());
        QCOMPARE(access.devices().size(), 1); QVERIFY(assets.configured());
        QCOMPARE(store->reads, writable ? 1 : 0); QCOMPARE(store->writes, 1); QCOMPARE(store->consentReads, 0);
        QCOMPARE(access.errorCode(), writable ? QString{} : QString("secure_store"));
        QVERIFY(!device.configured());
        for (const auto &request : server.requests) {
            QVERIFY(request.path != "/v1/device-claims"); QVERIFY(request.path != "/v1/device-app-enrollments");
        }
    }
    void unreadableLoginUpdateIsNotReportedAsPersistedAndDevicesStillList() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>(); store->deniedKind = "login";
        server.devices.append(QJsonObject{{"device_id", "already-owned"}, {"device_name", "Owned laser"},
            {"presence", "online"}, {"lifecycle", "active"}, {"claim_state", "ready"}, {"provisioning_state", "ready"}});
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "private-password");
        QTRY_COMPARE(access.listState(), "ready"); QVERIFY(access.authenticated());
        QCOMPARE(access.errorCode(), "secure_store"); QVERIFY(access.credentialAuthorizationNeeded());
        QVERIFY(access.showAccountStatus()); QCOMPARE(access.devices().size(), 1);
        QCOMPARE(store->writes, 1); QCOMPARE(store->reads, 1); QCOMPARE(store->consentReads, 0);
        QVERIFY(!device.configured());
    }
    void sessionOnlyReusesLoginAndEnrollsIndependentClientWithoutDurableAccess() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        server.devices.append(QJsonObject{{"device_id", "fixture-device"}, {"device_name", "Fixture laser"},
            {"presence", "online"}, {"lifecycle", "active"}, {"claim_state", "ready"}, {"provisioning_state", "ready"}});
        QString originalId, originalSecret;
        {
            cavo::device::DeviceSession device; cavo::community::AssetService assets;
            DeviceAccess access(&device, &assets, nullptr, store);
            access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "private-password");
            QTRY_COMPARE(access.listState(), "ready");
            access.claim("fixture-device", "01234567"); QTRY_VERIFY(!access.busy());
            originalId = server.appId; originalSecret = server.secret;
        }
        const auto saved = store->entries; store->deniedKind = "device_identity";
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        QSignalSpy effects(&device, &cavo::device::DeviceSession::mainRequest);
        DeviceAccess access(&device, &assets, nullptr, store);
        access.setConfiguration(server.origin(), server.origin());
        QTRY_COMPARE(access.listState(), "ready"); QVERIFY(access.authenticated());
        access.selectDevice("fixture-device"); QCOMPARE(access.errorCode(), "secure_store");
        const auto reads = store->reads, writes = store->writes, removes = store->removes;
        const auto before = server.requests.size();
        access.setChangeGuard([] { return false; }); access.continueDemoSession();
        QVERIFY(!access.sessionOnly()); QCOMPARE(access.errorCode(), "busy");
        access.setChangeGuard([] { return true; }); access.continueDemoSession();
        QTRY_COMPARE(access.listState(), "ready"); QVERIFY(access.sessionOnly()); QVERIFY(access.authenticated());
        QVERIFY(!access.credentialAuthorizationNeeded()); QVERIFY(assets.configured());
        const auto listed = server.requests.size(); access.continueDemoSession(); QCOMPARE(server.requests.size(), listed);
        access.selectDevice("fixture-device"); QTRY_VERIFY(!access.busy());
        QVERIFY(server.appId != originalId); QVERIFY(server.secret != originalSecret);
        QVERIFY(server.appId.startsWith("desktop-"));
        QCOMPARE(QByteArray::fromBase64(server.secret.toLatin1(), QByteArray::Base64UrlEncoding).size(), 32);
        QCOMPARE(access.selectedDeviceId(), "fixture-device");
        int enrollments = 0;
        for (int i = before; i < server.requests.size(); ++i) {
            const auto &request = server.requests[i];
            QVERIFY(request.path != "/v1/device-claims");
            QVERIFY(request.body.value("params").toObject().value("name") != "account.login");
            if (request.path == "/v1/device-app-enrollments") {
                ++enrollments; QCOMPARE(request.body.value("app_id"), server.appId);
                QVERIFY(!request.body.contains("pin")); QVERIFY(!request.body.contains("claim_token"));
            }
        }
        QCOMPARE(enrollments, 1); QCOMPARE(effects.size(), 0);
        QCOMPARE(store->entries, saved); QCOMPARE(store->reads, reads); QCOMPARE(store->writes, writes);
        QCOMPARE(store->removes, removes); QCOMPARE(store->consentReads, 0);
        QFile log(m_logs.filePath("iot.jsonl")); QVERIFY(log.open(QIODevice::ReadOnly));
        const auto logged = log.readAll(); QVERIFY(!logged.contains(server.secret.toUtf8()));
        QVERIFY(!logged.contains(originalSecret.toUtf8()));
        access.logout(); QVERIFY(!access.sessionOnly()); QVERIFY(!access.authenticated());
        QCOMPARE(store->entries, saved); QCOMPARE(store->reads, reads); QCOMPARE(store->writes, writes); QCOMPARE(store->removes, removes);
    }
    void sessionOnlyLoginNeverFallsBackToDurableStoreAndRestartDefaultsToNormal() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>(); store->writable = false; store->deniedKind = "login";
        {
            cavo::device::DeviceSession device; cavo::community::AssetService assets;
            DeviceAccess access(&device, &assets, nullptr, store);
            access.setConfiguration(server.origin(), server.origin());
            QTRY_COMPARE(access.errorCode(), "secure_store");
            const auto reads = store->reads;
            access.continueDemoSession(); QVERIFY(access.sessionOnly()); QVERIFY(!access.authenticated());
            access.login("fixture", "temporary-password-marker");
            QTRY_COMPARE(access.listState(), "empty"); QVERIFY(access.authenticated());
            // Subsequent authentication and configuration changes stay on the session store.
            access.setConfiguration(server.origin(), server.origin());
            access.login("fixture", "temporary-password-marker"); QTRY_COMPARE(access.listState(), "empty");
            QVERIFY(access.sessionOnly()); QCOMPARE(store->reads, reads); QCOMPARE(store->writes, 0); QCOMPARE(store->removes, 0);
            access.logout(); QVERIFY(!access.sessionOnly()); QCOMPARE(store->removes, 0);
        }
        QVERIFY(store->entries.isEmpty());
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess restarted(&device, &assets, nullptr, store);
        QVERIFY(!restarted.sessionOnly()); QVERIFY(!restarted.authenticated());
        restarted.setConfiguration(server.origin(), server.origin()); QTRY_COMPARE(restarted.errorCode(), "secure_store");
        QVERIFY(!restarted.sessionOnly()); QVERIFY(!restarted.authenticated());
    }
    void sessionOnlyCannotDiscardActiveOrUnknownJobs_data() {
        QTest::addColumn<QString>("phase");
        QTest::newRow("active") << "running"; QTest::newRow("unknown") << "unknown";
    }
    void sessionOnlyCannotDiscardActiveOrUnknownJobs() {
        QFETCH(QString, phase);
        auto store = std::make_shared<MemoryStore>();
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        QVERIFY(QMetaObject::invokeMethod(&device, "handleConnected", Qt::DirectConnection));
        QVERIFY(QMetaObject::invokeMethod(&device, "handleMessage", Qt::DirectConnection,
            Q_ARG(QString, QString("main")), Q_ARG(QJsonObject, (QJsonObject{{"type", "event"}, {"method", "device.job.state"},
                {"params", QJsonObject{{"runtime_id", "fixture-session-guard"}, {"device_seq", 1}, {"phase", phase}, {"simulated", true}}}}))));
        QVERIFY(device.jobSwitchingBlocked());
        access.continueDemoSession();
        QVERIFY(!access.sessionOnly()); QCOMPARE(access.errorCode(), "busy"); QCOMPARE(device.jobPhase(), phase);
        QCOMPARE(store->reads, 0); QCOMPARE(store->writes, 0); QCOMPARE(store->removes, 0);
    }
    void jwtExpiryClearsAssetAccessWithoutAutomaticReconnect() {
        FixtureServer server; auto store = std::make_shared<MemoryStore>();
        server.expiry = QDateTime::currentSecsSinceEpoch() + 3;
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        QSignalSpy connects(&device, &cavo::device::DeviceSession::connectRequested);
        access.setConfiguration(server.origin(), server.origin());
        access.configureAssets(server.origin().toString(), "demo-owner");
        access.login("fixture", "fixture-password"); QTRY_COMPARE(access.listState(), "empty");
        QVERIFY(access.authenticated()); QVERIFY(assets.configured());
        QTRY_COMPARE_WITH_TIMEOUT(access.errorCode(), "login_required", 5000);
        QVERIFY(!access.authenticated()); QVERIFY(!assets.configured()); QVERIFY(access.devices().isEmpty());
        QCOMPARE(connects.size(), 0);
    }
    void deployedUserSseAndPreviouslyClaimedAccessRemainUsable() {
        FixtureServer server; server.sse = true;
        auto store = std::make_shared<MemoryStore>();
        cavo::device::DeviceSession device; cavo::community::AssetService assets;
        DeviceAccess access(&device, &assets, nullptr, store);
        access.setConfiguration(server.origin(), server.origin()); access.login("fixture", "fixture-password");
        QTRY_COMPARE(access.listState(), "empty"); QVERIFY(access.authenticated());
        access.claim("own-first-claim", "01234567"); QTRY_VERIFY(!access.busy()); QVERIFY(access.errorCode().isEmpty());
        server.devices.append(QJsonObject{{"device_id", "own-first-claim"}, {"device_name", "Fixture laser"},
            {"lifecycle", "active"}, {"claim_state", "ready"}, {"provisioning_state", "ready"}, {"presence", "offline"}});
        access.refresh(); QTRY_COMPARE(access.listState(), "ready");
        const auto count = server.requests.size();
        store->writable = false; // Identical cached access must not rewrite the identity.
        access.selectDevice("own-first-claim");
        // Missing fixture SDK prevents transport; this client's valid claim grant needs no second enrollment.
        QCOMPARE(access.errorCode(), "unconfigured"); QCOMPARE(server.requests.size(), count);
        QVERIFY(device.connectionState() != "connected");
    }
};

QTEST_GUILESS_MAIN(DeviceAccessTests)
#include "device_access_tests.moc"
