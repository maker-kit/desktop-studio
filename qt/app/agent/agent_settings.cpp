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
        && model.compare("auto", Qt::CaseInsensitive) != 0
        && !model.contains(QChar::LineFeed) && !model.contains(QChar::CarriageReturn);
}
bool validKey(const QByteArray &key)
{
    return !key.trimmed().isEmpty() && key.size() <= 65536 && !key.contains('\n') && !key.contains('\r');
}
QJsonObject compatibilityCandidate(const QString &model, bool imageSupport, const QString &source)
{
    // Only migrated legacy configuration carries the old explicit compatibility
    // declaration. A newly entered identity proves no chat/tool capability.
    QJsonArray capabilities;
    if (source == "legacy_compatibility") capabilities = {"chat", "tools"};
    if (imageSupport) capabilities.append("image");
    return {{"model", model}, {"priority", 100}, {"capabilities", capabilities}, {"source", source}};
}
QByteArray encode(const AgentConfiguration &configuration)
{
    return QJsonDocument(QJsonObject{{"schema_version", 2}, {"base_url", configuration.baseUrl},
        {"model", configuration.model}, {"api_key", QString::fromUtf8(configuration.apiKey)},
        {"image_support", configuration.imageSupport}, {"selection", configuration.automatic ? "auto" : "manual"},
        {"model_candidates", configuration.candidates}}).toJson(QJsonDocument::Indented);
}
bool validCandidates(const QJsonArray &candidates, const QByteArray &key)
{
    if (candidates.size() > 64) return false;
    QStringList models;
    for (const auto &value : candidates) {
        const auto item = value.toObject(); const auto id = item.value("model").toString();
        if (!validModel(id) || id.contains(QString::fromUtf8(key)) || models.contains(id)
            || !item.value("capabilities").isArray()) return false;
        models.append(id);
        for (const auto &capability : item.value("capabilities").toArray())
            if (!QStringList{"chat", "tools", "image", "reasoning_effort"}.contains(capability.toString())) return false;
    }
    return true;
}

QJsonArray mergeCandidates(QJsonArray saved, const QJsonArray &catalog)
{
    for (const auto &value : catalog) {
        auto incoming = value.toObject();
        bool exists = false;
        for (int i = 0; i < saved.size(); ++i) {
            auto entry = saved[i].toObject();
            if (entry.value("model") != incoming.value("model")) continue;
            exists = true;
            if (!entry.contains("context_profile") && incoming.contains("context_profile"))
                entry.insert("context_profile", incoming.value("context_profile"));
            if (entry.value("source") == "gateway"
                || (entry.value("source") == "manual_compatibility" && entry.value("capabilities").toArray().isEmpty())) {
                entry.insert("capabilities", incoming.value("capabilities"));
                entry.insert("source", "gateway");
            }
            saved[i] = entry;
            break;
        }
        if (!exists) saved.append(incoming);
    }
    return saved;
}
}

bool AgentConfiguration::complete() const
{
    if (!connectionComplete()) return false;
    if (!automatic) return validModel(model);
    for (const auto &entry : candidates) {
        const auto capabilities = entry.toObject().value("capabilities").toArray();
        if (capabilities.contains("chat") && capabilities.contains("tools")) return true;
    }
    return false;
}

bool AgentConfiguration::connectionComplete() const
{
    return validEndpoint(baseUrl) && validKey(apiKey) && (model.isEmpty() || validModel(model));
}

QJsonObject AgentConfiguration::coreOptions() const
{
    QJsonObject options{{"base_url", baseUrl}, {"image_support", imageSupport}};
    if (!automatic) {
        options.insert("model", model);
        // Core's fixed-model submit/continue resolve this engine profile.
        // RunOptions itself deliberately has no context_profile field.
        for (const auto &value : candidates) {
            const auto item = value.toObject();
            if (item.value("model") == model && item.contains("context_profile"))
                options.insert("context_profile", item.value("context_profile"));
        }
        return options;
    }
    QJsonArray routes;
    for (const auto &value : candidates) {
        const auto item = value.toObject();
        QJsonObject route{{"model", item.value("model")}, {"priority", item.value("priority").toInt()},
            {"capabilities", item.value("capabilities")}};
        if (item.contains("context_profile")) route.insert("context_profile", item.value("context_profile"));
        routes.append(route);
    }
    options.insert("routing", QJsonObject{{"mode", "auto"}, {"requires", QJsonArray{"chat", "tools"}}, {"candidates", routes}});
    return options;
}

AgentSettings::AgentSettings(QString path, QObject *parent)
    : QObject(parent), m_filePath(path.isEmpty()
          ? QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + QStringLiteral("/mako.config.json")
          : QFileInfo(path).absoluteFilePath())
{
    m_configuration.automatic = true;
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
    return saveSelection(baseUrl(), model == "Auto" ? this->model() : model, apiKey(),
                         model == "Auto" || model == this->model() ? m_configuration.imageSupport : false, model == "Auto");
}

AgentConfiguration AgentSettings::configuration() const
{
    auto result = m_configuration;
    const bool currentCatalog = catalogMatchesConfiguration();
    for (int i = result.candidates.size() - 1; currentCatalog && i >= 0; --i)
        if (m_nonChatModels.contains(result.candidates[i].toObject().value("model").toString())) result.candidates.removeAt(i);
    if (currentCatalog) result.candidates = mergeCandidates(result.candidates, m_catalogCandidates);
    if (result.automatic) {
        result.imageSupport = false;
        for (const auto &entry : result.candidates) {
            const auto capabilities = entry.toObject().value("capabilities").toArray();
            result.imageSupport |= capabilities.contains("chat") && capabilities.contains("tools") && capabilities.contains("image");
        }
    } else {
        for (const auto &entry : result.candidates) {
            const auto candidate = entry.toObject();
            if (candidate.value("model") == result.model && candidate.value("source") == "gateway")
                result.imageSupport = candidate.value("capabilities").toArray().contains("image");
        }
    }
    return result;
}

QVariantList AgentSettings::modelCandidates() const { return configuration().candidates.toVariantList(); }

bool AgentSettings::setModelCandidate(const QString &model, int priority, const QStringList &capabilities)
{
    auto candidate = m_configuration;
    candidate.candidates = configuration().candidates;
    QJsonObject item{{"model", model.trimmed()}, {"priority", priority},
        {"capabilities", QJsonArray::fromStringList(capabilities)}, {"source", "configuration"}};
    bool replaced = false;
    for (int i = 0; i < candidate.candidates.size(); ++i)
        if (candidate.candidates[i].toObject().value("model") == model.trimmed()) {
            const auto previous = candidate.candidates[i].toObject();
            if (previous.contains("context_profile")) item.insert("context_profile", previous.value("context_profile"));
            candidate.candidates[i] = item; replaced = true; break;
        }
    if (!replaced) candidate.candidates.append(item);
    return persist(candidate);
}

bool AgentSettings::removeModelCandidate(const QString &model)
{
    auto candidate = m_configuration;
    candidate.candidates = configuration().candidates;
    for (int i = candidate.candidates.size() - 1; i >= 0; --i)
        if (candidate.candidates[i].toObject().value("model") == model) candidate.candidates.removeAt(i);
    if (!persist(candidate)) return false;
    // Explicitly removed catalog entries stay absent until the next catalog refresh.
    for (int i = m_catalogCandidates.size() - 1; i >= 0; --i)
        if (m_catalogCandidates[i].toObject().value("model") == model) m_catalogCandidates.removeAt(i);
    emit changed();
    return true;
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
    const auto version = object.value("schema_version").toInt();
    candidate.automatic = version == 1 || object.value("selection") == "auto";
    candidate.candidates = object.value("model_candidates").toArray();
    if (version == 1 && !candidate.model.isEmpty())
        candidate.candidates.append(compatibilityCandidate(candidate.model, candidate.imageSupport, "legacy_compatibility"));
    if (file.error() != QFileDevice::NoError || error.error != QJsonParseError::NoError
        || (version != 1 && version != 2) || !candidate.connectionComplete()
        || (version == 2 && (!object.value("model_candidates").isArray()
            || (object.value("selection") != "auto" && object.value("selection") != "manual")))
        || !validCandidates(candidate.candidates, candidate.apiKey))
        return report(QStringLiteral("AI 模型设置格式无效，原配置保留"));
    if (migrate) {
        const auto migratedBytes = encode(candidate);
        QTemporaryFile migrated(canonical.dir().filePath(".agent-migrate-XXXXXX"));
        if (!migrated.open() || !migrated.setPermissions(filePermissions)
            || migrated.write(migratedBytes) != migratedBytes.size() || !migrated.flush())
            return report(QStringLiteral("旧 AI 配置迁移失败，原文件保留，请检查配置目录权限"));
        migrated.close();
        // QFile rename refuses to replace a canonical file created concurrently.
        if (!migrated.rename(m_filePath))
            return report(QStringLiteral("旧 AI 配置迁移未完成，请重新读取 mako.config.json；原文件保留"));
        migrated.setAutoRemove(false);
    } else if (version == 1) {
        return persist(candidate);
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
    return saveSelection(baseUrl, model, apiKey, imageSupport, false);
}

bool AgentSettings::saveSelection(const QString &baseUrl, const QString &model,
                                  const QString &apiKey, bool imageSupport, bool automatic)
{
    const bool sameConnection = baseUrl.trimmed() == m_configuration.baseUrl && apiKey.toUtf8() == m_configuration.apiKey;
    auto candidates = sameConnection ? configuration().candidates : QJsonArray{};
    candidates = mergeCandidates(candidates, QJsonArray::fromVariantList(discoveredCandidates(baseUrl, apiKey)));
    return saveRouting(baseUrl, model, apiKey, imageSupport, automatic, candidates.toVariantList());
}

bool AgentSettings::saveRouting(const QString &baseUrl, const QString &model,
                               const QString &apiKey, bool imageSupport, bool automatic,
                               const QVariantList &candidates)
{
    AgentConfiguration candidate{baseUrl.trimmed(), model.trimmed(), apiKey.toUtf8(), imageSupport};
    candidate.automatic = automatic;
    candidate.candidates = QJsonArray::fromVariantList(candidates);
    if (!candidate.model.isEmpty()) {
        bool exists = false;
        for (int i = 0; i < candidate.candidates.size(); ++i) {
            auto entry = candidate.candidates[i].toObject();
            if (entry.value("model") != candidate.model) continue;
            exists = true;
            if (entry.value("source").toString().endsWith("compatibility")) {
                auto capabilities = entry.value("capabilities").toArray();
                if (imageSupport && !capabilities.contains("image")) capabilities.append("image");
                if (!imageSupport) for (int j = capabilities.size() - 1; j >= 0; --j)
                    if (capabilities[j] == "image") capabilities.removeAt(j);
                entry.insert("capabilities", capabilities);
                candidate.candidates[i] = entry;
            }
        }
        if (!exists && (!automatic || candidate.candidates.isEmpty()))
            candidate.candidates.prepend(compatibilityCandidate(candidate.model, imageSupport, "manual_compatibility"));
    }
    if (!persist(candidate)) return false;
    // Saving the dialog commits its candidate snapshot, including removals.
    m_catalogCandidates = {};
    emit changed();
    return true;
}

bool AgentSettings::persist(const AgentConfiguration &candidate)
{
    if (!candidate.connectionComplete() || !validCandidates(candidate.candidates, candidate.apiKey))
        return report(QStringLiteral("请填写有效的 Base URL 和 API Key；公网地址须使用 HTTPS"));
    const QFileInfo info(m_filePath);
    if (info.isSymLink() || QFileInfo(info.absolutePath()).isSymLink()
        || !QDir().mkpath(info.absolutePath(), directoryPermissions)
        || !QFile::setPermissions(info.absolutePath(), directoryPermissions))
        return report(QStringLiteral("无法创建私有配置目录；原配置和输入保留"));
    const auto bytes = encode(candidate);
    QSaveFile file(m_filePath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(filePermissions)
        || file.write(bytes) != bytes.size() || !file.commit())
        return report(QStringLiteral("保存失败；原配置和输入保留"));
    if (candidate.baseUrl != m_configuration.baseUrl || candidate.apiKey != m_configuration.apiKey)
        invalidateModels();
    m_configuration = candidate;
    emit changed();
    return report(configured() ? QStringLiteral("已保存，下次发送生效；正在运行的回合继续使用原配置")
        : automatic() ? QStringLiteral("连接已保存；Auto 缺少同时支持聊天与工程工具的候选")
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
