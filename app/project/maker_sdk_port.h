#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <cstdint>

namespace cavo::project {

struct PortResult {
    bool ok = false;
    QString code;
    QString message;
    QJsonObject payload;

    static PortResult success(QJsonObject payload = {})
    {
        return {true, {}, {}, std::move(payload)};
    }

    static PortResult failure(QString code, QString message)
    {
        return {false, std::move(code), std::move(message), {}};
    }
};

class MakerSdkPort {
public:
    virtual ~MakerSdkPort() = default;

    [[nodiscard]] virtual bool available() const = 0;
    [[nodiscard]] virtual QString providerName() const = 0;
    [[nodiscard]] virtual std::uint32_t abiVersion() const = 0;
    virtual PortResult createProject(const QString &directory) = 0;
    virtual PortResult applyCommands(std::uint64_t expectedRevision, const QJsonObject &batch) = 0;
    virtual PortResult snapshot() = 0;
    virtual PortResult startCam(std::uint64_t revision, const QJsonObject &context) = 0;
    virtual PortResult pollCam() = 0;
    virtual PortResult cancelCam() = 0;
};

class UnavailableMakerSdkPort final : public MakerSdkPort {
public:
    [[nodiscard]] bool available() const override { return false; }
    [[nodiscard]] QString providerName() const override { return QStringLiteral("maker-sdk 未连接"); }
    [[nodiscard]] std::uint32_t abiVersion() const override { return 0; }

    PortResult createProject(const QString &) override { return unavailable(); }
    PortResult applyCommands(std::uint64_t, const QJsonObject &) override { return unavailable(); }
    PortResult snapshot() override { return unavailable(); }
    PortResult startCam(std::uint64_t, const QJsonObject &) override { return unavailable(); }
    PortResult pollCam() override { return unavailable(); }
    PortResult cancelCam() override { return unavailable(); }

private:
    static PortResult unavailable()
    {
        return PortResult::failure(QStringLiteral("sdk_unavailable"),
                                   QStringLiteral("maker-sdk 运行库尚未连接，未执行工程操作"));
    }
};

} // namespace cavo::project
