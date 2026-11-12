#include "app/project/maker_sdk_adapter.h"
#include <QJsonDocument>
#include <QJsonArray>
#include <QScopeGuard>

namespace cavo::project {

PortResult MakerSdkAdapter::startEngravePoints(std::uint64_t revision, const QJsonObject &context)
{
    if (!m_project || !m_startEngravePoints)
        return PortResult::failure("unsupported", QStringLiteral("当前工程或 SDK 不支持点集预览"));
    if (m_task) return PortResult::failure("busy", QStringLiteral("已有后台任务正在运行"));
    auto resolved = context;
    QJsonObject request{{"schemaVersion", 1}, {"sourceRevision", qint64(revision)}};
    if (context.contains("setupId")) {
        const auto current = snapshot();
        if (!current.ok) return current;
        if (current.payload.value("revision").toInteger(-1) != qint64(revision))
            return PortResult::failure("revision_conflict", QStringLiteral("源工程已变化，请重新生成点预览"));
        const auto space = current.payload.value("scene").toObject().value("space3d").toObject();
        QJsonObject setup, node, definition;
        for (const auto &value : space.value("pointEngravingSetups").toArray())
            if (value.toObject().value("id") == context.value("setupId")) setup = value.toObject();
        for (const auto &value : space.value("nodes").toArray())
            if (value.toObject().value("id") == setup.value("nodeId")) node = value.toObject();
        for (const auto &value : space.value("definitions").toArray())
            if (value.toObject().value("id") == node.value("definitionId")) definition = value.toObject();
        if (setup.isEmpty() || node.isEmpty() || definition.value("kind").toString() != "pointSet")
            return PortResult::failure("invalid_setup", QStringLiteral("未找到材料设置对应的点集"));
        resolved = {{"setupId", setup.value("id")}, {"nodeId", node.value("id")},
            {"assetHash", definition.value("assetHash")}, {"materialBoundsMm", setup.value("materialBoundsMm")},
            {"marginMm", setup.value("marginMm")}};
        for (auto it = resolved.begin(); it != resolved.end(); ++it)
            if (context.contains(it.key()) && context.value(it.key()) != it.value())
                return PortResult::failure("revision_conflict", QStringLiteral("材料设置已变化，请重新生成点预览"));
        request.insert("setupId", setup.value("id"));
    } else {
        request = context;
        request.remove("assetHash");
        request.insert("schemaVersion", 1);
        request.insert("sourceRevision", qint64(revision));
    }
    resolved.insert("sourceRevision", qint64(revision));
    const auto data = QJsonDocument(request).toJson(QJsonDocument::Compact);
    const auto status = m_startEngravePoints(m_project, bytes(data), &m_task);
    if (status != MAKER_STATUS_OK) return failure(status);
    m_pointRequest = resolved;
    m_taskKind = TaskKind::EngravePoints;
    return PortResult::success({{"state", "running"}});
}

PortResult MakerSdkAdapter::pollEngravePoints(EngravePreviewPtr &preview)
{
    preview.reset();
    if (!m_task || m_taskKind != TaskKind::EngravePoints)
        return PortResult::failure("no_task", QStringLiteral("没有点集任务"));
    maker_buffer buffer{};
    auto result = jsonResult(m_taskPoll(m_task, &buffer), buffer);
    const auto state = result.payload.value("state").toString();
    if (result.ok && (state == "running" || state == "queued")) return result;
    const auto cleanup = qScopeGuard([&] { releaseTask(); m_taskKind = TaskKind::None; m_pointRequest = {}; });
    if (!result.ok || state != "succeeded") return result;
    if (result.payload.value("stale").toBool() || result.payload.value("operation").toString() != "engravePoints")
        return PortResult::failure("stale", QStringLiteral("源工程已变化，请重新生成点预览"));
    auto plan = jsonResult(m_taskTakePlan(m_task, &buffer), buffer);
    if (!plan.ok) return plan;
    if (plan.payload.value("planHash") != result.payload.value("planHash")
        || plan.payload.value("sourceRevision") != result.payload.value("sourceRevision")
        || plan.payload.value("setupId") != result.payload.value("setupId")
        || plan.payload.value("pointCount") != result.payload.value("pointCount"))
        return PortResult::failure("preview_mismatch", QStringLiteral("点任务与计划不一致"));
    QByteArray sequence;
    const auto read = readTaskReader(m_taskTakePreviewReader, sequence, 128LL * 1024 * 1024);
    if (!read.ok) return read;
    QString error;
    preview = EngravePreview::decode(sequence, plan.payload, m_pointRequest, error);
    if (!preview) return PortResult::failure("preview_mismatch", error);
    return result;
}

PortResult MakerSdkAdapter::cancelEngravePoints()
{
    if (!m_task) return PortResult::success();
    if (m_taskKind != TaskKind::EngravePoints)
        return PortResult::failure("busy", QStringLiteral("当前运行的不是点集任务"));
    const auto status = m_taskCancel(m_task);
    return status == MAKER_STATUS_OK ? PortResult::success() : failure(status);
}

} // namespace cavo::project
