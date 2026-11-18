#include "credential_store.h"

#ifdef Q_OS_MACOS
#include <Security/Security.h>
#endif

namespace cavo::account {
namespace {

class SystemStore final : public CredentialStore {
public:
    Result read(const QString &key, QByteArray &value) override
    {
        value.clear();
#ifdef Q_OS_MACOS
        const auto account = key.toUtf8();
        auto name = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8 *>(account.constData()),
                                             account.size(), kCFStringEncodingUTF8, false);
        const void *keys[]{kSecClass, kSecAttrService, kSecAttrAccount, kSecReturnData, kSecMatchLimit};
        const void *values[]{kSecClassGenericPassword, CFSTR("com.cavo.studio.device-app"), name,
                             kCFBooleanTrue, kSecMatchLimitOne};
        auto query = CFDictionaryCreate(nullptr, keys, values, 5, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFTypeRef result = nullptr;
        const auto status = SecItemCopyMatching(query, &result);
        CFRelease(query); CFRelease(name);
        if (status == errSecItemNotFound) return Result::Missing;
        if (status != errSecSuccess || !result) return Result::Error;
        if (CFGetTypeID(result) != CFDataGetTypeID()) { CFRelease(result); return Result::Error; }
        const auto data = static_cast<CFDataRef>(result);
        value = QByteArray(reinterpret_cast<const char *>(CFDataGetBytePtr(data)), CFDataGetLength(data));
        CFRelease(result);
        return Result::Ready;
#else
        Q_UNUSED(key)
        return Result::Error;
#endif
    }

    bool write(const QString &key, const QByteArray &value) override
    {
#ifdef Q_OS_MACOS
        const auto account = key.toUtf8();
        auto name = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8 *>(account.constData()),
                                             account.size(), kCFStringEncodingUTF8, false);
        auto data = CFDataCreate(nullptr, reinterpret_cast<const UInt8 *>(value.constData()), value.size());
        const void *keys[]{kSecClass, kSecAttrService, kSecAttrAccount};
        const void *values[]{kSecClassGenericPassword, CFSTR("com.cavo.studio.device-app"), name};
        auto query = CFDictionaryCreate(nullptr, keys, values, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        const void *updateKeys[]{kSecValueData};
        const void *updateValues[]{data};
        auto update = CFDictionaryCreate(nullptr, updateKeys, updateValues, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        auto status = SecItemUpdate(query, update);
        if (status == errSecItemNotFound) {
            auto item = CFDictionaryCreateMutableCopy(nullptr, 0, query);
            CFDictionarySetValue(item, kSecValueData, data);
            CFDictionarySetValue(item, kSecAttrAccessible, kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly);
            status = SecItemAdd(item, nullptr);
            CFRelease(item);
        }
        CFRelease(update); CFRelease(query); CFRelease(data); CFRelease(name);
        return status == errSecSuccess;
#else
        Q_UNUSED(key) Q_UNUSED(value)
        return false;
#endif
    }
};
}

std::shared_ptr<CredentialStore> systemCredentialStore() { return std::make_shared<SystemStore>(); }

}
