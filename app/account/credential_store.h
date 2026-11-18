#pragma once

#include <QByteArray>
#include <QString>
#include <memory>

namespace cavo::account {

class CredentialStore {
public:
    enum class Result { Missing, Ready, Error };
    virtual ~CredentialStore() = default;
    virtual Result read(const QString &key, QByteArray &value) = 0;
    virtual bool write(const QString &key, const QByteArray &value) = 0;
};

std::shared_ptr<CredentialStore> systemCredentialStore();

}
