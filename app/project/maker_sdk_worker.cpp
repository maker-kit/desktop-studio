#include "app/project/maker_sdk_worker.h"

#include <utility>

namespace cavo::project {

MakerSdkWorker::MakerSdkWorker(std::unique_ptr<MakerSdkPort> port, QObject *parent)
    : QObject(parent), m_port(std::move(port))
{
    m_camTimer = new QTimer(this);
    m_camTimer->setInterval(30);
    connect(m_camTimer, &QTimer::timeout, this, &MakerSdkWorker::pollCam);
    m_archiveTimer = new QTimer(this);
    m_archiveTimer->setInterval(30);
    connect(m_archiveTimer, &QTimer::timeout, this, &MakerSdkWorker::pollArchive);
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

void MakerSdkWorker::checkProject(quint64 requestId)
{
    finish(requestId, QStringLiteral("check"), m_port->checkProject());
}

void MakerSdkWorker::refreshProject(quint64 requestId, quint64 expectedRevision,
                                    const QString &workspaceBaseToken)
{
    finish(requestId, QStringLiteral("refresh"),
           m_port->refreshProject(expectedRevision, workspaceBaseToken));
}

void MakerSdkWorker::saveProject(quint64 requestId, quint64 expectedRevision)
{
    finish(requestId, QStringLiteral("save"), m_port->saveProject(expectedRevision));
}

void MakerSdkWorker::checkoutProject(quint64 requestId, quint64 expectedRevision)
{
    finish(requestId, QStringLiteral("checkout"), m_port->checkoutProject(expectedRevision));
}

void MakerSdkWorker::addText(quint64 requestId, quint64 expectedRevision, const QString &content,
                             const QString &fontPath, const QString &postscriptName)
{
    finish(requestId, QStringLiteral("apply"),
           m_port->addText(expectedRevision, content, fontPath, postscriptName));
}

void MakerSdkWorker::updateText(quint64 requestId, quint64 expectedRevision,
                                const QJsonObject &object, const QString &content)
{
    finish(requestId, QStringLiteral("apply"), m_port->updateText(expectedRevision, object, content));
}

void MakerSdkWorker::importImage(quint64 requestId, quint64 expectedRevision,
                                 const QString &path, const QString &mimeType,
                                 double widthMm, double heightMm)
{
    finish(requestId, QStringLiteral("apply"),
           m_port->importImage(expectedRevision, path, mimeType, widthMm, heightMm));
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

void MakerSdkWorker::exportArchive(quint64 requestId, const QString &destination)
{
    if (m_archiveRequestId != 0) {
        finish(requestId, QStringLiteral("export"),
               PortResult::failure(QStringLiteral("busy"), QStringLiteral("已有归档任务正在运行")));
        return;
    }
    const auto result = m_port->startExportArchive(destination);
    if (!result.ok) {
        finish(requestId, QStringLiteral("export"), result);
        return;
    }
    m_archiveRequestId = requestId;
    m_archiveTimer->start();
}

void MakerSdkWorker::importArchive(quint64 requestId, const QString &archive, const QString &root)
{
    if (m_archiveRequestId != 0) {
        finish(requestId, QStringLiteral("import"),
               PortResult::failure(QStringLiteral("busy"), QStringLiteral("已有归档任务正在运行")));
        return;
    }
    const auto result = m_port->startImportArchive(archive, root);
    if (!result.ok) {
        finish(requestId, QStringLiteral("import"), result);
        return;
    }
    m_archiveRequestId = requestId;
    m_archiveTimer->start();
}

void MakerSdkWorker::cancelArchive()
{
    m_port->cancelArchive();
}

void MakerSdkWorker::shutdown()
{
    m_camTimer->stop();
    m_archiveTimer->stop();
    if (m_camRequestId)
        m_port->cancelCam();
    if (m_archiveRequestId)
        m_port->cancelArchive();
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

void MakerSdkWorker::pollArchive()
{
    const auto result = m_port->pollArchive();
    if (!result.ok) {
        m_archiveTimer->stop();
        const auto requestId = std::exchange(m_archiveRequestId, 0);
        finish(requestId, QStringLiteral("archive"), result);
        return;
    }
    const auto state = result.payload.value(QStringLiteral("state")).toString();
    if (state == QStringLiteral("running") || state == QStringLiteral("queued"))
        return;
    m_archiveTimer->stop();
    const auto requestId = std::exchange(m_archiveRequestId, 0);
    if (state == QStringLiteral("succeeded")) {
        const auto operation = result.payload.value(QStringLiteral("operation")).toString();
        finish(requestId, operation == QStringLiteral("importArchive")
                              ? QStringLiteral("import") : QStringLiteral("export"), result);
    } else {
        finish(requestId, QStringLiteral("archive"),
               PortResult::failure(state, result.payload.value(QStringLiteral("error")).toString(state)));
    }
}

void MakerSdkWorker::finish(quint64 requestId, const QString &operation, const PortResult &result)
{
    emit operationFinished(requestId, operation, result.ok, result.code, result.message, result.payload);
}

} // namespace cavo::project
