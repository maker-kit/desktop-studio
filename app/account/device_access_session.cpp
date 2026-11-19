#include "device_access.h"
#include "app/device/device_session.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimeZone>

namespace cavo::account {
namespace {
QString applicationIdentity()
{
    return QCoreApplication::organizationName() + "/" + QCoreApplication::applicationName();
}
QJsonObject call(const QString &method, const QJsonObject &params, int id = 0)
{
    QJsonObject request{{"jsonrpc", "2.0"}, {"method", method}, {"params", params}};
    if (id) request.insert("id", id);
    return request;
}
bool validCandidate(const QJsonObject &saved)
{
    const auto parts = saved.value("token").toString().split('.');
    if (parts.size() != 3) return false;
    const auto header = QJsonDocument::fromJson(QByteArray::fromBase64(parts[0].toLatin1(), QByteArray::Base64UrlEncoding)).object();
    const auto claims = QJsonDocument::fromJson(QByteArray::fromBase64(parts[1].toLatin1(), QByteArray::Base64UrlEncoding)).object();
    return header.value("alg") == "EdDSA" && !saved.value("userId").toString().isEmpty()
        && claims.value("sub") == saved.value("userId") && claims.value("exp").toInteger(-1) > QDateTime::currentSecsSinceEpoch();
}
}

QString DeviceAccess::loginCredentialKey() const
{
    const auto binding = applicationIdentity().toUtf8() + '\n' + m_userMcp.toEncoded() + '\n' + m_iotOrigin.toEncoded();
    return "login-v1-" + QString::fromLatin1(QCryptographicHash::hash(binding, QCryptographicHash::Sha256).toHex());
}

bool DeviceAccess::persistLogin()
{
    const QJsonObject saved{{"version", 1}, {"application", applicationIdentity()}, {"userMcp", m_userMcp.toString()},
        {"iotOrigin", m_iotOrigin.toString()}, {"userId", m_userId}, {"name", m_userName}, {"token", m_token}};
    const auto bytes = QJsonDocument(saved).toJson(QJsonDocument::Compact);
    if (m_store->write(loginCredentialKey(), bytes)) {
        QByteArray stored;
        if (m_store->read(loginCredentialKey(), stored) == CredentialStore::Result::Ready && stored == bytes) return true;
        noteCredentialReadFailure(loginCredentialKey());
    }
    fail("secure_store"); return false;
}

void DeviceAccess::restoreLogin()
{
    if (authenticated() || m_busy || m_restoring || m_userMcp.isEmpty() || m_iotOrigin.isEmpty()) return;
    if (!canChange()) return;
    QByteArray bytes;
    const auto result = m_store->read(loginCredentialKey(), bytes);
    if (result == CredentialStore::Result::Missing || (result == CredentialStore::Result::Ready && bytes.isEmpty())) return;
    if (result == CredentialStore::Result::Error) { m_restoreState = "retry"; noteCredentialReadFailure(loginCredentialKey()); fail("secure_store"); return; }
    restoreSavedLogin(bytes);
}

void DeviceAccess::restoreSavedLogin(const QByteArray &bytes)
{
    if (m_authorizationKey == loginCredentialKey()) m_authorizationKey.clear();
    m_savedLogin = QJsonDocument::fromJson(bytes).object();
    if (m_savedLogin.value("version") != 1 || m_savedLogin.value("application") != applicationIdentity()
        || m_savedLogin.value("userMcp") != m_userMcp.toString() || m_savedLogin.value("iotOrigin") != m_iotOrigin.toString()
        || !validCandidate(m_savedLogin)) {
        m_authorizedLoginRetry = false;
        m_savedLogin = {};
        if (!m_store->remove(loginCredentialKey())) { fail("secure_store"); return; }
        fail("login_required"); return;
    }
    cancelRequest(); m_restoring = true; m_restoreState = "checking"; m_accountUsed = true; applyAssets();
    m_status = QStringLiteral("正在校验已保存的登录状态…");
    post(m_userMcp, call("initialize", {{"protocolVersion", "2025-11-25"}, {"capabilities", QJsonObject{}},
        {"clientInfo", QJsonObject{{"name", "cavo-desktop"}, {"version", "0.1.0"}}}}, 1),
        [this](const QJsonObject &payload) {
        m_mcpVersion = payload.value("result").toObject().value("protocolVersion").toString();
        if (m_mcpVersion.isEmpty()) { fail("invalid_response"); return; }
        post(m_userMcp, call("notifications/initialized", {}), [this](const QJsonObject &) { validateSavedLogin(); }, true);
    }, true);
}

void DeviceAccess::validateSavedLogin()
{
    post(m_userMcp, call("tools/call", {{"name", "account.get_profile"},
        {"arguments", QJsonObject{{"token", m_savedLogin.value("token")}}}}, 4), [this](const QJsonObject &payload) {
        const auto result = payload.value("result").toObject();
        if (result.value("isError").toBool()) {
            QString code = "unavailable";
            for (const auto &entry : result.value("content").toArray())
                if (entry.toObject().value("text") == QStringLiteral("account: 登录状态无效，请重新登录")) code = "login_required";
            fail(code); return;
        }
        const auto profile = result.value("structuredContent").toObject();
        if (profile.value("user_id") != m_savedLogin.value("userId") || profile.value("name").toString().isEmpty()) {
            fail("invalid_response"); return;
        }
        if (!validCandidate(m_savedLogin)) { fail("login_required"); return; }
        const auto parts = m_savedLogin.value("token").toString().split('.');
        const auto claims = QJsonDocument::fromJson(QByteArray::fromBase64(parts[1].toLatin1(), QByteArray::Base64UrlEncoding)).object();
        m_token = m_savedLogin.value("token").toString(); m_userId = profile.value("user_id").toString();
        m_userName = profile.value("name").toString(); m_expiry = QDateTime::fromSecsSinceEpoch(claims.value("exp").toInteger(), QTimeZone::UTC);
        m_savedLogin = {}; m_restoring = false; m_restoreState.clear(); m_error.clear(); m_source = "cloud";
        m_expiryTimer.start();
        m_device->logJobDiagnostic("account_session_restored");
        m_authorizedLoginRetry = false;
        applyAssets(); refresh();
    }, true);
}
}
