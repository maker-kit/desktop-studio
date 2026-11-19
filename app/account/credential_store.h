#pragma once

#include <QByteArray>
#include <QString>
#include <QJsonObject>
#include <QJsonArray>
#include <memory>

namespace cavo::account {

class CredentialStore {
public:
    enum class Result { Missing, Ready, Error };
    virtual ~CredentialStore() = default;
    virtual Result read(const QString &key, QByteArray &value) = 0;
    // Call only from an explicit human authorization action, never background restore.
    virtual Result readWithUserConsent(const QString &key, QByteArray &value) { return read(key, value); }
    virtual bool write(const QString &key, const QByteArray &value) = 0;
    virtual bool remove(const QString &key) = 0;
    virtual QJsonObject diagnostic() const { return {}; }
};

std::shared_ptr<CredentialStore> systemCredentialStore();
std::shared_ptr<CredentialStore> sessionCredentialStore();
QJsonArray systemCredentialStoreDiagnostics();

}
