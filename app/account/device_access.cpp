#include "device_access.h"
#include "app/community/asset_service.h"
#include "app/device/device_session.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QTimeZone>
#include <QElapsedTimer>
#include <QUuid>

namespace cavo::account {
namespace {
bool validId(const QString &id)
{
    static const QRegularExpression pattern("^[A-Za-z0-9._:-]{1,128}$");
    return pattern.match(id).hasMatch();
}
QString randomToken(int size)
{
    QByteArray bytes(size, Qt::Uninitialized);
    for (auto &byte : bytes) byte = static_cast<char>(QRandomGenerator::system()->generate() & 255);
    return QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}
QString messageFor(const QString &code)
{
    if (code == "invalid_credentials") return QStringLiteral("账号名或密码错误");
    if (code == "name_taken") return QStringLiteral("账号名已存在，请更换账号名或切换到登录");
    if (code == "account_fields_invalid") return QStringLiteral("账号名或密码不能为空");
    if (code == "unauthenticated") return QStringLiteral("登录或认领凭据无效，请核对后重试");
    if (code == "login_required") return QStringLiteral("请登录，登录已过期时需重新登录");
    if (code == "login_validation_required") return QStringLiteral("已保存的登录状态尚未通过服务校验，请重试恢复登录");
    if (code == "credential_missing") return QStringLiteral("未找到原有的钥匙串条目，未创建或替换身份，请检查原条目");
    if (code == "credential_authorization_cancelled") return QStringLiteral("已取消钥匙串授权，原身份保持不变，可再次授权并重试");
    if (code == "forbidden") return QStringLiteral("该设备不属于当前账户或当前操作未获授权");
    if (code == "conflict") return QStringLiteral("设备或客户端身份冲突，请使用原客户端凭据");
    if (code == "expired") return QStringLiteral("设备连接码已过期，请在设备端更新");
    if (code == "rate_limited") return QStringLiteral("认领尝试次数已用尽，请在设备端更新连接码");
    if (code == "not_found") return QStringLiteral("未找到该设备，请核对设备 ID");
    if (code == "secure_store") return QStringLiteral("无法读取、保存或清除系统钥匙串中的账户与设备凭据，请检查钥匙串后重试");
    if (code == "busy") return QStringLiteral("请先完成当前准备或作业，并同步确认设备终态");
    if (code == "untrusted_origin") return QStringLiteral("连接码不属于已配置的可信 Cloud，未发送凭据");
    if (code == "invalid_argument") return QStringLiteral("请核对设备 ID、八位 PIN 或设备连接码");
    if (code == "unconfigured") return QStringLiteral("账户服务未配置，请检查运行配置");
    if (code == "invalid_response") return QStringLiteral("服务返回的数据不完整，未更改设备连接");
    if (code == "lan_pending") return QStringLiteral("已核对局域网地址；此版本尚未开放局域网直连，尚未连接设备");
    if (code == "invalid_lan_address") return QStringLiteral("请输入不含账号或凭据的完整局域网设备地址");
    return QStringLiteral("服务暂不可用，请稍后重试");
}
QJsonObject rpc(const QString &method, const QJsonObject &params, int id = 0)
{
    QJsonObject value{{"jsonrpc", "2.0"}, {"method", method}, {"params", params}};
    if (id) value.insert("id", id);
    return value;
}
QJsonObject decodeMessage(const QByteArray &bytes)
{
    auto document = QJsonDocument::fromJson(bytes);
    if (document.isObject()) return document.object();
    QByteArray data;
    QJsonObject result;
    for (auto line : bytes.split('\n')) {
        if (line.endsWith('\r')) line.chop(1);
        if (line.startsWith("data:")) { data += line.mid(5).trimmed(); data += '\n'; }
        if (line.isEmpty() && !data.isEmpty()) {
            document = QJsonDocument::fromJson(data);
            if (document.isObject() && document.object().contains("id")) result = document.object();
            data.clear();
        }
    }
    return result;
}
}

QUrl originOf(const QUrl &url)
{
    QUrl result;
    result.setScheme(url.scheme().toLower()); result.setHost(url.host().toLower());
    const int port = url.port();
    if (port != (url.scheme() == "https" ? 443 : 80)) result.setPort(port);
    return result;
}

bool trustedEndpoint(const QUrl &url)
{
    return url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty() && !url.hasFragment()
        && !url.hasQuery() && (url.scheme() == "https" || (url.scheme() == "http"
            && (url.host() == "127.0.0.1" || url.host() == "localhost" || url.host() == "::1")));
}

DeviceAccess::DeviceAccess(device::DeviceSession *device, community::AssetService *assets,
                           QObject *parent, std::shared_ptr<CredentialStore> store)
    : QObject(parent), m_device(device), m_assets(assets),
      m_persistentStore(store ? std::move(store) : systemCredentialStore()), m_store(m_persistentStore), m_network(this)
{
    m_demoAvailable = device->configured();
    m_source = m_demoAvailable ? "demo" : "none";
    m_status = QStringLiteral("登录后查看账户设备，或使用已配置的开发连接");
    m_expiryTimer.setInterval(1000);
    connect(&m_expiryTimer, &QTimer::timeout, this, [this] {
        if (!m_token.isEmpty() && !authenticated()) expire();
    });
    connect(device, &device::DeviceSession::stateChanged, this, &DeviceAccess::notifyGuardChanged);
    connect(device, &device::DeviceSession::jobChanged, this, &DeviceAccess::notifyGuardChanged);
    connect(assets, &community::AssetService::accountAuthenticationExpired, this, &DeviceAccess::expire);
}

void DeviceAccess::releaseExpiredConnection()
{
    if (m_source == "cloud" && m_token.isEmpty() && m_device->configured()
        && !m_device->switchingBlocked() && (!m_guard || m_guard())) m_device->clearConfiguration();
}

void DeviceAccess::notifyGuardChanged()
{
    releaseExpiredConnection();
    if (m_source == "cloud" && m_connectionDevice == m_device->deviceId()
        && m_device->connectionState() == "connected") m_connectionFailure.clear();
    emit changed();
}

void DeviceAccess::setConfiguration(const QUrl &userMcp, const QUrl &iotOrigin)
{
    const auto previousUser = m_userMcp;
    const auto previousIot = m_iotOrigin;
    cancelRequest();
    m_restoring = false; m_restoreState.clear(); m_savedLogin = {};
    m_authorizationKey.clear(); m_authorizedLoginRetry = false;
    m_userMcp = trustedEndpoint(userMcp) ? userMcp : QUrl{};
    m_iotOrigin = trustedEndpoint(iotOrigin) && (iotOrigin.path().isEmpty() || iotOrigin.path() == "/")
        ? originOf(iotOrigin) : QUrl{};
    if (previousUser != m_userMcp || previousIot != m_iotOrigin) {
        m_token.clear(); m_userId.clear(); m_userName.clear(); m_identity = {}; m_devices.clear(); m_selected.clear();
        m_connectionDevice.clear(); m_connectionFailure.clear(); m_selecting = false;
        m_expiryTimer.stop(); applyAssets(); releaseExpiredConnection();
    }
    clearClaimLink();
    const auto generation = m_generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (generation == m_generation && !authenticated() && !m_busy) restoreLogin();
    });
}

bool DeviceAccess::canChange() const
{
    return !m_busy && !m_device->switchingBlocked() && (!m_guard || m_guard());
}

bool DeviceAccess::jobChangeBlocked() const
{
    return m_device->jobSwitchingBlocked() || (m_guard && !m_guard());
}

bool DeviceAccess::connectionBusy() const
{
    return m_selecting || (m_source == "cloud" && m_connectionDevice == m_device->deviceId()
        && (m_device->connectionState() == "connecting" || m_device->connectionState() == "recovering"));
}

bool DeviceAccess::connectionFailed() const
{
    return !m_connectionFailure.isEmpty() || (!m_selecting && m_source == "cloud"
        && m_connectionDevice == m_device->deviceId() && m_device->connectionState() == "error");
}

QString DeviceAccess::connectionStatus() const
{
    if (!m_connectionFailure.isEmpty()) return m_connectionFailure;
    if (m_selecting) return QStringLiteral("正在取得本客户端设备授权…");
    if (m_source != "cloud" || m_connectionDevice != m_device->deviceId()) return {};
    if (m_device->connectionState() == "connected") return QStringLiteral("已连接 · ") + m_device->statusLabel();
    if (m_device->connectionState() == "recovering") return QStringLiteral("同步中 · ") + m_device->statusLabel();
    if (m_device->connectionState() == "connecting") return QStringLiteral("连接中 · ") + m_device->statusLabel();
    return m_device->statusLabel();
}

bool DeviceAccess::showAccountStatus() const
{
    if (!connectionFailed() || m_status != connectionStatus()) return true;
    for (const auto &row : m_devices)
        if (row.toMap().value("device_id").toString() == m_connectionDevice) return false;
    return true;
}

QString DeviceAccess::lanStatus() const
{
    return QStringLiteral("附近设备与账户设备独立；此版本尚未开放局域网发现与直连，无需为局域网设备登录云账户");
}

void DeviceAccess::configureAssets(const QString &url, const QString &demoOwner)
{
    m_assetUrl = url; m_demoOwner = demoOwner; applyAssets();
}

void DeviceAccess::applyAssets()
{
    if (m_source == "demo" || !m_accountUsed) m_assets->setConfiguration(m_assetUrl, m_demoOwner);
    else m_assets->setAccountConfiguration(m_iotOrigin.toString(), authenticated() ? m_token : QString{});
}

void DeviceAccess::cancelRequest()
{
    ++m_generation;
    if (m_reply) m_reply->abort();
    m_reply.clear(); m_busy = false;
    m_mcpSession.clear(); m_mcpVersion.clear();
}

void DeviceAccess::fail(const QString &code)
{
    if (code == "secure_store") m_device->logJobDiagnostic("credential_store_failed", m_store->diagnostic());
    m_device->logJobDiagnostic("account_operation_failed", {{"failure_code", code}});
    m_error = code; m_status = messageFor(code);
    if (code == "secure_store") {
        const auto diagnostic = m_store->diagnostic();
        const auto operation = diagnostic.value("store_operation").toString();
        if (diagnostic.value("credential_kind") == "device_identity") {
            const auto status = diagnostic.value("os_status").toInt();
            m_status = operation == "read"
                ? (status == -25293 || status == -25308 || status == -128
                    ? QStringLiteral("系统钥匙串未授权当前应用读取本机设备身份；点击“授权并重试”后确认系统提示，无需重新认领")
                    : QStringLiteral("无法读取本机设备身份，请检查系统钥匙串后重试；不会重新生成身份或认领设备"))
                : QStringLiteral("设备授权尚未保存到本机钥匙串，请检查钥匙串后重试连接；无需重新认领设备");
        }
        else if (diagnostic.value("credential_kind") == "login")
            m_status = operation == "delete" ? QStringLiteral("无法从钥匙串清除登录态，尚未退出，请检查后重试")
                : operation == "read" ? QStringLiteral("无法读取钥匙串中的登录态，可点击“授权并重试”确认系统提示")
                : QStringLiteral("本次登录已成功，但登录态无法保存，重启后仍需登录；请检查系统钥匙串");
    }
    if (m_restoring) {
        m_authorizedLoginRetry = false;
        m_restoring = false;
        if (code == "login_required") {
            if (!m_store->remove(loginCredentialKey())) {
                m_error = "secure_store";
                m_status = QStringLiteral("登录已失效，但钥匙串中的旧登录项未能清除；请检查访问权限后重试");
                m_device->logJobDiagnostic("credential_store_failed", m_store->diagnostic());
            }
            m_savedLogin = {}; m_restoreState.clear();
        } else {
            m_restoreState = "retry";
            if (code == "unavailable") m_status = QStringLiteral("暂时无法校验已保存的登录状态，请重试；登录凭据已保留");
        }
    }
    if (m_selecting) { m_connectionFailure = m_status; m_selecting = false; }
    emit changed();
}

void DeviceAccess::post(const QUrl &url, const QJsonObject &body, Reply done, bool mcp)
{
    if (!trustedEndpoint(url)) { fail("unconfigured"); return; }
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Accept", mcp ? "application/json, text/event-stream" : "application/json");
    request.setRawHeader("Cache-Control", "no-store");
    request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    const auto correlation = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString operation = "account_request";
    if (mcp) {
        if (body.value("method") == "initialize") operation = "account_initialize";
        else if (body.value("method") == "notifications/initialized") operation = "account_initialized";
        else if (body.value("params").toObject().value("name") == "account.login") operation = "account_login";
        else if (body.value("params").toObject().value("name") == "account.register") operation = "account_register";
    } else if (url.path() == "/v1/device-list") operation = "account_device_list";
    else if (url.path() == "/v1/device-claims") operation = "account_claim";
    else if (url.path() == "/v1/device-app-enrollments") operation = "account_enrollment";
    if (mcp && body.value("params").toObject().value("name") == "account.get_profile") operation = "account_session_validate";
    QJsonObject diagnostic{{"correlation_id", correlation}, {"operation", operation}, {"timeout_ms", 15000},
        {"device_id", body.value("device_id")}};
    request.setRawHeader("X-Request-Id", correlation.toUtf8());
    QElapsedTimer timer; timer.start();
    m_device->logJobDiagnostic("account_request_sent", diagnostic);
    if (mcp && !m_mcpSession.isEmpty()) request.setRawHeader("Mcp-Session-Id", m_mcpSession.toUtf8());
    if (mcp && !m_mcpVersion.isEmpty()) request.setRawHeader("MCP-Protocol-Version", m_mcpVersion.toUtf8());
    auto *reply = m_network.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    m_reply = reply; m_busy = true; m_error.clear(); emit changed();
    connect(reply, &QNetworkReply::readyRead, this, [reply] {
        if (reply->bytesAvailable() > 1024 * 1024) { reply->setProperty("oversized", true); reply->abort(); }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation = m_generation, done = std::move(done), mcp, body, timer, diagnostic]() mutable {
        reply->deleteLater();
        diagnostic.insert("elapsed_ms", timer.elapsed());
        diagnostic.insert("http_status", reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt());
        if (generation != m_generation) { m_device->logJobDiagnostic("account_request_cancelled", diagnostic); return; }
        if (reply->error() != QNetworkReply::NoError) diagnostic.insert("failure_code",
            reply->error() == QNetworkReply::TimeoutError ? "timeout" : "unavailable");
        m_device->logJobDiagnostic("account_response_received", diagnostic);
        m_reply.clear(); m_busy = false;
        const auto bytes = reply->readAll();
        const auto http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto payload = decodeMessage(bytes);
        if (reply->property("oversized").toBool() || bytes.size() > 1024 * 1024) { fail("invalid_response"); return; }
        if (http != 200 && !(mcp && !body.contains("id") && http == 202)) {
            if (m_restoring) { fail("unavailable"); return; }
            const auto code = payload.value("code").toString();
            static const QStringList allowed{"invalid_argument", "unauthenticated", "forbidden", "not_found", "conflict", "expired", "rate_limited"};
            if (http == 401 && body.contains("token") && reply->url().path() != "/v1/device-claims" && authenticated()) { expire(); return; }
            fail(allowed.contains(code) ? code : "unavailable");
            if (body.contains("token") && !body.contains("device_id")) m_listState = "error";
            emit changed(); return;
        }
        if (reply->error() != QNetworkReply::NoError) { if (m_listState == "loading") m_listState = "error"; fail("unavailable"); return; }
        if (mcp) {
            const auto session = QString::fromUtf8(reply->rawHeader("Mcp-Session-Id"));
            if (!session.isEmpty()) m_mcpSession = session;
        }
        if (body.contains("id") && payload.value("id") != body.value("id")) { fail("invalid_response"); return; }
        if (payload.contains("error")) { fail("unavailable"); return; }
        if (bytes.isEmpty() && !(mcp && !body.contains("id"))) { fail("invalid_response"); return; }
        done(payload); emit changed();
    });
}

void DeviceAccess::login(const QString &name, const QString &password)
{
    beginAuthentication(name, password, false);
}

void DeviceAccess::registerAccount(const QString &name, const QString &password)
{
    beginAuthentication(name, password, true);
}

void DeviceAccess::beginAuthentication(const QString &name, const QString &password, bool registering)
{
    if (!canChange()) { fail("busy"); return; }
    if (name.trimmed().isEmpty() || password.trimmed().isEmpty()) { fail("account_fields_invalid"); return; }
    if (m_userMcp.isEmpty() || m_iotOrigin.isEmpty()) { fail("unconfigured"); return; }
    if (!m_device->clearConfiguration()) { fail("busy"); return; }
    cancelRequest(); m_token.clear(); m_identity = {}; m_devices.clear(); m_selected.clear();
    m_authorizationKey.clear(); m_authorizedLoginRetry = false;
    m_restoreState.clear(); m_savedLogin = {}; m_restoring = false;
    m_connectionDevice.clear(); m_connectionFailure.clear(); m_selecting = false;
    m_source = "none"; m_accountUsed = true; m_listState = "idle"; applyAssets();
    m_status = registering ? QStringLiteral("正在注册账户") : QStringLiteral("正在登录");
    post(m_userMcp, rpc("initialize", {{"protocolVersion", "2025-11-25"}, {"capabilities", QJsonObject{}},
        {"clientInfo", QJsonObject{{"name", "cavo-desktop"}, {"version", "0.1.0"}}}}, 1),
        [this, name, password, registering](const QJsonObject &payload) {
        m_mcpVersion = payload.value("result").toObject().value("protocolVersion").toString();
        if (m_mcpVersion.isEmpty()) { fail("invalid_response"); return; }
        post(m_userMcp, rpc("notifications/initialized", {}), [this, name, password, registering](const QJsonObject &) {
            if (registering) registerCall(name, password);
            else loginCall(name, password, m_mcpSession, m_mcpVersion);
        }, true);
    }, true);
}

void DeviceAccess::registerCall(const QString &name, const QString &password)
{
    post(m_userMcp, rpc("tools/call", {{"name", "account.register"},
        {"arguments", QJsonObject{{"name", name}, {"password", password}}}}, 3),
        [this, name, password](const QJsonObject &payload) {
        const auto result = payload.value("result").toObject();
        if (result.value("isError").toBool()) {
            // Match only the existing User service's fixed public errors; never display/log remote text.
            QString code = "unavailable";
            for (const auto &entry : result.value("content").toArray()) {
                const auto text = entry.toObject().value("text").toString();
                if (text == QStringLiteral("account: 账号名已存在")) code = "name_taken";
                else if (text == QStringLiteral("account: 账号名或密码不能为空")) code = "account_fields_invalid";
            }
            fail(code); return;
        }
        if (!validId(result.value("structuredContent").toObject().value("user_id").toString())) {
            fail("invalid_response"); return;
        }
        m_device->logJobDiagnostic("account_registration_accepted");
        m_status = QStringLiteral("注册成功，正在登录");
        loginCall(name, password, m_mcpSession, m_mcpVersion);
    }, true);
}

void DeviceAccess::loginCall(const QString &name, const QString &password, const QString &, const QString &)
{
    post(m_userMcp, rpc("tools/call", {{"name", "account.login"},
        {"arguments", QJsonObject{{"name", name}, {"password", password}}}}, 2),
        [this, name](const QJsonObject &payload) {
        const auto result = payload.value("result").toObject();
        if (result.value("isError").toBool()) {
            QString code = "unavailable";
            for (const auto &entry : result.value("content").toArray())
                if (entry.toObject().value("text") == QStringLiteral("account: 账号名或密码错误")) code = "invalid_credentials";
            fail(code); return;
        }
        const auto value = result.value("structuredContent").toObject();
        const auto token = value.value("token").toString();
        const auto parts = token.split('.');
        if (parts.size() != 3) { fail("invalid_response"); return; }
        const auto header = QJsonDocument::fromJson(QByteArray::fromBase64(parts[0].toLatin1(), QByteArray::Base64UrlEncoding)).object();
        const auto claims = QJsonDocument::fromJson(QByteArray::fromBase64(parts[1].toLatin1(), QByteArray::Base64UrlEncoding)).object();
        const auto user = value.value("user_id").toString();
        const auto exp = claims.value("exp").toInteger(-1);
        const auto expiresAt = QDateTime::fromSecsSinceEpoch(exp, QTimeZone::UTC);
        const auto now = QDateTime::currentSecsSinceEpoch();
        if (!validId(user) || header.value("alg") != "EdDSA" || claims.value("sub") != user
            || exp <= now || !expiresAt.isValid()) {
            fail("invalid_response"); return;
        }
        // The service authenticates the JWT; decoding here only validates response binding and local expiry.
        m_token = token; m_userId = user; m_userName = name; m_expiry = expiresAt;
        m_device->logJobDiagnostic("account_login_accepted");
        m_source = "cloud"; m_expiryTimer.start();
        const bool saved = persistLogin();
        applyAssets();
        if (saved) m_status = QStringLiteral("已登录，正在读取账户设备");
        refresh();
    }, true);
}

void DeviceAccess::expire()
{
    const bool cleared = m_store->remove(loginCredentialKey());
    m_restoreState.clear(); m_savedLogin = {}; m_restoring = false;
    m_authorizationKey.clear(); m_authorizedLoginRetry = false;
    cancelRequest(); m_expiryTimer.stop(); m_token.clear(); m_devices.clear(); m_listState = "idle";
    clearClaimLink(); applyAssets();
    if (!m_device->switchingBlocked() && (!m_guard || m_guard())) m_device->clearConfiguration();
    if (cleared) fail("login_required");
    else {
        fail("secure_store");
        m_status = QStringLiteral("登录已失效，但钥匙串中的旧登录项未能清除；请检查访问权限后重试");
        emit changed();
    }
}

bool DeviceAccess::checkSession()
{
    if (authenticated()) return true;
    if (!m_restoreState.isEmpty()) { fail("login_validation_required"); return false; }
    expire(); return false;
}

void DeviceAccess::logout()
{
    if (!canChange()) { fail("busy"); return; }
    if (!m_store->remove(loginCredentialKey())) { fail("secure_store"); return; }
    cancelRequest(); m_device->clearConfiguration(); m_expiryTimer.stop();
    m_token.clear(); m_userId.clear(); m_userName.clear(); m_selected.clear(); m_devices.clear(); m_identity = {};
    m_source = "none"; m_listState = "idle"; clearClaimLink(); applyAssets();
    m_connectionDevice.clear(); m_connectionFailure.clear(); m_selecting = false;
    m_restoreState.clear(); m_savedLogin = {}; m_restoring = false;
    m_authorizationKey.clear(); m_authorizedLoginRetry = false;
    if (m_sessionOnly) { m_store = m_persistentStore; m_sessionOnly = false; }
    m_error.clear(); m_status = QStringLiteral("已退出，设备作业不会因退出登录而自动停止"); emit changed();
}

void DeviceAccess::continueDemoSession()
{
    if (m_sessionOnly) return;
    if (!canChange() || !m_device->clearConfiguration()) { fail("busy"); return; }
    cancelRequest();
    // This explicit choice replaces only this process's store and client identity.
    // The durable store is never read, written or removed by this session.
    m_store = sessionCredentialStore(); m_sessionOnly = true;
    m_identity = {}; m_selected.clear(); m_devices.clear(); m_listState = "idle";
    m_authorizationKey.clear(); m_authorizedLoginRetry = false;
    m_restoreState.clear(); m_savedLogin = {}; m_restoring = false;
    m_connectionDevice.clear(); m_connectionFailure.clear(); m_selecting = false;
    m_accountUsed = true; m_source = "cloud"; m_error.clear(); clearClaimLink();
    if (authenticated()) {
        persistLogin();
        applyAssets(); refresh();
    } else {
        m_token.clear(); m_userId.clear(); m_userName.clear(); m_expiryTimer.stop();
        applyAssets();
        m_status = QStringLiteral("本次演示，退出后不保存登录；请登录后选择已绑定设备"); emit changed();
    }
}

QString DeviceAccess::credentialKey() const
{
    return QString::fromLatin1(QCryptographicHash::hash(m_iotOrigin.toEncoded() + '\n' + m_userId.toUtf8(), QCryptographicHash::Sha256).toHex());
}

bool DeviceAccess::ensureIdentity()
{
    if (!m_identity.isEmpty()) return true;
    QByteArray bytes;
    const auto found = m_store->read(credentialKey(), bytes);
    if (found == CredentialStore::Result::Error) { m_requiredIdentityKey = credentialKey(); noteCredentialReadFailure(credentialKey()); fail("secure_store"); return false; }
    if (found == CredentialStore::Result::Ready) {
        m_requiredIdentityKey = credentialKey();
        if (!acceptStoredIdentity(bytes)) return false;
        if (m_authorizationKey == credentialKey()) m_authorizationKey.clear();
        return true;
    }
    if (!m_sessionOnly && m_requiredIdentityKey == credentialKey()) { fail("credential_missing"); return false; }
    m_identity = {{"app_id", "desktop-" + randomToken(16)}, {"app_secret", randomToken(32)}};
    if (!saveIdentity()) { m_identity = {}; return false; }
    return true;
}

bool DeviceAccess::acceptStoredIdentity(const QByteArray &bytes)
{
    const auto value = QJsonDocument::fromJson(bytes).object();
    const auto secret = value.value("app_secret").toString();
    static const QRegularExpression pattern("^[A-Za-z0-9_-]{43}$");
    if (!validId(value.value("app_id").toString()) || !pattern.match(secret).hasMatch()
        || QByteArray::fromBase64(secret.toLatin1(), QByteArray::Base64UrlEncoding).size() != 32) {
        fail("secure_store"); return false;
    }
    m_identity = value; return true;
}

void DeviceAccess::noteCredentialReadFailure(const QString &key)
{
    const auto diagnostic = m_store->diagnostic();
    const auto status = diagnostic.value("os_status").toInt();
    if (diagnostic.value("store_operation") == "read" && (status == -25293 || status == -25308 || status == -128))
        m_authorizationKey = key;
}

void DeviceAccess::authorizeCredentialsAndRetry()
{
    if (!credentialAuthorizationNeeded() || !canChange()) return;
    const auto key = m_authorizationKey;
    const auto generation = m_generation;
    m_busy = true; m_status = QStringLiteral("请在系统钥匙串提示中授权，完成后将重试原连接…"); emit changed();
    QByteArray bytes;
    const auto result = m_store->readWithUserConsent(key, bytes);
    if (generation != m_generation) return;
    m_busy = false;
    if (!canChange()) { fail("busy"); return; }
    if (result != CredentialStore::Result::Ready) {
        if (result == CredentialStore::Result::Missing) fail("credential_missing");
        else fail(m_store->diagnostic().value("os_status") == -128 ? "credential_authorization_cancelled" : "secure_store");
        if (!m_connectionDevice.isEmpty()) m_connectionFailure = m_status;
        emit changed(); return;
    }
    if (key == loginCredentialKey()) {
        m_authorizationKey.clear(); m_authorizedLoginRetry = true; m_error.clear();
        restoreSavedLogin(bytes); return;
    }
    if (key != credentialKey() || !authenticated()) { fail("login_required"); return; }
    if (!acceptStoredIdentity(bytes)) return;
    m_authorizationKey.clear(); m_error.clear(); m_connectionFailure.clear();
    m_selected = m_identity.value("selectedDevice").toString();
    applyAssets();
    refreshDevices(false, m_connectionDevice.isEmpty() ? m_selected : m_connectionDevice);
}

bool DeviceAccess::saveIdentity()
{
    if (m_store->write(credentialKey(), QJsonDocument(m_identity).toJson(QJsonDocument::Compact))) return true;
    fail("secure_store"); return false;
}

void DeviceAccess::refresh()
{
    refreshDevices(false);
}

void DeviceAccess::refreshDevices(bool afterClaim, const QString &authorizedDevice)
{
    if (m_busy || !checkSession()) return;
    const auto credentialFailure = m_error == "secure_store" ? m_status : QString{};
    m_listState = "loading"; m_status = QStringLiteral("正在读取账户设备");
    QUrl url(m_iotOrigin); url.setPath("/v1/device-list");
    post(url, {{"token", m_token}}, [this, afterClaim, authorizedDevice, credentialFailure](const QJsonObject &payload) {
        const auto rows = payload.value("devices");
        if (!rows.isArray()) { m_listState = "error"; fail("invalid_response"); return; }
        QVariantList devices;
        for (const auto &row : rows.toArray()) {
            const auto value = row.toObject();
            if (!validId(value.value("device_id").toString()) || !value.value("device_name").isString()
                || !value.value("presence").isString() || !value.value("claim_state").isString()
                || !value.value("provisioning_state").isString() || !value.value("lifecycle").isString()) {
                m_listState = "error"; fail("invalid_response"); return;
            }
            // Keep account metadata only; job progress remains authoritative in DeviceSession.
            QVariantMap view;
            for (const auto *key : {"device_id", "device_name", "lifecycle", "claim_state", "provisioning_state", "presence", "last_seen"})
                view.insert(key, value.value(key).toVariant());
            devices.append(view);
        }
        m_devices = devices; m_listState = devices.isEmpty() ? "empty" : "ready";
        m_status = afterClaim ? QStringLiteral("认领成功，请在我的设备列表选择连接")
            : devices.isEmpty() ? QStringLiteral("该账户尚无设备") : QStringLiteral("账户设备已更新，请选择设备连接");
        m_error.clear();
        if (!credentialFailure.isEmpty()) { m_error = "secure_store"; m_status = credentialFailure; }
        if (!authorizedDevice.isEmpty()) selectDevice(authorizedDevice);
    });
}

void DeviceAccess::claim(const QString &deviceId, const QString &pin)
{
    if (!canChange()) { fail("busy"); return; }
    if (!checkSession() || !ensureIdentity()) return;
    static const QRegularExpression digits("^[0-9]{8}$");
    const auto id = deviceId.trimmed();
    const bool useToken = !m_claimToken.isEmpty() && id == m_claimDeviceId && pin.isEmpty();
    if (!validId(id) || (!useToken && !digits.match(pin).hasMatch())) { fail("invalid_argument"); return; }
    if (useToken && QDateTime::currentDateTimeUtc() >= m_claimExpiry) { clearClaimLink(); fail("expired"); return; }
    QJsonObject body{{"token", m_token}, {"device_id", id}, {"app_id", m_identity.value("app_id")},
                     {"app_secret", m_identity.value("app_secret")}};
    body.insert(useToken ? "claim_token" : "pin", useToken ? m_claimToken : pin);
    clearClaimLink();
    QUrl url(m_iotOrigin); url.setPath("/v1/device-claims");
    m_status = QStringLiteral("正在认领设备");
    post(url, body, [this, id](const QJsonObject &result) {
        acceptAccess(result, id, false);
        if (m_error.isEmpty()) { emit claimSucceeded(id); refreshDevices(true); }
    });
}

void DeviceAccess::selectDevice(const QString &deviceId)
{
    // Re-selecting an established or in-flight connection must not tear down its worker.
    if (deviceId == m_connectionDevice && connectionBusy()) return;
    if (authenticated() && m_source == "cloud" && m_selected == deviceId
        && m_device->deviceId() == deviceId && m_device->connectionState() == "connected") return;
    if (!canChange()) { fail("busy"); return; }
    m_connectionDevice = deviceId; m_connectionFailure.clear(); m_selecting = true;
    if (!checkSession() || !ensureIdentity()) return;
    bool allowed = false;
    for (const auto &row : m_devices) {
        const auto value = row.toMap();
        if (value.value("device_id").toString() == deviceId && value.value("lifecycle") == "active"
            && value.value("claim_state") == "ready" && value.value("provisioning_state") == "ready") allowed = true;
    }
    if (!allowed) { fail("forbidden"); return; }
    const auto cachedBroker = m_identity.value("access").toObject().value(deviceId).toObject();
    if (!cachedBroker.isEmpty()) {
        acceptAccess({{"device_id", deviceId}, {"claim_state", "ready"}, {"broker", cachedBroker}}, deviceId, true);
        return;
    }
    QUrl url(m_iotOrigin); url.setPath("/v1/device-app-enrollments");
    m_status = QStringLiteral("正在取得本客户端设备授权");
    post(url, {{"token", m_token}, {"device_id", deviceId}, {"app_id", m_identity.value("app_id")},
               {"app_secret", m_identity.value("app_secret")}},
        [this, deviceId](const QJsonObject &result) { acceptAccess(result, deviceId, true); });
}

void DeviceAccess::acceptAccess(const QJsonObject &result, const QString &expectedDevice, bool connect)
{
    if (!checkSession() || m_device->switchingBlocked() || (m_guard && !m_guard())) { fail("busy"); return; }
    const auto broker = result.value("broker").toObject();
    const auto appId = m_identity.value("app_id").toString();
    const QUrl endpoint(broker.value("endpoint").toString(), QUrl::StrictMode);
    const bool validBroker = endpoint.isValid() && !endpoint.host().isEmpty() && endpoint.userInfo().isEmpty()
        && !endpoint.hasQuery() && !endpoint.hasFragment() && (endpoint.path().isEmpty() || endpoint.path() == "/")
        && (endpoint.scheme() == "mqtts" || (endpoint.scheme() == "mqtt" && m_iotOrigin.scheme() == "http"
            && (endpoint.host() == "localhost" || endpoint.host() == "127.0.0.1" || endpoint.host() == "::1")))
        && endpoint.port(endpoint.scheme() == "mqtts" ? 8883 : 1883) > 0;
    if (result.value("device_id") != expectedDevice || result.value("claim_state") != "ready"
        || !validBroker || broker.value("username") != "app:" + appId
        || broker.value("publish_topic") != "app/" + appId + "/send"
        || broker.value("subscribe_topic") != "app/" + appId + "/recv") { fail("invalid_response"); return; }
    const auto previous = m_identity;
    m_identity.insert("selectedDevice", expectedDevice);
    auto access = m_identity.value("access").toObject();
    access.insert(expectedDevice, broker); m_identity.insert("access", access);
    if (m_identity != previous && !saveIdentity()) { m_identity = previous; return; }
    m_selected = expectedDevice; m_source = "cloud"; m_error.clear();
    m_device->logJobDiagnostic(connect ? "account_access_accepted" : "account_claim_accepted", {{"device_id", expectedDevice}});
    if (connect) {
        const QJsonObject config{{"app_id", appId}, {"broker", QJsonObject{{"host", endpoint.host()},
            {"port", endpoint.port(endpoint.scheme() == "mqtts" ? 8883 : 1883)},
            {"tls", endpoint.scheme() == "mqtts"}, {"password", m_identity.value("app_secret")}, {"connect_timeout_ms", 5000}}}};
        if (!m_device->configureAccount(config, expectedDevice)) { fail("unconfigured"); return; }
        applyAssets(); m_device->connectDevice();
        m_status = QStringLiteral("授权已就绪，等待设备作业与位置快照");
    } else m_status = QStringLiteral("认领成功，请在账户列表选择连接");
    if (connect) m_selecting = false;
    emit changed();
}

void DeviceAccess::useDemo()
{
    if (!canChange()) { fail("busy"); return; }
    if (!m_demoAvailable || !m_device->configureDemo()) { fail("unconfigured"); return; }
    cancelRequest(); m_source = "demo"; m_selected.clear(); clearClaimLink(); applyAssets();
    m_error.clear(); m_status = QStringLiteral("开发预配连接 App B → A；不属于当前账户设备资产"); emit changed();
}

bool DeviceAccess::parseClaimLink(const QString &text)
{
    clearClaimLink();
    if (text.size() > 4096) { fail("invalid_argument"); return false; }
    const QUrl url(text.trimmed(), QUrl::StrictMode);
    const QUrlQuery query(url);
    const auto items = query.queryItems(QUrl::FullyDecoded);
    const QStringList keys{"cloud", "device_id", "claim_token", "expires_at"};
    QStringList observed;
    for (const auto &item : items) observed.append(item.first);
    observed.sort(); auto sorted = keys; sorted.sort();
    if (!url.isValid() || url.scheme() != "cavo" || url.host() != "device-claim" || url.path() != "/v1"
        || !url.userInfo().isEmpty() || url.port() != -1 || url.hasFragment() || observed != sorted) { fail("invalid_argument"); return false; }
    const QUrl cloud(query.queryItemValue("cloud", QUrl::FullyDecoded), QUrl::StrictMode);
    if (!trustedEndpoint(cloud) || (!cloud.path().isEmpty() && cloud.path() != "/")
        || originOf(cloud) != m_iotOrigin || m_iotOrigin.isEmpty()) { fail("untrusted_origin"); return false; }
    const auto id = query.queryItemValue("device_id", QUrl::FullyDecoded);
    const auto token = query.queryItemValue("claim_token", QUrl::FullyDecoded);
    const auto expiryText = query.queryItemValue("expires_at", QUrl::FullyDecoded);
    const auto expiry = QDateTime::fromString(expiryText, Qt::ISODateWithMs);
    static const QRegularExpression tokenPattern("^[A-Za-z0-9_-]{22}$");
    static const QRegularExpression zonePattern("(?:Z|[+-][0-9]{2}:[0-9]{2})$");
    if (!validId(id) || !tokenPattern.match(token).hasMatch() || !expiry.isValid()
        || !zonePattern.match(expiryText).hasMatch()) { fail("invalid_argument"); return false; }
    if (expiry <= QDateTime::currentDateTimeUtc()) { fail("expired"); return false; }
    m_claimDeviceId = id; m_claimToken = token; m_claimExpiry = expiry;
    m_error.clear(); m_status = QStringLiteral("连接码已解析，请核对设备 ID 并确认认领"); emit changed(); return true;
}

void DeviceAccess::clearClaimLink()
{
    m_claimToken.clear(); m_claimDeviceId.clear(); m_claimExpiry = {}; emit changed();
}

bool DeviceAccess::inspectLanAddress(const QString &address)
{
    const QUrl value(address.trimmed(), QUrl::StrictMode);
    if (!value.isValid() || value.host().isEmpty() || !value.userInfo().isEmpty()
        || value.hasQuery() || value.hasFragment()) { fail("invalid_lan_address"); return false; }
    fail("lan_pending"); return true;
}

}
