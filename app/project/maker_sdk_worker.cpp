#include "app/project/maker_sdk_worker.h"

#include <utility>

namespace cavo::project {

MakerSdkWorker::MakerSdkWorker(std::unique_ptr<MakerSdkPort> port, QObject *parent)
    : QObject(parent), m_port(std::move(port))
{
    m_camTimer = new QTimer(this);
    m_camTimer->setInterval(30);
    connect(m_camTimer, &QTimer::timeout, this, &MakerSdkWorker::pollCam);
}

void MakerSdkWorker::createProject(quint64 requestId, const QString &directory)
{
    finish(requestId, QStringLiteral("create"), m_port->createProject(directory));
}

void MakerSdkWorker::applyCommands(quint64 requestId, quint64 expectedRevision,
                                   const QJsonObject &request)
{
    finish(requestId, QStringLiteral("apply"), m_port->applyCommands(expectedRevision, request));
}

void MakerSdkWorker::snapshot(quint64 requestId)
{
    finish(requestId, QStringLiteral("snapshot"), m_port->snapshot());
}

void MakerSdkWorker::generateCam(quint64 requestId, quint64 revision, const QJsonObject &context)
{
    if (m_camRequestId != 0) {
        finish(requestId, QStringLiteral("cam"),
               PortResult::failure(QStringLiteral("busy"), QStringLiteral("已有 CAM 任务正在运行")));
        return;
    }
    const auto result = m_port->startCam(revision, context);
    if (!result.ok) {
        finish(requestId, QStringLiteral("cam"), result);
        return;
    }
    m_camRequestId = requestId;
    emit camProgress(requestId, true, 0.0);
    m_camTimer->start();
}

void MakerSdkWorker::cancelCam()
{
    m_port->cancelCam();
}

void MakerSdkWorker::shutdown()
{
    m_camTimer->stop();
    if (m_camRequestId)
        m_port->cancelCam();
    m_port.reset();
}

void MakerSdkWorker::pollCam()
{
    const auto result = m_port->pollCam();
    if (!result.ok) {
        m_camTimer->stop();
        const auto requestId = std::exchange(m_camRequestId, 0);
        finish(requestId, QStringLiteral("cam"), result);
        return;
    }
    const auto state = result.payload.value(QStringLiteral("state")).toString();
    if (state == QStringLiteral("running"))
        return;
    m_camTimer->stop();
    const auto requestId = std::exchange(m_camRequestId, 0);
    if (state == QStringLiteral("succeeded"))
        finish(requestId, QStringLiteral("cam"), result);
    else
        finish(requestId, QStringLiteral("cam"),
               PortResult::failure(state, result.payload.value(QStringLiteral("error")).toString(state)));
}

void MakerSdkWorker::finish(quint64 requestId, const QString &operation, const PortResult &result)
{
    emit operationFinished(requestId, operation, result.ok, result.code, result.message, result.payload);
}

} // namespace cavo::project
