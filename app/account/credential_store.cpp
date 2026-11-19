#include "credential_store.h"
#include <QHash>

#ifdef Q_OS_MACOS
#include <Security/Security.h>
#include <mutex>
#endif

namespace cavo::account {
namespace {
class SessionStore final : public CredentialStore {
public:
    Result read(const QString &key, QByteArray &value) override {
        value = m_entries.value(key);
        return m_entries.contains(key) ? Result::Ready : Result::Missing;
    }
    bool write(const QString &key, const QByteArray &value) override { m_entries.insert(key, value); return true; }
    bool remove(const QString &key) override { m_entries.remove(key); return true; }
private:
    QHash<QString, QByteArray> m_entries;
};

#ifdef Q_OS_MACOS
// The legacy login keychain ignores SecItem's Data Protection UI flags.
// Scope its interaction policy to this serialized call and restore it immediately.
class ScopedKeychainInteraction final {
public:
    explicit ScopedKeychainInteraction(bool allowed = false) : m_lock(m_mutex) {
        m_status = SecKeychainGetUserInteractionAllowed(&m_previous);
        if (m_status == errSecSuccess) {
            m_status = SecKeychainSetUserInteractionAllowed(allowed);
            m_restore = m_status == errSecSuccess;
        }
    }
    ~ScopedKeychainInteraction() { if (m_restore) SecKeychainSetUserInteractionAllowed(m_previous); }
    OSStatus status() const { return m_status; }
private:
    inline static std::recursive_mutex m_mutex;
    std::unique_lock<std::recursive_mutex> m_lock;
    Boolean m_previous = true;
    OSStatus m_status = errSecSuccess;
    bool m_restore = false;
};
#endif

class SystemStore final : public CredentialStore {
public:
    QJsonObject diagnostic() const override { return m_diagnostic; }
    void record(const QString &operation, const QString &key, qint32 status)
    {
        m_diagnostic = {{"store_operation", operation}, {"credential_kind", key.startsWith("login-v1-") ? "login" : "device_identity"}, {"os_status", status}};
    }
    bool remove(const QString &key) override
    {
#ifdef Q_OS_MACOS
        ScopedKeychainInteraction interaction;
        if (interaction.status() != errSecSuccess) { record("delete", key, interaction.status()); return false; }
        const auto account = key.toUtf8();
        auto name = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8 *>(account.constData()),
            account.size(), kCFStringEncodingUTF8, false);
        const void *keys[]{kSecClass, kSecAttrService, kSecAttrAccount, kSecUseAuthenticationUI};
        const void *values[]{kSecClassGenericPassword, CFSTR("com.cavo.studio.device-app"), name, kSecUseAuthenticationUIFail};
        auto query = CFDictionaryCreate(nullptr, keys, values, 4, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        const auto status = SecItemDelete(query);
        record("delete", key, status);
        CFRelease(query); CFRelease(name);
        return status == errSecSuccess || status == errSecItemNotFound;
#else
        Q_UNUSED(key)
        return false;
#endif
    }

    Result read(const QString &key, QByteArray &value) override
    {
        return readItem(key, value, false);
    }

    Result readWithUserConsent(const QString &key, QByteArray &value) override
    {
        return readItem(key, value, true);
    }

    Result readItem(const QString &key, QByteArray &value, bool interactive)
    {
        value.clear();
#ifdef Q_OS_MACOS
        ScopedKeychainInteraction interaction(interactive);
        if (interaction.status() != errSecSuccess) { record("read", key, interaction.status()); return Result::Error; }
        const auto account = key.toUtf8();
        auto name = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8 *>(account.constData()),
                                             account.size(), kCFStringEncodingUTF8, false);
        const void *keys[]{kSecClass, kSecAttrService, kSecAttrAccount, kSecReturnData, kSecMatchLimit, kSecUseAuthenticationUI};
        const void *values[]{kSecClassGenericPassword, CFSTR("com.cavo.studio.device-app"), name,
                             kCFBooleanTrue, kSecMatchLimitOne, interactive ? kSecUseAuthenticationUIAllow : kSecUseAuthenticationUIFail};
        auto query = CFDictionaryCreate(nullptr, keys, values, 6, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFTypeRef result = nullptr;
        const auto status = SecItemCopyMatching(query, &result);
        record("read", key, status);
        CFRelease(query); CFRelease(name);
        if (status == errSecItemNotFound) return Result::Missing;
        if (status != errSecSuccess || !result) return Result::Error;
        if (CFGetTypeID(result) != CFDataGetTypeID()) { CFRelease(result); return Result::Error; }
        const auto data = static_cast<CFDataRef>(result);
        value = QByteArray(reinterpret_cast<const char *>(CFDataGetBytePtr(data)), CFDataGetLength(data));
        CFRelease(result);
        return Result::Ready;
#else
        Q_UNUSED(key) Q_UNUSED(interactive)
        return Result::Error;
#endif
    }

    bool write(const QString &key, const QByteArray &value) override
    {
#ifdef Q_OS_MACOS
        ScopedKeychainInteraction interaction;
        if (interaction.status() != errSecSuccess) { record("update", key, interaction.status()); return false; }
        const auto account = key.toUtf8();
        auto name = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8 *>(account.constData()),
                                             account.size(), kCFStringEncodingUTF8, false);
        auto data = CFDataCreate(nullptr, reinterpret_cast<const UInt8 *>(value.constData()), value.size());
        const void *keys[]{kSecClass, kSecAttrService, kSecAttrAccount, kSecUseAuthenticationUI};
        const void *values[]{kSecClassGenericPassword, CFSTR("com.cavo.studio.device-app"), name, kSecUseAuthenticationUIFail};
        auto query = CFDictionaryCreate(nullptr, keys, values, 4, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        const void *updateKeys[]{kSecValueData};
        const void *updateValues[]{data};
        auto update = CFDictionaryCreate(nullptr, updateKeys, updateValues, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        auto status = SecItemUpdate(query, update);
        record("update", key, status);
        if (status == errSecItemNotFound) {
            auto item = CFDictionaryCreateMutableCopy(nullptr, 0, query);
            CFDictionarySetValue(item, kSecValueData, data);
            CFDictionarySetValue(item, kSecAttrAccessible, kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly);
            status = SecItemAdd(item, nullptr);
            record("add", key, status);
            CFRelease(item);
        }
        CFRelease(update); CFRelease(query); CFRelease(data); CFRelease(name);
        return status == errSecSuccess;
#else
        Q_UNUSED(key) Q_UNUSED(value)
        return false;
#endif
    }
private:
    QJsonObject m_diagnostic;
};
}

std::shared_ptr<CredentialStore> systemCredentialStore() { return std::make_shared<SystemStore>(); }

std::shared_ptr<CredentialStore> sessionCredentialStore()
{
    return std::make_shared<SessionStore>();
}

QJsonArray systemCredentialStoreDiagnostics()
{
    QJsonArray diagnostics;
#ifdef Q_OS_MACOS
    ScopedKeychainInteraction interaction;
    if (interaction.status() != errSecSuccess) return {QJsonObject{{"store_operation", "inspect"}, {"os_status", interaction.status()}}};
    const void *keys[]{kSecClass, kSecAttrService, kSecReturnAttributes, kSecMatchLimit, kSecUseAuthenticationUI};
    const void *values[]{kSecClassGenericPassword, CFSTR("com.cavo.studio.device-app"), kCFBooleanTrue, kSecMatchLimitAll, kSecUseAuthenticationUIFail};
    auto query = CFDictionaryCreate(nullptr, keys, values, 5, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFTypeRef result = nullptr;
    const auto status = SecItemCopyMatching(query, &result);
    CFRelease(query);
    diagnostics.append(QJsonObject{{"store_operation", "inspect"}, {"os_status", status}});
    if (status == errSecSuccess && result && CFGetTypeID(result) == CFArrayGetTypeID()) {
        const auto items = static_cast<CFArrayRef>(result);
        for (CFIndex i = 0; i < CFArrayGetCount(items); ++i) {
            const auto attributes = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(items, i));
            const auto account = static_cast<CFStringRef>(CFDictionaryGetValue(attributes, kSecAttrAccount));
            if (!account || CFGetTypeID(account) != CFStringGetTypeID()) continue;
            QString key(CFStringGetLength(account), Qt::Uninitialized);
            CFStringGetCharacters(account, CFRangeMake(0, CFStringGetLength(account)), reinterpret_cast<UniChar *>(key.data()));
            SystemStore store; QByteArray value;
            store.read(key, value); value.fill('\0'); value.clear();
            diagnostics.append(store.diagnostic());
        }
    }
    if (result) CFRelease(result);
#endif
    return diagnostics;
}

}
