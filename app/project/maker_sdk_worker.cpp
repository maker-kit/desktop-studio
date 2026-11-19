#include "app/project/maker_sdk_worker.h"
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QFile>
#include <QStandardPaths>
#include <QUuid>

#include <utility>

namespace cavo::project {

void MakerSdkWorker::importGltf(quint64 requestId, quint64 revision, const QString &path, const QString &mode)
{
    finish(requestId, QStringLiteral("gltf"), m_port->importGltf(revision, path, mode));
}

void MakerSdkWorker::generateFurniture(quint64 requestId, quint64 revision, const QJsonObject &request)
{
    finish(requestId, QStringLiteral("furniture"), request.contains("params")
        ? m_port->generateFurniture(revision, request.value("params").toObject())
        : m_port->generateFurnitureDesign(revision, request.value("design").toObject()));
}

void MakerSdkWorker::storeInkDrawing(quint64 requestId, quint64 revision, const QJsonObject &request,
                                     const QByteArray &source, const QByteArray &png)
{
    finish(requestId, "ink", m_port->storeInkDrawing(revision, request, source, png));
}

void MakerSdkWorker::readInkSource(quint64 requestId, quint64 revision, const QString &id)
{
    QByteArray source;
    const auto result = m_port->readInkSource(revision, id, source);
    emit inkSourceReady(requestId, revision, id, source, result.payload, result.message);
}

void MakerSdkWorker::readMesh(quint64 requestId, quint64 revision, const QString &hash)
{
    QByteArray data;
    const auto result = m_port->readAsset(revision, hash, data);
    QString error = result.message;
    auto mesh = result.ok ? MeshAsset::decode(data, error) : MeshAssetPtr{};
    emit meshReady(requestId, revision, hash, mesh, error);
}

void MakerSdkWorker::readPoints(quint64 requestId, quint64 revision, const QString &hash)
{
    QByteArray data;
    const auto result = m_port->readAsset(revision, hash, data);
    QString error = result.message;
    auto points = result.ok ? PointAsset::decode(data, error) : PointAssetPtr{};
    emit pointsReady(requestId, revision, hash, points, error);
}

void MakerSdkWorker::createNewProject(quint64 requestId, const QString &parentDirectory,
                                     const QString &name)
{
    const auto fail = [&](const QString &message) {
        finish(requestId, QStringLiteral("createNew"),
               PortResult::failure(QStringLiteral("invalid_project_path"), message));
    };
    static const QRegularExpression invalidName(QStringLiteral("[\\p{Cc}/\\\\:*?\"<>|]"));
    const auto title = name.trimmed();
    if (title.isEmpty() || title == QStringLiteral(".") || title == QStringLiteral("..")
        || title.endsWith(QLatin1Char('.')) || title.toUtf8().size() > 240
        || title.toUcs4().size() > 128
        || invalidName.match(title).hasMatch()) {
        fail(QStringLiteral("请输入有效项目名称，不能包含斜杠、冒号或控制字符"));
        return;
    }
    QDir parent(parentDirectory);
    if (!parent.isAbsolute() || parentDirectory.trimmed().isEmpty()) {
        fail(QStringLiteral("请选择有效的绝对存储目录"));
        return;
    }
    const auto root = parent.filePath(title);
    if (QFileInfo::exists(root)) {
        fail(QStringLiteral("同名工程已存在，请修改名称或存储目录"));
        return;
    }
    if (!parent.mkpath(QStringLiteral(".")) || !QFileInfo(parent.absolutePath()).isWritable()
        || !parent.mkdir(title)) {
        fail(QStringLiteral("无法在此目录创建工程，请选择可写目录"));
        return;
    }
    auto result = m_port->createNamedProject(QDir::cleanPath(root), title);
    if (result.ok)
        result.payload.insert(QStringLiteral("root"), QFileInfo(root).canonicalFilePath());
    if (!result.ok)
        parent.rmdir(title);
    finish(requestId, QStringLiteral("createNew"), result);
}

MakerSdkWorker::MakerSdkWorker(std::unique_ptr<MakerSdkPort> port, QObject *parent)
    : QObject(parent), m_port(std::move(port))
{
    m_camTimer = new QTimer(this);
    m_camTimer->setInterval(30);
    connect(m_camTimer, &QTimer::timeout, this, &MakerSdkWorker::pollCam);
    m_traceTimer = new QTimer(this);
    m_traceTimer->setInterval(30);
    connect(m_traceTimer, &QTimer::timeout, this, &MakerSdkWorker::pollTraceImage);
    m_pointsTimer = new QTimer(this);
    m_pointsTimer->setInterval(30);
    connect(m_pointsTimer, &QTimer::timeout, this, &MakerSdkWorker::pollPoints);
    m_samplingTimer = new QTimer(this);
    m_samplingTimer->setInterval(30);
    connect(m_samplingTimer, &QTimer::timeout, this, &MakerSdkWorker::pollSampling);
    m_archiveTimer = new QTimer(this);
    m_archiveTimer->setInterval(30);
    connect(m_archiveTimer, &QTimer::timeout, this, &MakerSdkWorker::pollArchive);
}

void MakerSdkWorker::createProject(quint64 requestId, const QString &directory)
{
    finish(requestId, QStringLiteral("create"), m_port->createProject(directory));
}

void MakerSdkWorker::openProject(quint64 requestId, const QString &directory)
{
    const QFileInfo info(directory);
    if (!info.isAbsolute() || !info.isDir() || info.canonicalFilePath().isEmpty()) {
        finish(requestId, QStringLiteral("open"), PortResult::failure(
            QStringLiteral("invalid_project_path"), QStringLiteral("请选择存在且可读取的工程目录")));
        return;
    }
    auto result = m_port->openProject(info.canonicalFilePath());
    if (result.ok)
        result.payload.insert(QStringLiteral("root"), info.canonicalFilePath());
    finish(requestId, QStringLiteral("open"), result);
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
    auto result = m_port->saveProject(expectedRevision);
    if (result.ok && result.payload.value("coverSupported").toBool()) {
        const auto saved = m_port->snapshot();
        if (saved.ok && saved.payload.value("revision").toInteger() == static_cast<qint64>(expectedRevision)
            && !saved.payload.value("dirty").toBool()) {
            const auto directory = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                + QStringLiteral("/covers");
            if (QDir().mkpath(directory)) {
                result.payload.insert("savedScene", saved.payload.value("scene"));
                result.payload.insert("coverOutputPath", directory + QStringLiteral("/pending-")
                    + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".png"));
            }
        }
    }
    finish(requestId, QStringLiteral("save"), result);
}

void MakerSdkWorker::setCover(quint64 requestId, const QString &root,
                               const QJsonObject &request, const QString &pngPath)
{
    const auto result = m_port->setCover(root, request, pngPath);
    QFile::remove(pngPath);
    finish(requestId, QStringLiteral("cover"), result);
}

void MakerSdkWorker::checkoutProject(quint64 requestId, quint64 expectedRevision)
{
    finish(requestId, QStringLiteral("checkout"), m_port->checkoutProject(expectedRevision));
}

void MakerSdkWorker::addText(quint64 requestId, quint64 expectedRevision, const QString &content,
                             const QString &fontPath, const QString &postscriptName, const QJsonObject &surface)
{
    finish(requestId, QStringLiteral("apply"),
           m_port->addText(expectedRevision, content, fontPath, postscriptName, surface));
}

void MakerSdkWorker::updateText(quint64 requestId, quint64 expectedRevision,
                                const QJsonObject &object, const QString &content)
{
    finish(requestId, QStringLiteral("apply"), m_port->updateText(expectedRevision, object, content));
}

void MakerSdkWorker::importImage(quint64 requestId, quint64 expectedRevision,
                                 const QString &path, const QString &mimeType,
                                 double widthMm, double heightMm, const QJsonObject &surface)
{
    finish(requestId, QStringLiteral("apply"),
           m_port->importImage(expectedRevision, path, mimeType, widthMm, heightMm, surface));
}

void MakerSdkWorker::shapeText(quint64 requestId, const QJsonObject &request)
{
    finish(requestId, QStringLiteral("text.preview"), m_port->shapeText(request));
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
    m_traceTimer->stop();
    if (m_traceRequestId) m_port->cancelTraceImage();
    m_samplingTimer->stop();
    if (m_samplingRequestId) m_port->cancelSampleMeshPoints();
    m_pointsTimer->stop();
    if (m_pointsRequestId) m_port->cancelEngravePoints();
    m_camTimer->stop();
    m_archiveTimer->stop();
    if (m_camRequestId)
        m_port->cancelCam();
    if (m_archiveRequestId)
        m_port->cancelArchive();
    m_port.reset();
}

void MakerSdkWorker::generatePoints(quint64 requestId, quint64 revision, const QJsonObject &context)
{
    if (m_pointsRequestId) {
        emit pointPreviewReady(requestId, {}, QStringLiteral("已有点集任务正在运行"));
        return;
    }
    const auto result = m_port->startEngravePoints(revision, context);
    if (!result.ok) { emit pointPreviewReady(requestId, {}, result.message); return; }
    m_pointsRequestId = requestId;
    m_pointsCancelled = false;
    m_pointsTimer->start();
}

void MakerSdkWorker::sampleMeshPoints(quint64 requestId, quint64 revision, const QJsonObject &request)
{
    if (m_samplingRequestId) {
        finish(requestId, "sampleMeshPoints", PortResult::failure("busy", QStringLiteral("已有表面采样任务正在运行")));
        return;
    }
    const auto result = m_port->startSampleMeshPoints(revision, request);
    if (!result.ok) { finish(requestId, "sampleMeshPoints", result); return; }
    m_samplingRequestId = requestId;
    m_samplingTimer->start();
}

void MakerSdkWorker::cancelSampling()
{
    if (m_samplingRequestId) m_port->cancelSampleMeshPoints();
}

void MakerSdkWorker::pollSampling()
{
    auto result = m_port->pollSampleMeshPoints();
    const auto state = result.payload.value("state").toString();
    if (result.ok && (state == "running" || state == "queued")) return;
    m_samplingTimer->stop();
    const auto request = std::exchange(m_samplingRequestId, 0);
    if (result.ok && state != "succeeded")
        result = PortResult::failure(state, result.payload.value("error").toString(state));
    // A cancellation may arrive after commit; the successful mutation still belongs in history.
    finish(request, "sampleMeshPoints", result);
}

void MakerSdkWorker::cancelPoints()
{
    if (!m_pointsRequestId) return;
    m_pointsCancelled = true;
    m_port->cancelEngravePoints();
}

void MakerSdkWorker::pollPoints()
{
    EngravePreviewPtr preview;
    const auto result = m_port->pollEngravePoints(preview);
    const auto state = result.payload.value("state").toString();
    if (result.ok && (state == "running" || state == "queued")) return;
    m_pointsTimer->stop();
    const auto requestId = std::exchange(m_pointsRequestId, 0);
    QString error = result.message;
    if (m_pointsCancelled) { preview.reset(); error = QStringLiteral("点预览已取消"); }
    else if (!preview && error.isEmpty()) error = result.payload.value("error").toString(state);
    emit pointPreviewReady(requestId, std::move(preview), error);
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
    if (state == QStringLiteral("running") || state == QStringLiteral("queued"))
        return;
    m_camTimer->stop();
    const auto requestId = std::exchange(m_camRequestId, 0);
    if (state == QStringLiteral("succeeded"))
        finish(requestId, QStringLiteral("cam"), result);
    else
        finish(requestId, QStringLiteral("cam"),
               PortResult::failure(state, result.payload.value(QStringLiteral("error")).toString(state)));
}

void MakerSdkWorker::traceImage(quint64 requestId, quint64 revision, const QJsonObject &request)
{
    if (m_traceRequestId) {
        finish(requestId, "traceImage", PortResult::failure("busy", QStringLiteral("已有图片描摹任务正在运行")));
        return;
    }
    const auto result = m_port->startTraceImage(revision, request);
    if (!result.ok) { finish(requestId, "traceImage", result); return; }
    m_traceRequestId = requestId;
    m_traceCancelled = false;
    m_traceTimer->start();
}

void MakerSdkWorker::cancelTraceImage()
{
    if (!m_traceRequestId) return;
    m_traceCancelled = true;
    m_port->cancelTraceImage();
}

void MakerSdkWorker::pollTraceImage()
{
    auto result = m_port->pollTraceImage();
    const auto state = result.payload.value("state").toString();
    if (result.ok && (state == "running" || state == "queued")) return;
    m_traceTimer->stop();
    const auto request = std::exchange(m_traceRequestId, 0);
    if (m_traceCancelled) result = PortResult::failure("cancelled", QStringLiteral("已取消提取轮廓"));
    else if (result.ok && state != "succeeded")
        result = PortResult::failure(state, result.payload.value("error").toString(state));
    finish(request, "traceImage", result);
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
