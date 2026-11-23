#include "maker_sdk_adapter.h"
#include <QJsonDocument>
#include <QScopeGuard>

namespace cavo::project {

PortResult MakerSdkAdapter::startTraceImage(std::uint64_t revision, const QJsonObject &input)
{
    if (!m_project || !m_startTraceImage || !m_taskTakeJsonResult)
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持图片描摹"));
    if (m_task) return PortResult::failure("busy", QStringLiteral("已有 SDK 后台任务正在运行"));
    auto request = input;
    request.insert("schemaVersion", 1);
    request.insert("sourceRevision", qint64(revision));
    const auto data = QJsonDocument(request).toJson(QJsonDocument::Compact);
    const auto status = m_startTraceImage(m_project, bytes(data), &m_task);
    if (status != MAKER_STATUS_OK) return failure(status);
    m_taskKind = TaskKind::TraceImage;
    return PortResult::success({{"state", "running"}});
}

PortResult MakerSdkAdapter::pollTraceImage()
{
    if (!m_task || m_taskKind != TaskKind::TraceImage)
        return PortResult::failure("no_task", QStringLiteral("没有图片描摹任务"));
    maker_buffer buffer{};
    auto result = jsonResult(m_taskPoll(m_task, &buffer), buffer);
    const auto state = result.payload.value("state").toString();
    if (result.ok && (state == "running" || state == "queued")) return result;
    const auto cleanup = qScopeGuard([this] { releaseTask(); m_taskKind = TaskKind::None; });
    if (!result.ok || state != "succeeded") return result;
    result = jsonResult(m_taskTakeJsonResult(m_task, &buffer), buffer);
    if (result.ok) result.payload.insert("state", "succeeded");
    return result;
}

PortResult MakerSdkAdapter::cancelTraceImage()
{
    if (!m_task) return PortResult::success();
    if (m_taskKind != TaskKind::TraceImage)
        return PortResult::failure("busy", QStringLiteral("当前运行的不是图片描摹任务"));
    const auto status = m_taskCancel(m_task);
    return status == MAKER_STATUS_OK ? PortResult::success() : failure(status);
}

} // namespace cavo::project
