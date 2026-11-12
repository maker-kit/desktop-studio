#include "app/project/maker_sdk_adapter.h"
#include <QJsonDocument>
#include <QScopeGuard>

namespace cavo::project {

PortResult MakerSdkAdapter::startEngravePoints(std::uint64_t revision, const QJsonObject &context)
{
    if (!m_project || !m_startEngravePoints)
        return PortResult::failure("unsupported", QStringLiteral("当前工程或 SDK 不支持点集预览"));
    if (m_task) return PortResult::failure("busy", QStringLiteral("已有后台任务正在运行"));
    m_pointRequest = context;
    m_pointRequest.insert("schemaVersion", 1);
    m_pointRequest.insert("sourceRevision", qint64(revision));
    auto request = m_pointRequest;
    request.remove("assetHash");
    const auto data = QJsonDocument(request).toJson(QJsonDocument::Compact);
    const auto status = m_startEngravePoints(m_project, bytes(data), &m_task);
    if (status != MAKER_STATUS_OK) return failure(status);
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
