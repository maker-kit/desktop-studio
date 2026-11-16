#include "app/project/maker_sdk_adapter.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QScopeGuard>

namespace cavo::project {

PortResult MakerSdkAdapter::startSampleMeshPoints(std::uint64_t revision, const QJsonObject &context)
{
    if (!m_project || !m_startSampleMeshPoints || !m_taskTakeJsonResult
        || !supportsCheckpoint("sampleMeshPoints"))
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持可撤销的模型表面采样"));
    if (m_task) return PortResult::failure("busy", QStringLiteral("已有 SDK 后台任务正在运行"));
    auto request = context;
    request.insert("schemaVersion", 1);
    request.insert("expectedRevision", qint64(revision));
    const auto data = QJsonDocument(request).toJson(QJsonDocument::Compact);
    const auto status = m_startSampleMeshPoints(m_project, bytes(data), &m_task);
    if (status != MAKER_STATUS_OK) return failure(status);
    m_taskKind = TaskKind::SampleMeshPoints;
    return PortResult::success({{"state", "running"}});
}

PortResult MakerSdkAdapter::pollSampleMeshPoints()
{
    if (!m_task || m_taskKind != TaskKind::SampleMeshPoints)
        return PortResult::failure("no_task", QStringLiteral("没有模型表面采样任务"));
    maker_buffer buffer{};
    auto result = jsonResult(m_taskPoll(m_task, &buffer), buffer);
    const auto state = result.payload.value("state").toString();
    if (result.ok && (state == "running" || state == "queued")) return result;
    const auto cleanup = qScopeGuard([this] { releaseTask(); m_taskKind = TaskKind::None; });
    if (!result.ok || state != "succeeded") return result;
    result = jsonResult(m_taskTakeJsonResult(m_task, &buffer), buffer);
    if (result.ok) {
        recordCheckpoint(result, "sampleMeshPoints");
        result.payload.insert("state", "succeeded");
    }
    return result;
}

PortResult MakerSdkAdapter::cancelSampleMeshPoints()
{
    if (!m_task) return PortResult::success();
    if (m_taskKind != TaskKind::SampleMeshPoints)
        return PortResult::failure("busy", QStringLiteral("当前运行的不是模型表面采样任务"));
    const auto status = m_taskCancel(m_task);
    return status == MAKER_STATUS_OK ? PortResult::success() : failure(status);
}

PortResult MakerSdkAdapter::generateFurniture(std::uint64_t revision, const QJsonObject &params)
{
    return generateFurnitureRequest(revision, {{"params", params}});
}

PortResult MakerSdkAdapter::generateFurnitureDesign(std::uint64_t revision, const QJsonObject &design)
{
    return generateFurnitureRequest(revision, {{"design", design}});
}

PortResult MakerSdkAdapter::generateFurnitureRequest(std::uint64_t revision, QJsonObject request)
{
    if (!m_project || !m_generateFurniture || m_capabilities.value("scene3d").toObject().value("parametricFurniture").toObject().isEmpty())
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持家具参数生成"));
    if (m_task) return PortResult::failure("busy", QStringLiteral("已有 SDK 后台任务正在运行"));
    request.insert("schemaVersion", 1);
    request.insert("expectedRevision", static_cast<qint64>(revision));
    auto result = projectRequest(m_generateFurniture, request);
    if (result.ok) {
        if (recordCheckpoint(result, "generateFurniture")) return result;
        m_undo.clear(); m_redo.clear();
        result.payload.insert("historyReset", true);
    }
    return result;
}

PortResult MakerSdkAdapter::importGltf(std::uint64_t revision, const QString &path, const QString &mode)
{
    if (!m_project || !m_startImportGltf || !m_capabilities.value("scene3d").toObject().value("gltfImport").toBool())
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持 GLB/glTF 导入"));
    if (m_task)
        return PortResult::failure("busy", QStringLiteral("已有 SDK 后台任务正在运行"));
    if (mode != "strict" && (mode != "geometryOnly" || !m_capabilities.value("scene3d").toObject()
            .value("gltfImportModes").toArray().contains(mode)))
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持所选模型导入模式"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > 64LL * 1024 * 1024)
        return PortResult::failure("gltf_read", QStringLiteral("模型文件不可读、为空或超过 64 MiB"));
    const auto data = file.readAll();
    if (data.size() != file.size())
        return PortResult::failure("gltf_read", QStringLiteral("模型文件读取不完整"));
    const auto request = QJsonDocument(QJsonObject{{"schemaVersion", 1},
        {"expectedRevision", static_cast<qint64>(revision)}, {"name", QFileInfo(path).fileName()}, {"mode", mode}})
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
