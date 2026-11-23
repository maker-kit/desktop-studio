#include "app/project/maker_sdk_adapter.h"
#include "app/project/surface_binding.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QScopeGuard>

namespace cavo::project {

PortResult MakerSdkAdapter::upgradeLegacySurfaceFrames(maker_project *project, PortResult scene)
{
    const auto space = scene.payload.value("scene").toObject().value("space3d").toObject();
    QHash<QString, QJsonObject> definitions;
    QHash<QString, QString> nodeDefinitions;
    for (const auto &value : space.value("definitions").toArray()) {
        const auto definition = value.toObject();
        definitions.insert(definition.value("id").toString(), definition);
    }
    for (const auto &value : space.value("nodes").toArray()) {
        const auto node = value.toObject();
        nodeDefinitions.insert(node.value("id").toString(), node.value("definitionId").toString());
    }
    QJsonArray edits;
    for (const auto &value : space.value("surfaceBindings").toArray()) {
        auto binding = value.toObject();
        const auto definition = definitions.value(binding.value("scope") == "instance"
            ? nodeDefinitions.value(binding.value("nodeId").toString()) : binding.value("definitionId").toString());
        const auto generator = definition.value("extensions").toObject().value("generator").toObject();
        const auto kind = generator.value("id").toString(), role = generator.value("role").toString();
        const bool front = kind == "finger-joint-box" && role == "front" && binding.value("surface") == "bottom";
        const bool top = ((kind == "finger-joint-box" && role == "lid") || (kind == "single-sheet-table" && role == "top"))
            && binding.value("surface") == "top";
        if (generator.value("version") != "1" || (!front && !top)) continue;
        const auto bounds = definition.value("boundsMm").toObject();
        const auto low = bounds.value("min").toArray(), high = bounds.value("max").toArray();
        if (low.size() != 3 || high.size() != 3) continue;
        const QJsonArray legacy = front
            ? QJsonArray{-1,0,0,0, 0,1,0,0, 0,0,-1,0, high[0],low[1],low[2],1}
            : QJsonArray{1,0,0,0, 0,1,0,0, 0,0,1,0, low[0],low[1],high[2],1};
        // Match only frames emitted by older Desktop versions, including the
        // definition origin. Arbitrary/custom bindings keep their exact mapping.
        if (binding.value("planeToDefinition").toArray() != legacy) continue;
        const auto id = binding.take("id");
        binding.insert("planeToDefinition", canvasSurfaceFrame(low, high, front));
        edits.append(QJsonObject{{"kind", "setSurfaceBinding"}, {"id", id}, {"binding", binding}});
    }
    if (edits.isEmpty()) return scene;
    const auto request = QJsonDocument(QJsonObject{{"schemaVersion", 1},
        {"expectedRevision", scene.payload.value("revision")}, {"edits", edits}}).toJson(QJsonDocument::Compact);
    maker_buffer output{};
    auto result = jsonResult(m_projectApply(project, bytes(request), &output), output);
    if (!result.ok) {
        result.message.prepend(QStringLiteral("旧板面坐标修正失败："));
        return result;
    }
    result = jsonResult(m_projectScene(project, &output), output);
    // One atomic SDK transaction, in memory only. A normal user Save persists
    // it; no snapshot/render/undo callback re-runs the upgrade.
    if (result.ok) result.payload.insert("surfaceFrameUpgradeCount", edits.size());
    return result;
}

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
