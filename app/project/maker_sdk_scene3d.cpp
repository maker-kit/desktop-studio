#include "app/project/maker_sdk_adapter.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>

namespace cavo::project {

PortResult MakerSdkAdapter::generateFurniture(std::uint64_t revision, const QJsonObject &params)
{
    if (!m_project || !m_generateFurniture || m_capabilities.value("scene3d").toObject().value("parametricFurniture").toObject().isEmpty())
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持家具参数生成"));
    if (m_task) return PortResult::failure("busy", QStringLiteral("已有 SDK 后台任务正在运行"));
    auto result = projectRequest(m_generateFurniture, {{"schemaVersion", 1},
        {"expectedRevision", static_cast<qint64>(revision)}, {"params", params}});
    if (result.ok) {
        if (recordCheckpoint(result, "generateFurniture")) return result;
        m_undo.clear(); m_redo.clear();
        result.payload.insert("historyReset", true);
    }
    return result;
}

PortResult MakerSdkAdapter::importGltf(std::uint64_t revision, const QString &path)
{
    if (!m_project || !m_startImportGltf || !m_capabilities.value("scene3d").toObject().value("gltfImport").toBool())
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持 GLB/glTF 导入"));
    if (m_task)
        return PortResult::failure("busy", QStringLiteral("已有 SDK 后台任务正在运行"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > 64LL * 1024 * 1024)
        return PortResult::failure("gltf_read", QStringLiteral("模型文件不可读、为空或超过 64 MiB"));
    const auto data = file.readAll();
    if (data.size() != file.size())
        return PortResult::failure("gltf_read", QStringLiteral("模型文件读取不完整"));
    const auto request = QJsonDocument(QJsonObject{{"schemaVersion", 1},
        {"expectedRevision", static_cast<qint64>(revision)}, {"name", QFileInfo(path).fileName()}})
        .toJson(QJsonDocument::Compact);
    const auto status = m_startImportGltf(m_project, bytes(request), bytes(data), &m_task);
    if (status != MAKER_STATUS_OK) return failure(status);
    m_taskKind = TaskKind::Json;
    auto result = runJsonTask();
    if (result.ok) {
        if (recordCheckpoint(result, "importGltf")) return result;
        m_undo.clear();
        m_redo.clear();
        result.payload.insert("historyReset", true);
    }
    return result;
}

PortResult MakerSdkAdapter::readAsset(std::uint64_t revision, const QString &hash, QByteArray &data)
{
    data.clear();
    if (!m_project || !m_openAssetReader)
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持三维资产读取"));
    const auto request = QJsonDocument(QJsonObject{{"schemaVersion", 1},
        {"sourceRevision", static_cast<qint64>(revision)}, {"assetHash", hash}})
        .toJson(QJsonDocument::Compact);
    maker_reader *reader = nullptr;
    const auto status = m_openAssetReader(m_project, bytes(request), &reader);
    if (status != MAKER_STATUS_OK || !reader) return failure(status);
    auto result = readReader(reader, data, 256LL * 1024 * 1024);
    if (!result.ok) { data.clear(); return result; }
    if (QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()) != hash) {
        data.clear();
        return PortResult::failure("asset_hash", QStringLiteral("三维资产摘要不一致"));
    }
    return result;
}

} // namespace cavo::project
