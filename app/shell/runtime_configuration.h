#pragma once

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QString>
#include <QUrl>

namespace cavo::shell {

struct DeviceAccessConfiguration { QUrl userMcp, iotOrigin; };

inline DeviceAccessConfiguration loadDeviceAccessConfiguration(
    const QProcessEnvironment &environment, const QString &bundledPath = QStringLiteral(":/cavo/runtime.json"))
{
    QFile file(environment.value("CAVO_RUNTIME_CONFIG", bundledPath));
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto document = QJsonDocument::fromJson(file.readAll()).object();
    if (document.value("schemaVersion") != 1) return {};
    const auto fields = document.value("deviceAccess").toObject();
    return {QUrl(environment.value("CAVO_USER_MCP_URL", fields.value("userMcpUrl").toString())),
            QUrl(environment.value("CAVO_DEVICE_API_ORIGIN", fields.value("iotOrigin").toString()))};
}

struct CommunityRuntimeConfiguration {
    QString mcpUrl;
    QString assetHttpUrl;
    QString assetOwnerId;
    QString error;
};

inline CommunityRuntimeConfiguration loadCommunityRuntimeConfiguration(
    const QProcessEnvironment &environment, const QString &bundledPath = QStringLiteral(":/cavo/runtime.json"))
{
    const auto failure = [](const QString &message) {
        return CommunityRuntimeConfiguration{{}, {}, {}, message};
    };
    const auto path = environment.contains("CAVO_RUNTIME_CONFIG")
        ? environment.value("CAVO_RUNTIME_CONFIG") : bundledPath;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return failure(QStringLiteral("社区连接配置无法读取"));
    const auto document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject() || document.object().value("schemaVersion") != 1
        || !document.object().value("community").isObject())
        return failure(QStringLiteral("社区连接配置格式无效"));
    const auto settings = document.object().value("community").toObject();
    CommunityRuntimeConfiguration result;
    const auto read = [&](const char *key, const char *variable, QString &value) {
        if (environment.contains(variable)) {
            value = environment.value(variable).trimmed();
            return true;
        }
        const auto field = settings.value(key);
        if (!field.isString()) return false;
        value = field.toString().trimmed();
        return true;
    };
    if (!read("mcpUrl", "CAVO_COMMUNITY_MCP_URL", result.mcpUrl)
        || !read("assetHttpUrl", "CAVO_IOT_HTTP_URL", result.assetHttpUrl)
        || !read("assetOwnerId", "CAVO_IOT_OWNER_ID", result.assetOwnerId))
        return failure(QStringLiteral("社区连接配置字段无效"));
    const auto validUrl = [](const QString &value) {
        if (value.isEmpty()) return true;
        const QUrl url(value);
        return url.isValid() && !url.host().isEmpty()
            && (url.scheme() == "http" || url.scheme() == "https");
    };
    if (!validUrl(result.mcpUrl) || !validUrl(result.assetHttpUrl))
        return failure(QStringLiteral("社区连接地址无效"));
    return result;
}

} // namespace cavo::shell
