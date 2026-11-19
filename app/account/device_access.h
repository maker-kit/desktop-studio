#pragma once

#include "credential_store.h"
#include <QDateTime>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <functional>

class QNetworkReply;
namespace cavo::device { class DeviceSession; }
namespace cavo::community { class AssetService; }

namespace cavo::account {

class DeviceAccess final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool authenticated READ authenticated NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool canChange READ canChange NOTIFY changed)
    Q_PROPERTY(bool jobChangeBlocked READ jobChangeBlocked NOTIFY changed)
    Q_PROPERTY(QString connectionDeviceId READ connectionDeviceId NOTIFY changed)
    Q_PROPERTY(QString connectionStatus READ connectionStatus NOTIFY changed)
    Q_PROPERTY(bool connectionBusy READ connectionBusy NOTIFY changed)
    Q_PROPERTY(bool connectionFailed READ connectionFailed NOTIFY changed)
    Q_PROPERTY(QString sessionRestoreState READ sessionRestoreState NOTIFY changed)
    Q_PROPERTY(bool credentialAuthorizationNeeded READ credentialAuthorizationNeeded NOTIFY changed)
    Q_PROPERTY(bool sessionOnly READ sessionOnly NOTIFY changed)
    Q_PROPERTY(QString userName READ userName NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool showAccountStatus READ showAccountStatus NOTIFY changed)
    Q_PROPERTY(QString errorCode READ errorCode NOTIFY changed)
    Q_PROPERTY(QString listState READ listState NOTIFY changed)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)
    Q_PROPERTY(QString selectedDeviceId READ selectedDeviceId NOTIFY changed)
    Q_PROPERTY(QString source READ source NOTIFY changed)
    Q_PROPERTY(bool demoAvailable READ demoAvailable CONSTANT)
    Q_PROPERTY(QString claimDeviceId READ claimDeviceId NOTIFY changed)
    Q_PROPERTY(bool hasClaimToken READ hasClaimToken NOTIFY changed)
    Q_PROPERTY(QString lanStatus READ lanStatus CONSTANT)

public:
    DeviceAccess(device::DeviceSession *device, community::AssetService *assets,
                 QObject *parent = nullptr, std::shared_ptr<CredentialStore> store = {});
    void setConfiguration(const QUrl &userMcp, const QUrl &iotOrigin);
    void setChangeGuard(std::function<bool()> guard) { m_guard = std::move(guard); }
    void notifyGuardChanged();
    void configureAssets(const QString &url, const QString &demoOwner);
    bool authenticated() const { return !m_token.isEmpty() && QDateTime::currentDateTimeUtc() < m_expiry; }
    bool busy() const { return m_busy; }
    bool canChange() const;
    bool jobChangeBlocked() const;
    QString connectionDeviceId() const { return m_connectionDevice; }
    QString connectionStatus() const;
    bool connectionBusy() const;
    bool connectionFailed() const;
    QString sessionRestoreState() const { return m_restoreState; }
    bool credentialAuthorizationNeeded() const { return !m_authorizationKey.isEmpty(); }
    bool sessionOnly() const { return m_sessionOnly; }
    QString userName() const { return m_userName; }
    QString status() const { return m_status; }
    bool showAccountStatus() const;
    QString errorCode() const { return m_error; }
    QString listState() const { return m_listState; }
    QVariantList devices() const { return m_devices; }
    QString selectedDeviceId() const { return m_selected; }
    QString source() const { return m_source; }
    bool demoAvailable() const { return m_demoAvailable; }
    QString claimDeviceId() const { return m_claimDeviceId; }
    bool hasClaimToken() const { return !m_claimToken.isEmpty(); }
    QString lanStatus() const;
    Q_INVOKABLE void login(const QString &name, const QString &password);
    Q_INVOKABLE void registerAccount(const QString &name, const QString &password);
    Q_INVOKABLE void logout();
    Q_INVOKABLE void restoreLogin();
    Q_INVOKABLE void authorizeCredentialsAndRetry();
    Q_INVOKABLE void continueDemoSession();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void claim(const QString &deviceId, const QString &pin);
    Q_INVOKABLE void selectDevice(const QString &deviceId);
    Q_INVOKABLE void useDemo();
    Q_INVOKABLE bool parseClaimLink(const QString &text);
    Q_INVOKABLE void clearClaimLink();
    Q_INVOKABLE bool inspectLanAddress(const QString &address);

signals:
    void changed();
    void claimSucceeded(const QString &deviceId);

private:
    using Reply = std::function<void(const QJsonObject &)>;
    void post(const QUrl &url, const QJsonObject &body, Reply done, bool mcp = false);
    void loginCall(const QString &name, const QString &password, const QString &session, const QString &version);
    void beginAuthentication(const QString &name, const QString &password, bool registering);
    void registerCall(const QString &name, const QString &password);
    void fail(const QString &code);
    void expire();
    void cancelRequest();
    bool ensureIdentity();
    bool acceptStoredIdentity(const QByteArray &bytes);
    void noteCredentialReadFailure(const QString &key);
    bool saveIdentity();
    bool checkSession();
    void refreshDevices(bool afterClaim, const QString &authorizedDevice = {});
    QString loginCredentialKey() const;
    bool persistLogin();
    void validateSavedLogin();
    void restoreSavedLogin(const QByteArray &bytes);
    void acceptAccess(const QJsonObject &result, const QString &expectedDevice, bool connect);
    void applyAssets();
    void releaseExpiredConnection();
    QString credentialKey() const;

    device::DeviceSession *m_device;
    community::AssetService *m_assets;
    std::shared_ptr<CredentialStore> m_persistentStore, m_store;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    std::function<bool()> m_guard;
    QTimer m_expiryTimer;
    QUrl m_userMcp, m_iotOrigin;
    QString m_mcpSession, m_mcpVersion;
    QString m_token, m_userId, m_userName, m_selected;
    QString m_assetUrl, m_demoOwner;
    QString m_status, m_error, m_listState = "idle", m_source;
    QString m_connectionDevice, m_connectionFailure;
    bool m_selecting = false;
    bool m_restoring = false;
    QString m_restoreState;
    QJsonObject m_savedLogin;
    QString m_authorizationKey, m_requiredIdentityKey;
    bool m_authorizedLoginRetry = false;
    bool m_sessionOnly = false;
    QString m_claimDeviceId, m_claimToken;
    QDateTime m_claimExpiry, m_expiry;
    QJsonObject m_identity;
    QVariantList m_devices;
    quint64 m_generation = 0;
    bool m_busy = false, m_demoAvailable = false, m_accountUsed = false;
};

bool trustedEndpoint(const QUrl &url);
QUrl originOf(const QUrl &url);

}
