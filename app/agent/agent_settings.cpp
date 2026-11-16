#include "app/agent/agent_settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QUrl>

namespace cavo::agent {
namespace {
constexpr auto directoryPermissions = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
constexpr auto filePermissions = QFileDevice::ReadOwner | QFileDevice::WriteOwner;

bool validEndpoint(const QString &endpoint)
{
    const QUrl url(endpoint, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty()
        || url.hasQuery() || url.hasFragment()) return false;
    if (url.scheme() == QStringLiteral("https")) return true;
    const auto host = url.host().toLower();
    const auto parts = host.split('.');
    bool ipv4 = parts.size() == 4;
    for (const auto &part : parts) {
        bool numeric = false;
        const auto value = part.toUInt(&numeric);
        ipv4 &= numeric && value <= 255 && QString::number(value) == part;
    }
    const auto first = parts.value(0).toInt();
    const auto second = parts.value(1).toInt();
    const bool local = host == QStringLiteral("localhost") || host == QStringLiteral("::1")
        || host.endsWith(QStringLiteral(".local"))
        || (ipv4 && (first == 127 || first == 10 || (first == 192 && second == 168)
                      || (first == 172 && second >= 16 && second <= 31)));
    return url.scheme() == QStringLiteral("http") && local;
}
bool validModel(const QString &model)
{
    return !model.trimmed().isEmpty() && model.size() <= 256
        && !model.contains(QChar::LineFeed) && !model.contains(QChar::CarriageReturn);
}
bool validKey(const QByteArray &key)
{
    return !key.trimmed().isEmpty() && key.size() <= 65536 && !key.contains('\n') && !key.contains('\r');
}
}

bool AgentConfiguration::complete() const
{
    return connectionComplete() && validModel(model);
}

bool AgentConfiguration::connectionComplete() const
{
    return validEndpoint(baseUrl) && validKey(apiKey) && (model.isEmpty() || validModel(model));
}

QJsonObject AgentConfiguration::coreOptions() const
{
    return {{QStringLiteral("base_url"), baseUrl}, {QStringLiteral("model"), model},
            {QStringLiteral("image_support"), imageSupport}};
}

AgentSettings::AgentSettings(QString path, QObject *parent)
    : QObject(parent), m_filePath(path.isEmpty()
          ? QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + QStringLiteral("/mako.config.json")
          : QFileInfo(path).absoluteFilePath())
{
    reload();
}

AgentSettings *AgentSettings::instance()
{
    static auto *settings = [] {
        auto *value = new AgentSettings({}, QCoreApplication::instance());
        value->startModelDiscovery();
        return value;
    }();
    return settings;
}

bool AgentSettings::selectModel(const QString &model)
{
    return save(baseUrl(), model, apiKey(), imageSupport());
}

bool AgentSettings::report(const QString &status, bool success)
{
    m_status = status;
    emit statusChanged();
    return success;
}

bool AgentSettings::reload()
{
    const QFileInfo canonical(m_filePath);
    const bool migrate = canonical.fileName() == "mako.config.json" && !canonical.exists() && !canonical.isSymLink();
    const QFileInfo previous(canonical.dir().filePath("agent.config.json"));
    const auto legacyPath = previous.exists() || previous.isSymLink()
        ? previous.absoluteFilePath() : canonical.dir().filePath("agent.json");
    const QFileInfo info(migrate ? legacyPath : m_filePath);
    if (!info.exists()) return report(QStringLiteral("未找到 mako.config.json，请先设置 Base URL、API Key 和模型"));
    if (info.isSymLink() || QFileInfo(info.absolutePath()).isSymLink()
        || !QFile::setPermissions(info.absolutePath(), directoryPermissions)
        || !QFile::setPermissions(info.absoluteFilePath(), filePermissions))
        return report(QStringLiteral("无法安全读取 AI 模型设置，原配置保留"));
    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly) || file.size() > 128 * 1024)
        return report(QStringLiteral("无法读取 AI 模型设置，原配置保留"));
    QJsonParseError error;
    const auto bytes = file.readAll();
    const auto object = QJsonDocument::fromJson(bytes, &error).object();
    AgentConfiguration candidate{object.value(QStringLiteral("base_url")).toString(),
        object.value(QStringLiteral("model")).toString(),
        object.value(QStringLiteral("api_key")).toString().toUtf8(),
        object.value(QStringLiteral("image_support")).toBool()};
    if (file.error() != QFileDevice::NoError || error.error != QJsonParseError::NoError
        || object.value(QStringLiteral("schema_version")).toInt() != 1 || !candidate.connectionComplete())
        return report(QStringLiteral("AI 模型设置格式无效，原配置保留"));
    if (migrate) {
        QTemporaryFile migrated(canonical.dir().filePath(".agent-migrate-XXXXXX"));
        if (!migrated.open() || !migrated.setPermissions(filePermissions)
            || migrated.write(bytes) != bytes.size() || !migrated.flush())
            return report(QStringLiteral("旧 AI 配置迁移失败，原文件保留，请检查配置目录权限"));
        migrated.close();
        // QFile rename refuses to replace a canonical file created concurrently.
        if (!migrated.rename(m_filePath))
            return report(QStringLiteral("旧 AI 配置迁移未完成，请重新读取 mako.config.json；原文件保留"));
        migrated.setAutoRemove(false);
    }
    if (candidate.baseUrl != m_configuration.baseUrl || candidate.apiKey != m_configuration.apiKey)
        invalidateModels();
    m_configuration = std::move(candidate);
    emit changed();
    return report(configured() ? QStringLiteral("已读取此设备保存的 AI 模型设置")
                               : QStringLiteral("连接配置已读取，请选择模型后发送对话"), true);
}

bool AgentSettings::save(const QString &baseUrl, const QString &model,
                         const QString &apiKey, bool imageSupport)
{
    AgentConfiguration candidate{baseUrl.trimmed(), model.trimmed(), apiKey.toUtf8(), imageSupport};
    if (!candidate.connectionComplete())
        return report(QStringLiteral("请填写有效的 Base URL 和 API Key；公网地址须使用 HTTPS"));
    const QFileInfo info(m_filePath);
    if (info.isSymLink() || QFileInfo(info.absolutePath()).isSymLink()
        || !QDir().mkpath(info.absolutePath(), directoryPermissions)
        || !QFile::setPermissions(info.absolutePath(), directoryPermissions))
        return report(QStringLiteral("无法创建私有配置目录；原配置和输入保留"));
    auto object = candidate.coreOptions();
    object.insert(QStringLiteral("schema_version"), 1);
    object.insert(QStringLiteral("api_key"), apiKey);
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    QSaveFile file(m_filePath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(filePermissions)
        || file.write(bytes) != bytes.size() || !file.commit())
        return report(QStringLiteral("保存失败；原配置和输入保留"));
    if (candidate.baseUrl != m_configuration.baseUrl || candidate.apiKey != m_configuration.apiKey)
        invalidateModels();
    m_configuration = std::move(candidate);
    emit changed();
    return report(configured() ? QStringLiteral("已保存，下次发送生效；正在运行的回合继续使用原配置")
                               : QStringLiteral("连接已保存，请读取并选择模型后发送对话"), true);
}

QVariantMap AgentSettings::validate(const QString &baseUrl, const QString &model, const QString &apiKey) const
{
    QVariantMap errors;
    if (!validEndpoint(baseUrl.trimmed()))
        errors.insert(QStringLiteral("url"), QStringLiteral("填写 HTTPS 地址；本机或内网调试可用 HTTP，不含账号、查询参数或片段。"));
    if (!model.trimmed().isEmpty() && !validModel(model.trimmed()))
        errors.insert(QStringLiteral("model"), QStringLiteral("填写有效的模型 ID，最多 256 字符。"));
    if (!validKey(apiKey.toUtf8()))
        errors.insert(QStringLiteral("key"), QStringLiteral("填写有效的 API Key，不含换行。"));
    return errors;
}
}
