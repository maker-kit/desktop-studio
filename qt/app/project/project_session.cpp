#include "app/project/project_session.h"
#include "app/project/surface_binding.h"
#include "app/project/maker_sdk_worker.h"

#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QJsonArray>
#include <QScopeGuard>
#include <QUrl>
#include <utility>

namespace cavo::project {

QJsonObject ProjectSession::currentFurnitureRequest() const
{
    const auto selectors = m_scene3dCapabilities.value("parametricFurniture").toObject()
        .value("requestSelectors").toArray();
    const auto definitions = space3d().value("definitions").toArray();
    for (const auto &value : definitions) {
        const auto generator = value.toObject().value("extensions").toObject().value("generator").toObject();
        if (!generator.value("params").isObject()) continue;
        for (const auto &entry : selectors) {
            const auto selector = entry.toObject();
            if (selector.value("id") != generator.value("id") || selector.value("version") != generator.value("version"))
                continue;
            const auto field = selector.value("field").toString();
            auto params = generator.value("params").toObject();
            if (field == "params") return {{field, params}};
            if (field == "design" && selector.value("kind").isString()) {
                params.insert("kind", selector.value("kind"));
                return {{field, params}};
            }
        }
    }
    return {};
}

ProjectSession::ProjectSession(std::unique_ptr<MakerSdkPort> port, QObject *parent)
    : QObject(parent)
{
    m_sdkAvailable = port && port->available();
    m_scene3dCapabilities = port ? port->scene3dCapabilities() : QJsonObject{};
    m_providerName = port ? port->providerName() : QStringLiteral("maker-sdk 未配置");
    m_statusMessage = m_sdkAvailable ? QStringLiteral("maker-sdk 已连接") : m_providerName;
    m_worker = new MakerSdkWorker(std::move(port));
    m_worker->moveToThread(&m_workerThread);
    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(this, &ProjectSession::createRequested, m_worker, &MakerSdkWorker::createProject);
    connect(this, &ProjectSession::openRequested, m_worker, &MakerSdkWorker::openProject);
    connect(this, &ProjectSession::createNewRequested, m_worker, &MakerSdkWorker::createNewProject);
    connect(this, &ProjectSession::applyRequested, m_worker, &MakerSdkWorker::applyCommands);
    connect(this, &ProjectSession::snapshotRequested, m_worker, &MakerSdkWorker::snapshot);
    connect(this, &ProjectSession::checkRequested, m_worker, &MakerSdkWorker::checkProject);
    connect(this, &ProjectSession::refreshRequested, m_worker, &MakerSdkWorker::refreshProject);
    connect(this, &ProjectSession::saveRequested, m_worker, &MakerSdkWorker::saveProject);
    connect(this, &ProjectSession::coverRequested, m_worker, &MakerSdkWorker::setCover);
    connect(this, &ProjectSession::checkoutRequested, m_worker, &MakerSdkWorker::checkoutProject);
    connect(this, &ProjectSession::textRequested, m_worker, &MakerSdkWorker::addText);
    connect(this, &ProjectSession::textUpdateRequested, m_worker, &MakerSdkWorker::updateText);
    connect(this, &ProjectSession::textPreviewRequested, m_worker, &MakerSdkWorker::shapeText);
    connect(this, &ProjectSession::imageRequested, m_worker, &MakerSdkWorker::importImage);
    connect(this, &ProjectSession::imageTraceRequested, m_worker, &MakerSdkWorker::traceImage);
    connect(this, &ProjectSession::imageTraceCancelRequested, m_worker, &MakerSdkWorker::cancelTraceImage);
    connect(this, &ProjectSession::revisionChanged, this, &ProjectSession::invalidateImageTrace);
    connect(this, &ProjectSession::projectRootChanged, this, &ProjectSession::invalidateImageTrace);
    connect(this, &ProjectSession::gltfRequested, m_worker, &MakerSdkWorker::importGltf);
    connect(this, &ProjectSession::furnitureRequested, m_worker, &MakerSdkWorker::generateFurniture);
    connect(this, &ProjectSession::meshRequested, m_worker, &MakerSdkWorker::readMesh);
    connect(this, &ProjectSession::pointsRequested, m_worker, &MakerSdkWorker::readPoints);
    connect(this, &ProjectSession::pointPreviewRequested, m_worker, &MakerSdkWorker::generatePoints);
    connect(this, &ProjectSession::meshSamplingRequested, m_worker, &MakerSdkWorker::sampleMeshPoints);
    connect(this, &ProjectSession::inkStoreRequested, m_worker, &MakerSdkWorker::storeInkDrawing);
    connect(this, &ProjectSession::inkSourceRequested, m_worker, &MakerSdkWorker::readInkSource);
    connect(m_worker, &MakerSdkWorker::inkSourceReady, this,
        [this](quint64 requestId, quint64 revision, const QString &id, const QByteArray &source,
               const QJsonObject &payload, const QString &message) {
            const auto request = m_assetRequests.take(requestId);
            if (request.root != m_projectRoot || request.revision != m_revision
                || revision != request.revision || id != request.hash) return;
            emit inkSourceReady(requestId, revision, id, source, payload, message);
        });
    connect(m_worker, &MakerSdkWorker::pointPreviewReady, this,
        [this](quint64 requestId, EngravePreviewPtr preview, const QString &message) {
            const auto request = m_previewRequests.take(requestId);
            m_pendingKinds.remove(requestId);
            emit busyChanged();
            const bool current = request.root == m_projectRoot && request.revision == m_revision;
            emit pointPreviewReady(requestId, current ? preview : EngravePreviewPtr{},
                current ? message : QStringLiteral("源工程已变化，请重新生成点预览"));
        });
    connect(m_worker, &MakerSdkWorker::meshReady, this,
        [this](quint64 requestId, quint64 revision, const QString &hash, MeshAssetPtr mesh, const QString &message) {
            const auto request = m_assetRequests.take(requestId);
            if (request.root != m_projectRoot || request.revision != m_revision
                || revision != request.revision || hash != request.hash) return;
            emit meshReady(requestId, revision, hash, mesh, message);
        });
    connect(m_worker, &MakerSdkWorker::pointsReady, this,
        [this](quint64 requestId, quint64 revision, const QString &hash, PointAssetPtr points, const QString &message) {
            const auto request = m_assetRequests.take(requestId);
            if (request.root != m_projectRoot || request.revision != m_revision
                || revision != request.revision || hash != request.hash) return;
            emit pointsReady(requestId, revision, hash, points, message);
        });
    connect(this, &ProjectSession::camRequested, m_worker, &MakerSdkWorker::generateCam);
    connect(this, &ProjectSession::camCancelRequested, m_worker, &MakerSdkWorker::cancelCam);
    connect(this, &ProjectSession::exportRequested, m_worker, &MakerSdkWorker::exportArchive);
    connect(this, &ProjectSession::importRequested, m_worker, &MakerSdkWorker::importArchive);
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
    for (const auto &path : std::as_const(m_coverOutputs))
        QFile::remove(path);
}

bool ProjectSession::sdkAvailable() const { return m_sdkAvailable; }
QString ProjectSession::providerName() const { return m_providerName; }
QString ProjectSession::title() const { return m_title; }
QString ProjectSession::projectRoot() const { return m_projectRoot; }
qulonglong ProjectSession::revision() const { return m_revision; }
bool ProjectSession::dirty() const { return m_dirty; }
bool ProjectSession::canUndo() const { return m_undoDepth > 0; }
bool ProjectSession::canRedo() const { return m_redoDepth > 0; }
QString ProjectSession::statusMessage() const { return m_statusMessage; }
QString ProjectSession::workspaceState() const { return m_workspaceState; }

QVariantList ProjectSession::sceneObjects() const
{
    return sceneObjectsFor(m_scene);
}

QVariantList ProjectSession::sceneObjectsFor(const QJsonObject &scene) const
{
    QVariantList result;
    for (const auto &value : scene.value(QStringLiteral("objects")).toArray()) {
        auto object = value.toObject().toVariantMap();
        const auto kind = object.value(QStringLiteral("kind")).toString();
        if (kind == QStringLiteral("path"))
            object.insert(QStringLiteral("pathData"), object.value(QStringLiteral("d")));
        else if (kind == QStringLiteral("text")) {
            object.insert(QStringLiteral("pathData"), object.value(QStringLiteral("outlineD")));
            const auto hash = object.value(QStringLiteral("fontRef")).toMap().value(QStringLiteral("assetHash")).toString();
            if (!hash.isEmpty())
                object.insert(QStringLiteral("fontSource"), QUrl::fromLocalFile(m_projectRoot + QStringLiteral("/assets/") + hash));
        }
        else if (kind == QStringLiteral("image")) {
            const auto hash = object.value(QStringLiteral("assetHash")).toString();
            if (!m_projectRoot.isEmpty() && !hash.isEmpty()) {
                object.insert(QStringLiteral("assetSource"),
                              QUrl::fromLocalFile(m_projectRoot + QStringLiteral("/assets/") + hash));
            }
        }
        result.append(object);
    }
    return result;
}

QVariantMap ProjectSession::sceneCanvas() const
{
    return m_scene.value(QStringLiteral("canvas")).toObject().toVariantMap();
}

bool ProjectSession::busy() const { return !m_pendingKinds.isEmpty(); }

bool ProjectSession::importGltf(const QString &path, const QString &mode)
{
    if (!m_sdkAvailable || !m_revision || busy() || path.isEmpty()) return false;
    if (!m_scene3dCapabilities.value("gltfImport").toBool()) {
        emit commandFailed(QStringLiteral("unsupported"), QStringLiteral("当前 SDK 不支持 GLB/glTF 导入"));
        return false;
    }
    if (mode != "strict" && (mode != "geometryOnly" || !m_scene3dCapabilities
            .value("gltfImportModes").toArray().contains(mode))) {
        emit commandFailed(QStringLiteral("unsupported"), QStringLiteral("当前 SDK 不支持所选模型导入模式"));
        return false;
    }
    m_gltfImportWarnings = {};
    emit gltfImportWarningsChanged();
    const auto requestId = beginOperation(QStringLiteral("gltf"));
    setStatusMessage(QStringLiteral("正在通过 maker-sdk 导入三维模型"));
    emit gltfRequested(requestId, m_revision, path, mode);
    return true;
}

bool ProjectSession::generateFurniture(quint64 sourceRevision, const QJsonObject &params)
{
    return generateFurnitureRequest(sourceRevision, {{"params", params}});
}

bool ProjectSession::generateFurnitureDesign(quint64 sourceRevision, const QJsonObject &design)
{
    return generateFurnitureRequest(sourceRevision, {{"design", design}});
}

bool ProjectSession::generateFurnitureRequest(quint64 sourceRevision, const QJsonObject &request)
{
    if (!m_sdkAvailable || !m_revision || sourceRevision != m_revision || busy()) return false;
    if (m_scene3dCapabilities.value("parametricFurniture").toObject().isEmpty()) {
        emit commandFailed("unsupported", QStringLiteral("当前 SDK 不支持家具参数生成"));
        return false;
    }
    const auto requestId = beginOperation("furniture");
    setStatusMessage(QStringLiteral("正在通过 maker-sdk 重新生成板件"));
    emit furnitureRequested(requestId, sourceRevision, request);
    return true;
}

quint64 ProjectSession::requestMesh(const QString &hash)
{
    if (!m_sdkAvailable || !m_revision || m_sceneRevision != m_revision || hash.isEmpty()) return 0;
    const auto requestId = ++m_nextRequestId;
    m_assetRequests.insert(requestId, {m_projectRoot, m_revision, hash});
    emit meshRequested(requestId, m_revision, hash);
    return requestId;
}

quint64 ProjectSession::requestPointPreview(const QJsonObject &context)
{
    if (!m_sdkAvailable || !m_revision || m_sceneRevision != m_revision || busy()) return 0;
    const auto requestId = beginOperation(QStringLiteral("points.preview"));
    m_previewRequests.insert(requestId, {m_projectRoot, m_revision, context.value("assetHash").toString()});
    emit pointPreviewRequested(requestId, m_revision, context);
    return requestId;
}

void ProjectSession::cancelPointPreview()
{
    QMetaObject::invokeMethod(m_worker, &MakerSdkWorker::cancelPoints, Qt::QueuedConnection);
}

quint64 ProjectSession::sampleMeshPoints(const QJsonObject &request)
{
    if (!m_sdkAvailable || !m_revision || m_sceneRevision != m_revision || busy()
        || !m_scene3dCapabilities.value("meshSurfaceSampling").toObject().value("checkpointed").toBool()) return 0;
    const auto id = beginOperation("sampleMeshPoints");
    setStatusMessage(QStringLiteral("正在生成模型表面候选点"));
    emit meshSamplingRequested(id, m_revision, request);
    return id;
}

void ProjectSession::cancelMeshSampling()
{
    QMetaObject::invokeMethod(m_worker, &MakerSdkWorker::cancelSampling, Qt::QueuedConnection);
}

quint64 ProjectSession::storeInkDrawing(quint64 revision, const QJsonObject &request,
                                       const QByteArray &source, const QByteArray &png)
{
    if (!m_sdkAvailable || !revision || revision != m_revision || m_sceneRevision != m_revision || busy()) return 0;
    const auto id = beginOperation("ink");
    emit inkStoreRequested(id, revision, request, source, png);
    return id;
}

quint64 ProjectSession::requestInkSource(const QString &id)
{
    if (!m_sdkAvailable || !m_revision || m_sceneRevision != m_revision || busy() || id.isEmpty()) return 0;
    const auto request = ++m_nextRequestId;
    m_assetRequests.insert(request, {m_projectRoot, m_revision, id});
    emit inkSourceRequested(request, m_revision, id);
    return request;
}

quint64 ProjectSession::requestPoints(const QString &hash)
{
    if (!m_sdkAvailable || !m_revision || m_sceneRevision != m_revision || hash.isEmpty()) return 0;
    const auto requestId = ++m_nextRequestId;
    m_assetRequests.insert(requestId, {m_projectRoot, m_revision, hash});
    emit pointsRequested(requestId, m_revision, hash);
    return requestId;
}

quint64 ProjectSession::beginOperation(const QString &kind, const QString &hostRequestId)
{
    const bool wasBusy = busy();
    const auto requestId = ++m_nextRequestId;
    m_pendingKinds.insert(requestId, kind);
    if (!hostRequestId.isEmpty())
        m_hostRequests.insert(requestId, hostRequestId);
    if (!wasBusy)
        emit busyChanged();
    return requestId;
}

bool ProjectSession::createProject(const QString &directory)
{
    if (!m_sdkAvailable) {
        emit commandFailed(QStringLiteral("sdk_unavailable"), m_providerName);
        return false;
    }
    const auto requestId = beginOperation(directory);
    setStatusMessage(QStringLiteral("正在打开 maker-sdk 工程"));
    emit createRequested(requestId, directory);
    return true;
}

bool ProjectSession::openProject(const QString &directory)
{
    if (!m_sdkAvailable || busy())
        return false;
    const auto requestId = beginOperation(directory);
    setStatusMessage(QStringLiteral("正在校验并打开工程目录"));
    emit openRequested(requestId, directory);
    return true;
}

bool ProjectSession::createNewProject(const QString &parentDirectory, const QString &name)
{
    if (!m_sdkAvailable || busy()) {
        emit projectCreationFailed(QStringLiteral("工程服务未就绪，请稍后重试"));
        return false;
    }
    const auto root = QDir::cleanPath(QDir(parentDirectory).filePath(name.trimmed()));
    const auto requestId = beginOperation(root);
    setStatusMessage(QStringLiteral("正在创建工程"));
    emit createNewRequested(requestId, parentDirectory, name);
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
    const auto requestId = beginOperation(kind);
    setStatusMessage(QStringLiteral("正在应用工程修改"));
    emit applyRequested(requestId, m_revision, request);
    return true;
}

bool ProjectSession::addObject(const QJsonObject &object, const QJsonObject &surface)
{
    if (!m_sdkAvailable || !m_revision || busy() || m_sceneRevision != m_revision) return false;
    const auto request = beginOperation("addObject");
    emit applyRequested(request, m_revision, {{"edits", objectCreationEdits(object, surface)}});
    return true;
}

bool ProjectSession::deleteObject(const QString &id)
{
    if (!m_sdkAvailable || !m_revision || busy() || m_sceneRevision != m_revision || id.isEmpty()) return false;
    QJsonArray edits;
    for (const auto &value : space3d().value("surfaceBindings").toArray()) {
        auto binding = value.toObject();
        const auto bindingId = binding.take("id");
        const auto oldIds = binding.value("objectIds").toArray();
        if (!oldIds.contains(id)) continue;
        QJsonArray ids;
        for (const auto &objectId : oldIds) if (objectId != id) ids.append(objectId);
        binding.insert("objectIds", ids);
        edits.append(QJsonObject{{"kind", "setSurfaceBinding"}, {"id", bindingId},
            {"binding", ids.isEmpty() ? QJsonValue::Null : QJsonValue(binding)}});
    }
    edits.append(QJsonObject{{"kind", "deleteObjects"}, {"ids", QJsonArray{id}}});
    const auto request = beginOperation("deleteObjects");
    emit applyRequested(request, m_revision, {{"edits", edits}});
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
    if (!m_sdkAvailable || m_revision == 0 || busy() || m_sceneRevision != m_revision)
        return false;
    const auto requestId = beginOperation(QStringLiteral("cam"));
    setStatusMessage(QStringLiteral("正在生成 CAM"));
    emit camRequested(requestId, m_revision, context);
    return true;
}

bool ProjectSession::saveProject()
{
    if (!m_sdkAvailable || m_revision == 0 || busy())
        return false;
    const auto requestId = beginOperation(QStringLiteral("save"));
    setStatusMessage(QStringLiteral("正在原子保存工程"));
    emit saveRequested(requestId, m_revision);
    return true;
}

bool ProjectSession::renameProject(const QString &title)
{
    return m_titleSupported && !busy() && validProjectTitle(title)
        && applyCommand(QStringLiteral("setProjectTitle"), {{"title", title}});
}

bool ProjectSession::validProjectTitle(const QString &title) const
{
    const auto characters = title.trimmed().toUcs4();
    if (characters.isEmpty() || characters.size() > 128)
        return false;
    for (const auto character : characters)
        if (QChar::category(character) == QChar::Other_Control)
            return false;
    return true;
}

void ProjectSession::completeCoverCapture(quint64 captureId, bool success)
{
    const auto path = m_coverOutputs.take(captureId);
    if (path.isEmpty())
        return;
    const bool current = captureId == m_coverCaptureId && m_projectRoot == m_coverRoot
        && m_revision == m_coverRevision && !m_dirty && m_savedHeadToken == m_coverToken;
    if (!current || !success) {
        QFile::remove(path);
        if (captureId == m_coverCaptureId) {
            if (current && !success)
                emit coverFailed(QStringLiteral("工程已保存，作品封面生成失败"));
            cancelCover();
        }
        return;
    }
    emit coverRequested(captureId, m_coverRoot,
        {{"schemaVersion", 1}, {"sourceRevision", static_cast<qint64>(m_coverRevision)},
         {"sourceHeadToken", m_coverToken}, {"capture", QJsonObject{{"kind", "2d"}, {"scope", "completeArtwork"}}}}, path);
}

void ProjectSession::cancelCover()
{
    if (!m_coverCaptureId)
        return;
    m_coverCaptureId = 0;
    emit coverFinished();
}

void ProjectSession::acceptMetadata(const QJsonObject &payload)
{
    if (!payload.contains("projectTitle"))
        return;
    auto title = payload.value("projectTitle").toString();
    if (title.isEmpty()) title = QFileInfo(m_projectRoot).fileName();
    const bool changed = m_title != title || !m_titleSupported;
    m_title = title;
    m_titleSupported = true;
    if (changed) emit titleChanged();
}

void ProjectSession::acceptCapabilities(const QJsonObject &payload)
{
    QStringList styles;
    for (const auto &style : payload.value("supportedBorderStyles").toArray())
        styles.append(style.toString());
    const auto scene3d = payload.value("scene3dCapabilities").toObject();
    if (m_supportedBorderStyles == styles && m_scene3dCapabilities == scene3d) return;
    m_supportedBorderStyles = styles;
    m_scene3dCapabilities = scene3d;
    emit capabilitiesChanged();
}

bool ProjectSession::checkWorkspace()
{
    if (!m_sdkAvailable || m_revision == 0)
        return false;
    const auto requestId = beginOperation(QStringLiteral("check"));
    setStatusMessage(QStringLiteral("正在检查 AI 工作区"));
    emit checkRequested(requestId);
    return true;
}

bool ProjectSession::checkoutWorkspace()
{
    if (!m_sdkAvailable || m_revision == 0)
        return false;
    const auto requestId = beginOperation(QStringLiteral("checkout"));
    setStatusMessage(QStringLiteral("正在向 AI 工作区签出当前修订"));
    emit checkoutRequested(requestId, m_revision);
    return true;
}

bool ProjectSession::refreshWorkspace()
{
    if (!m_sdkAvailable || m_revision == 0 || m_workspaceBaseToken.isEmpty())
        return false;
    const auto requestId = beginOperation(QStringLiteral("refresh"));
    setStatusMessage(QStringLiteral("正在从 AI 工作区刷新工程"));
    emit refreshRequested(requestId, m_revision, m_workspaceBaseToken);
    return true;
}

bool ProjectSession::exportArchive(const QString &destination)
{
    if (!m_sdkAvailable || m_revision == 0 || destination.isEmpty())
        return false;
    const auto requestId = beginOperation(destination);
    setStatusMessage(QStringLiteral("正在导出工程归档"));
    emit exportRequested(requestId, destination);
    return true;
}

bool ProjectSession::importArchive(const QString &archive, const QString &root)
{
    if (!m_sdkAvailable || archive.isEmpty() || root.isEmpty())
        return false;
    const auto requestId = beginOperation(root);
    setStatusMessage(QStringLiteral("正在校验并导入社区工程"));
    emit importRequested(requestId, archive, root);
    return true;
}

bool ProjectSession::addText(const QString &content, const QString &fontPath,
                             const QString &postscriptName, const QJsonObject &surface)
{
    if (!m_sdkAvailable || m_revision == 0 || content.trimmed().isEmpty()
        || fontPath.isEmpty() || postscriptName.isEmpty())
        return false;
    const auto requestId = beginOperation(QStringLiteral("text.add"));
    setStatusMessage(QStringLiteral("正在通过 maker-sdk 生成文字轮廓"));
    emit textRequested(requestId, m_revision, content, fontPath, postscriptName, surface);
    return true;
}

bool ProjectSession::updateText(const QJsonObject &object, const QString &content)
{
    if (!m_sdkAvailable || m_revision == 0 || content.trimmed().isEmpty()
        || object.value(QStringLiteral("kind")).toString() != QStringLiteral("text"))
        return false;
    const auto requestId = beginOperation(QStringLiteral("text.update"));
    setStatusMessage(QStringLiteral("正在更新文字轮廓"));
    emit textUpdateRequested(requestId, m_revision, object, content);
    return true;
}

bool ProjectSession::importImage(const QString &path, const QString &mimeType,
                                 double widthMm, double heightMm, const QJsonObject &surface)
{
    if (!m_sdkAvailable || m_revision == 0 || path.isEmpty() || mimeType.isEmpty()
        || widthMm <= 0.0 || heightMm <= 0.0)
        return false;
    const auto requestId = beginOperation(QStringLiteral("image.add"));
    setStatusMessage(QStringLiteral("正在通过 maker-sdk 导入图片"));
    emit imageRequested(requestId, m_revision, path, mimeType, widthMm, heightMm, surface);
    return true;
}

quint64 ProjectSession::previewText(quint64 sourceRevision, const QJsonObject &object,
                                    const QString &content)
{
    if (!m_sdkAvailable || !sourceRevision || sourceRevision != m_revision || busy())
        return 0;
    QJsonObject request{{QStringLiteral("schemaVersion"), 1},
                        {QStringLiteral("sourceRevision"), static_cast<qint64>(sourceRevision)},
                        {QStringLiteral("content"), content}};
    for (const auto &key : {"fontRef", "sizeMm", "lineHeight", "letterSpacingMm", "alignment",
                            "direction", "language", "fillRule"})
        if (object.contains(QLatin1String(key)))
            request.insert(QLatin1String(key), object.value(QLatin1String(key)));
    const auto requestId = ++m_nextRequestId;
    emit textPreviewRequested(requestId, request);
    return requestId;
}

bool ProjectSession::commitTextPreview(quint64 sourceRevision, const QString &id,
                                      const QJsonObject &text)
{
    if (busy() || sourceRevision != m_revision || id.isEmpty()
        || text.value(QStringLiteral("kind")).toString() != QStringLiteral("text"))
        return false;
    return applyCommand(QStringLiteral("replaceText"),
                        {{QStringLiteral("id"), id}, {QStringLiteral("text"), text}});
}

bool ProjectSession::replaceObject(const QJsonObject &object)
{
    const auto id = object.value(QStringLiteral("id")).toString();
    if (!m_sdkAvailable || m_revision == 0 || id.isEmpty())
        return false;
    const auto objects = m_scene.value(QStringLiteral("objects")).toArray();
    QJsonArray ids;
    bool found = false;
    for (const auto &entry : objects) {
        const auto currentId = entry.toObject().value(QStringLiteral("id")).toString();
        ids.append(currentId);
        found = found || currentId == id;
    }
    if (!found)
        return false;
    // Rebuild atomically so replacing a selected object retains its stacking order.
    QJsonArray edits{QJsonObject{{QStringLiteral("kind"), QStringLiteral("deleteObjects")},
                                 {QStringLiteral("ids"), ids}}};
    for (const auto &entry : objects) {
        const auto current = entry.toObject();
        edits.append(QJsonObject{{QStringLiteral("kind"), QStringLiteral("addObject")},
                                  {QStringLiteral("object"), current.value(QStringLiteral("id")).toString() == id
                                       ? object : current}});
    }
    const auto requestId = beginOperation(QStringLiteral("object.transform"));
    setStatusMessage(QStringLiteral("正在应用对象变换"));
    emit applyRequested(requestId, m_revision,
                        QJsonObject{{QStringLiteral("edits"), edits}});
    return true;
}

bool ProjectSession::applyHostEdits(const QString &hostRequestId, quint64 expectedRevision,
                                    const QJsonArray &edits)
{
    if (!m_sdkAvailable || m_revision == 0 || hostRequestId.isEmpty() || edits.isEmpty())
        return false;
    const auto requestId = beginOperation(QStringLiteral("host.apply"), hostRequestId);
    setStatusMessage(QStringLiteral("AI 正在通过 maker-sdk 应用修改"));
    emit applyRequested(requestId, expectedRevision,
                        QJsonObject{{QStringLiteral("edits"), edits}});
    return true;
}

bool ProjectSession::snapshotHostProject(const QString &hostRequestId)
{
    if (!m_sdkAvailable || m_revision == 0 || hostRequestId.isEmpty())
        return false;
    const auto requestId = beginOperation(QStringLiteral("host.snapshot"), hostRequestId);
    emit snapshotRequested(requestId);
    return true;
}

bool ProjectSession::checkHostWorkspace(const QString &hostRequestId)
{
    if (!m_sdkAvailable || m_revision == 0 || hostRequestId.isEmpty())
        return false;
    const auto requestId = beginOperation(QStringLiteral("host.check"), hostRequestId);
    emit checkRequested(requestId);
    return true;
}

bool ProjectSession::checkoutHostWorkspace(const QString &hostRequestId, quint64 expectedRevision)
{
    if (!m_sdkAvailable || m_revision == 0 || hostRequestId.isEmpty())
        return false;
    const auto requestId = beginOperation(QStringLiteral("host.checkout"), hostRequestId);
    emit checkoutRequested(requestId, expectedRevision);
    return true;
}

bool ProjectSession::refreshHostWorkspace(const QString &hostRequestId, quint64 expectedRevision,
                                          const QString &workspaceBaseToken)
{
    if (!m_sdkAvailable || m_revision == 0 || hostRequestId.isEmpty()
        || workspaceBaseToken.isEmpty())
        return false;
    const auto requestId = beginOperation(QStringLiteral("host.refresh"), hostRequestId);
    emit refreshRequested(requestId, expectedRevision, workspaceBaseToken);
    return true;
}

void ProjectSession::setStatusMessage(const QString &message)
{
    if (m_statusMessage == message)
        return;
    m_statusMessage = message;
    emit statusMessageChanged();
}

void ProjectSession::requestSceneRefresh()
{
    if (!m_sdkAvailable || m_revision == 0)
        return;
    const auto requestId = beginOperation(QStringLiteral("ui.snapshot"));
    emit snapshotRequested(requestId);
}

void ProjectSession::handleOperation(quint64 requestId, const QString &operation, bool ok,
                                     const QString &code, const QString &message,
                                     const QJsonObject &payload)
{
    if (operation == "traceImage") {
        finishImageTrace(requestId, ok, message, payload);
        return;
    }
    if (operation == QStringLiteral("text.preview")) {
        emit textPreviewFinished(requestId, ok, message, payload);
        return;
    }
    if (operation == QStringLiteral("cover")) {
        if (requestId != m_coverCaptureId)
            return;
        if (m_projectRoot != m_coverRoot || m_revision != m_coverRevision
            || m_dirty || m_savedHeadToken != m_coverToken) {
            cancelCover();
            return;
        }
        m_coverCaptureId = 0;
        if (ok) {
            emit coverReady(m_coverRoot, payload.value("coverPath").toString(), m_coverToken);
            setStatusMessage(QStringLiteral("工程已保存并更新作品封面"));
        } else {
            emit coverFailed(QStringLiteral("工程已保存，封面更新失败：%1").arg(message));
        }
        emit coverFinished();
        return;
    }
    const auto pending = m_pendingKinds.take(requestId);
    const auto hostRequestId = m_hostRequests.take(requestId);
    const auto notifyBusy = qScopeGuard([this] { emit busyChanged(); });
    if (!ok) {
        if (operation == "sampleMeshPoints") emit meshSamplingFinished(requestId, false, message, payload);
        if (payload.value("historyRecovery").toBool()) {
            m_revision = payload.value("revision").toInteger(m_revision);
            m_dirty = payload.value("dirty").toBool(m_dirty);
            if (payload.value("historyReset").toBool()) m_undoDepth = m_redoDepth = 0;
            else if (payload.value("historyRedoCleared").toBool()) m_redoDepth = 0;
            cancelCover();
            m_workspaceState = QStringLiteral("stale");
            emit revisionChanged(); emit dirtyChanged(); emit historyChanged();
            emit projectChanged(m_revision); emit processingChanged(); emit workspaceStateChanged();
            requestSceneRefresh();
        }
        setStatusMessage(message);
        if (operation == QStringLiteral("createNew")) {
            emit projectCreationFailed(message);
            return;
        }
        if (pending == QStringLiteral("cam"))
            emit camGenerationFailed(message);
        if (!hostRequestId.isEmpty())
            emit hostOperationFinished(hostRequestId, false, code, message, {});
        if (operation == "ink") emit inkStored(requestId, false, message, payload);
        emit commandFailed(code, message);
        return;
    }
    if (operation == QStringLiteral("create") || operation == QStringLiteral("createNew")
        || operation == QStringLiteral("open")) {
        m_furnitureDiagnostics.clear(); emit furnitureDiagnosticsChanged();
        m_gltfImportWarnings = {}; emit gltfImportWarningsChanged();
        const auto previousTitle = m_title;
        const auto previousRoot = m_projectRoot;
        m_projectRoot = payload.value(QStringLiteral("root")).toString(pending);
        m_coverCaptureId = 0;
        m_savedHeadToken = payload.value("headToken").toString();
        m_title = QFileInfo(m_projectRoot).fileName();
        if (m_title.isEmpty())
            m_title = QStringLiteral("未命名工程");
        m_titleSupported = false;
        acceptCapabilities(payload);
        acceptMetadata(payload);
        m_revision = payload.value(QStringLiteral("revision")).toInteger(1);
        m_sceneRevision = 0;
        m_assetRequests.clear();
        m_undoDepth = 0;
        m_redoDepth = 0;
        m_dirty = payload.value(QStringLiteral("dirty")).toBool(false);
        if (!m_scene.isEmpty()) {
            m_scene = {};
            emit sceneChanged();
        }
        if (m_title != previousTitle)
            emit titleChanged();
        if (m_projectRoot != previousRoot)
            emit projectRootChanged();
        emit revisionChanged();
        emit historyChanged();
        emit dirtyChanged();
        emit projectChanged(m_revision);
        emit processingChanged();
        setStatusMessage(payload.value("surfaceFrameUpgradeCount").toInt() > 0
            ? QStringLiteral("工程已打开，旧板面坐标已修正；保存后保留此修正")
            : QStringLiteral("工程已由 maker-sdk 打开"));
        requestSceneRefresh();
        emit projectOpened();
        emit coverReady(m_projectRoot, payload.value("coverPath").toString(), m_savedHeadToken);
    } else if (operation == QStringLiteral("apply") || operation == QStringLiteral("gltf") || operation == QStringLiteral("furniture") || operation == "sampleMeshPoints" || operation == "ink") {
        if (operation == "gltf") {
            m_gltfImportWarnings = payload.value("warnings").toArray();
            emit gltfImportWarningsChanged();
        }
        if (payload.contains("historyRecorded") && !payload.value("historyRecorded").toBool()
            && payload.value("revision").toInteger() == static_cast<qint64>(m_revision)) {
            setStatusMessage(QStringLiteral("当前工程没有新修改"));
            if (operation == "ink") emit inkStored(requestId, true, {}, payload);
            return;
        }
        if (operation == "furniture") {
            m_furnitureDiagnostics.clear();
            for (const auto &value : payload.value("diagnostics").toArray()) m_furnitureDiagnostics.append(value.toString());
            emit furnitureDiagnosticsChanged();
        }
        m_revision = payload.value(QStringLiteral("revision")).toInteger(m_revision + 1);
        m_dirty = payload.value(QStringLiteral("dirty")).toBool(true);
        cancelCover();
        const auto previousWorkspaceState = m_workspaceState;
        m_workspaceState = QStringLiteral("stale");
        if (payload.value("historyReset").toBool()) {
            m_undoDepth = 0;
            m_redoDepth = 0;
        } else if (pending == QStringLiteral("history.undo")) {
            m_undoDepth = qMax(0, m_undoDepth - 1);
            ++m_redoDepth;
        } else if (pending == QStringLiteral("history.redo")) {
            ++m_undoDepth;
            m_redoDepth = qMax(0, m_redoDepth - 1);
        } else if (payload.value("historyRecorded").toBool(true)) {
            ++m_undoDepth;
            m_redoDepth = 0;
        }
        emit revisionChanged();
        emit historyChanged();
        emit dirtyChanged();
        emit projectChanged(m_revision);
        if (!payload.value("metadataOnly").toBool() || payload.value("cam").toString() == QStringLiteral("stale"))
            emit processingChanged();
        if (m_workspaceState != previousWorkspaceState)
            emit workspaceStateChanged();
        setStatusMessage(operation == QStringLiteral("furniture")
                             ? payload.value("historyReset").toBool()
                                 ? QStringLiteral("板件已重新生成；当前 SDK 不支持重生成撤销，历史检查点已清空")
                                 : QStringLiteral("板件已重新生成，可通过撤销恢复")
                             : operation == QStringLiteral("gltf")
                             ? payload.value("historyReset").toBool()
                                 ? QStringLiteral("模型已导入；当前 SDK 不支持导入撤销，历史检查点已清空")
                                 : QStringLiteral("模型已导入，可通过撤销恢复")
                             : payload.value("historyReset").toBool()
                             ? QStringLiteral("三维内容已添加；当前 SDK 不支持撤销新增节点，历史检查点已清空")
                             : pending == QStringLiteral("host.apply")
                             ? QStringLiteral("AI 修改已由 maker-sdk 原子应用")
                             : QStringLiteral("修改已由 maker-sdk 原子应用"));
        requestSceneRefresh();
        if (operation == "sampleMeshPoints") {
            setStatusMessage(QStringLiteral("模型表面候选点已生成，可撤销"));
            emit meshSamplingFinished(requestId, true, {}, payload);
        }
        if (operation == "ink") {
            setStatusMessage(QStringLiteral("手绘源与图片已写入工程，可撤销"));
            emit inkStored(requestId, true, {}, payload);
        }
        const auto objectId = pending == "image.trace.commit" ? std::exchange(m_traceCommittedId, {})
            : payload.value(QStringLiteral("sceneObjectId")).toString();
        if (!objectId.isEmpty())
            emit objectAdded(objectId);
    } else if (operation == QStringLiteral("snapshot")) {
        acceptMetadata(payload);
        const auto scene = payload.value(QStringLiteral("scene")).toObject();
        const auto sceneRevision = static_cast<quint64>(payload.value("revision").toInteger(m_revision));
        if (!scene.isEmpty() && sceneRevision == m_revision
            && (scene != m_scene || m_sceneRevision != sceneRevision)) {
            const bool changed = scene != m_scene;
            m_scene = scene;
            m_sceneRevision = sceneRevision;
            if (changed) emit sceneChanged();
            emit sceneSnapshotChanged();
        }
        if (pending != QStringLiteral("ui.snapshot"))
            setStatusMessage(QStringLiteral("maker-sdk 场景快照已读取"));
    } else if (operation == QStringLiteral("check")) {
        const auto previousState = m_workspaceState;
        m_workspaceState = payload.value(QStringLiteral("state")).toString(QStringLiteral("invalid"));
        m_workspaceBaseToken = payload.value(QStringLiteral("workspaceBaseToken")).toString();
        if (m_workspaceState != previousState)
            emit workspaceStateChanged();
        setStatusMessage(QStringLiteral("AI 工作区状态：%1").arg(m_workspaceState));
        emit workspaceChecked(m_workspaceState, payload);
    } else if (operation == QStringLiteral("checkout")) {
        const auto previousState = m_workspaceState;
        m_workspaceState = QStringLiteral("unchanged");
        m_workspaceBaseToken = payload.value(QStringLiteral("workspaceBaseToken")).toString();
        if (m_workspaceState != previousState)
            emit workspaceStateChanged();
        setStatusMessage(QStringLiteral("当前修订已签出到 AI 工作区"));
    } else if (operation == QStringLiteral("refresh")) {
        const auto changed = payload.value(QStringLiteral("changed")).toBool();
        if (changed) {
            m_revision = payload.value(QStringLiteral("revision")).toInteger(m_revision + 1);
            m_dirty = true;
            cancelCover();
            ++m_undoDepth;
            m_redoDepth = 0;
            emit revisionChanged();
            emit dirtyChanged();
            emit historyChanged();
            emit projectChanged(m_revision);
            if (!payload.value("metadataOnly").toBool() || payload.value("cam").toString() == QStringLiteral("stale"))
                emit processingChanged();
            requestSceneRefresh();
        }
        const auto previousState = m_workspaceState;
        m_workspaceState = QStringLiteral("unchanged");
        m_workspaceBaseToken = payload.value(QStringLiteral("workspaceToken")).toString(
            m_workspaceBaseToken);
        if (m_workspaceState != previousState)
            emit workspaceStateChanged();
        setStatusMessage(changed ? QStringLiteral("AI 工作区修改已刷新为一个撤销检查点")
                                 : QStringLiteral("AI 工作区没有新修改"));
    } else if (operation == QStringLiteral("save")) {
        m_savedHeadToken = payload.value("headToken").toString();
        m_dirty = payload.value(QStringLiteral("dirty")).toBool(false);
        emit dirtyChanged();
        setStatusMessage(QStringLiteral("工程已由 maker-sdk 原子保存"));
        const auto savedScene = payload.value("savedScene").toObject();
        m_coverCaptureId = 0;
        if (!savedScene.value("objects").toArray().isEmpty() && !savedScene.contains("space3d")
            && !payload.value("coverOutputPath").toString().isEmpty() && !m_savedHeadToken.isEmpty()) {
            m_coverCaptureId = ++m_nextRequestId;
            m_coverRevision = m_revision;
            m_coverRoot = m_projectRoot;
            m_coverToken = m_savedHeadToken;
            const auto path = payload.value("coverOutputPath").toString();
            m_coverOutputs.insert(m_coverCaptureId, path);
            emit coverCaptureRequested(m_coverCaptureId, sceneObjectsFor(savedScene), path);
        }
        emit projectSaved();
    } else if (operation == QStringLiteral("cam")) {
        const auto planHash = payload.value(QStringLiteral("planHash")).toString();
        emit camGenerated(payload.value(QStringLiteral("planId")).toString(planHash), planHash,
                          payload.value(QStringLiteral("physicalMachine")).toBool(false),
                          payload.value(QStringLiteral("validation")).toString(),
                          payload.value(QStringLiteral("jobPath")).toString(),
                          payload.value(QStringLiteral("jobMime")).toString(),
                          payload.value(QStringLiteral("jobSizeBytes")).toInteger(),
                          payload.value(QStringLiteral("preview")).toObject(), payload.value("plan").toObject(),
                          payload.value(QStringLiteral("jobSha256")).toString(), payload.value("jobMetadata").toObject());
        setStatusMessage(QStringLiteral("maker-sdk CAM 已生成"));
    } else if (operation == QStringLiteral("export")) {
        emit archiveReady(payload.value(QStringLiteral("archivePath")).toString(),
                          payload.value(QStringLiteral("sha256")).toString(),
                          payload.value(QStringLiteral("sizeBytes")).toInteger(),
                          payload.value(QStringLiteral("formatVersion")).toInt());
        setStatusMessage(QStringLiteral("工程归档已导出并计算摘要"));
    } else if (operation == QStringLiteral("import")) {
        m_furnitureDiagnostics.clear(); emit furnitureDiagnosticsChanged();
        m_gltfImportWarnings = {}; emit gltfImportWarningsChanged();
        const auto previousTitle = m_title;
        const auto previousRoot = m_projectRoot;
        m_projectRoot = payload.value(QStringLiteral("root")).toString(pending);
        m_coverCaptureId = 0;
        m_savedHeadToken = payload.value("headToken").toString();
        m_title = QFileInfo(m_projectRoot).fileName();
        m_titleSupported = false;
        acceptCapabilities(payload);
        acceptMetadata(payload);
        m_revision = payload.value(QStringLiteral("revision")).toInteger(1);
        m_sceneRevision = 0;
        m_assetRequests.clear();
        m_dirty = payload.value(QStringLiteral("dirty")).toBool(false);
        m_undoDepth = 0;
        m_redoDepth = 0;
        m_workspaceState = QStringLiteral("unchanged");
        m_workspaceBaseToken.clear();
        if (!m_scene.isEmpty()) {
            m_scene = {};
            emit sceneChanged();
        }
        if (m_title != previousTitle)
            emit titleChanged();
        if (m_projectRoot != previousRoot)
            emit projectRootChanged();
        emit revisionChanged();
        emit dirtyChanged();
        emit historyChanged();
        emit workspaceStateChanged();
        emit projectChanged(m_revision);
        emit processingChanged();
        emit projectImported(m_projectRoot);
        setStatusMessage(QStringLiteral("社区工程已校验并作为本地副本打开"));
        requestSceneRefresh();
        emit projectOpened();
        emit coverReady(m_projectRoot, payload.value("coverPath").toString(), m_savedHeadToken);
    }
    if (!hostRequestId.isEmpty())
        emit hostOperationFinished(hostRequestId, true, {}, {}, payload);
}

} // namespace cavo::project
