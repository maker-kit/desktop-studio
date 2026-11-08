#include "app/project/project_session.h"
#include "app/project/maker_sdk_worker.h"

#include <QFileInfo>
#include <QJsonArray>

namespace cavo::project {

ProjectSession::ProjectSession(std::unique_ptr<MakerSdkPort> port, QObject *parent)
    : QObject(parent)
{
    m_sdkAvailable = port && port->available();
    m_providerName = port ? port->providerName() : QStringLiteral("maker-sdk 未配置");
    m_statusMessage = m_sdkAvailable ? QStringLiteral("maker-sdk 已连接") : m_providerName;
    m_worker = new MakerSdkWorker(std::move(port));
    m_worker->moveToThread(&m_workerThread);
    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(this, &ProjectSession::createRequested, m_worker, &MakerSdkWorker::createProject);
    connect(this, &ProjectSession::applyRequested, m_worker, &MakerSdkWorker::applyCommands);
    connect(this, &ProjectSession::camRequested, m_worker, &MakerSdkWorker::generateCam);
    connect(m_worker, &MakerSdkWorker::operationFinished,
            this, &ProjectSession::handleOperation);
    m_workerThread.start();
}

ProjectSession::~ProjectSession()
{
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker, &MakerSdkWorker::shutdown, Qt::BlockingQueuedConnection);
        m_workerThread.quit();
        m_workerThread.wait();
    }
}

bool ProjectSession::sdkAvailable() const { return m_sdkAvailable; }
QString ProjectSession::providerName() const { return m_providerName; }
QString ProjectSession::title() const { return m_title; }
qulonglong ProjectSession::revision() const { return m_revision; }
bool ProjectSession::dirty() const { return m_dirty; }
bool ProjectSession::canUndo() const { return m_undoDepth > 0; }
bool ProjectSession::canRedo() const { return m_redoDepth > 0; }
QString ProjectSession::statusMessage() const { return m_statusMessage; }

bool ProjectSession::createProject(const QString &directory)
{
    if (!m_sdkAvailable) {
        emit commandFailed(QStringLiteral("sdk_unavailable"), m_providerName);
        return false;
    }
    const auto requestId = ++m_nextRequestId;
    m_pendingKinds.insert(requestId, directory);
    setStatusMessage(QStringLiteral("正在打开 maker-sdk 工程"));
    emit createRequested(requestId, directory);
    return true;
}

bool ProjectSession::applyCommand(const QString &kind, const QJsonObject &arguments)
{
    if (!m_sdkAvailable || m_revision == 0)
        return false;
    QJsonObject request;
    if (kind == QStringLiteral("history.undo"))
        request[QStringLiteral("action")] = QStringLiteral("undoRefresh");
    else if (kind == QStringLiteral("history.redo"))
        request[QStringLiteral("action")] = QStringLiteral("redoRefresh");
    else {
        auto edit = arguments;
        edit[QStringLiteral("kind")] = kind;
        request[QStringLiteral("edits")] = QJsonArray{edit};
    }
    const auto requestId = ++m_nextRequestId;
    m_pendingKinds.insert(requestId, kind);
    setStatusMessage(QStringLiteral("正在应用工程修改"));
    emit applyRequested(requestId, m_revision, request);
    return true;
}

void ProjectSession::undo()
{
    if (!canUndo())
        return;
    applyCommand(QStringLiteral("history.undo"));
}

void ProjectSession::redo()
{
    if (!canRedo())
        return;
    applyCommand(QStringLiteral("history.redo"));
}

bool ProjectSession::generateCam(const QJsonObject &context)
{
    if (!m_sdkAvailable || m_revision == 0)
        return false;
    const auto requestId = ++m_nextRequestId;
    m_pendingKinds.insert(requestId, QStringLiteral("cam"));
    setStatusMessage(QStringLiteral("正在生成 CAM"));
    emit camRequested(requestId, m_revision, context);
    return true;
}

void ProjectSession::setStatusMessage(const QString &message)
{
    if (m_statusMessage == message)
        return;
    m_statusMessage = message;
    emit statusMessageChanged();
}

void ProjectSession::handleOperation(quint64 requestId, const QString &operation, bool ok,
                                     const QString &code, const QString &message,
                                     const QJsonObject &payload)
{
    const auto pending = m_pendingKinds.take(requestId);
    if (!ok) {
        setStatusMessage(message);
        emit commandFailed(code, message);
        return;
    }
    if (operation == QStringLiteral("create")) {
        const auto previousTitle = m_title;
        m_title = QFileInfo(pending).fileName();
        if (m_title.isEmpty())
            m_title = QStringLiteral("未命名工程");
        m_revision = payload.value(QStringLiteral("revision")).toInteger(1);
        m_undoDepth = 0;
        m_redoDepth = 0;
        m_dirty = payload.value(QStringLiteral("dirty")).toBool(false);
        if (m_title != previousTitle)
            emit titleChanged();
        emit revisionChanged();
        emit historyChanged();
        emit dirtyChanged();
        emit projectChanged(m_revision);
        setStatusMessage(QStringLiteral("工程已由 maker-sdk 打开"));
    } else if (operation == QStringLiteral("apply")) {
        m_revision = payload.value(QStringLiteral("revision")).toInteger(m_revision + 1);
        m_dirty = payload.value(QStringLiteral("dirty")).toBool(true);
        if (pending == QStringLiteral("history.undo")) {
            m_undoDepth = qMax(0, m_undoDepth - 1);
            ++m_redoDepth;
        } else if (pending == QStringLiteral("history.redo")) {
            ++m_undoDepth;
            m_redoDepth = qMax(0, m_redoDepth - 1);
        }
        emit revisionChanged();
        emit historyChanged();
        emit dirtyChanged();
        emit projectChanged(m_revision);
        setStatusMessage(QStringLiteral("修改已由 maker-sdk 原子应用"));
    } else if (operation == QStringLiteral("cam")) {
        const auto planHash = payload.value(QStringLiteral("planHash")).toString();
        emit camGenerated(payload.value(QStringLiteral("planId")).toString(planHash), planHash,
                          payload.value(QStringLiteral("physicalMachine")).toBool(false),
                          payload.value(QStringLiteral("validation")).toString());
        setStatusMessage(QStringLiteral("maker-sdk CAM 已生成"));
    }
}

} // namespace cavo::project
