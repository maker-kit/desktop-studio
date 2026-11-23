#include "project_session.h"
#include <QUuid>

namespace cavo::project {

QVariantMap ProjectSession::imageTracePreview() const
{
    auto preview = m_tracePreview.toVariantMap();
    if (!preview.isEmpty()) preview.insert("pathData", preview.value("d"));
    return preview;
}

bool ProjectSession::imageTraceCurrent() const
{
    if (m_traceRoot != m_projectRoot || m_traceRevision != m_revision || m_sceneRevision != m_revision)
        return false;
    for (const auto &value : m_scene.value("objects").toArray())
        if (value.toObject() == m_traceSource) return true;
    return false;
}

void ProjectSession::invalidateImageTrace()
{
    if (!m_traceRequestId && m_traceState == "preview" && !imageTraceCurrent()) {
        m_tracePreview = {};
        m_traceState = "idle";
        m_traceStatus = QStringLiteral("源工程已变化，请重新提取轮廓");
        emit imageTraceChanged();
    }
}

bool ProjectSession::traceImage(const QString &id, int threshold, int filterSpeckle)
{
    if (!m_sdkAvailable || !m_revision || busy() || m_sceneRevision != m_revision
        || threshold < 0 || threshold > 255 || filterSpeckle < 0 || filterSpeckle > 128) return false;
    QJsonObject source;
    for (const auto &value : m_scene.value("objects").toArray())
        if (value.toObject().value("id") == id) source = value.toObject();
    if (source.value("kind") != "image") return false;
    for (const auto &value : m_scene.value("layers").toArray())
        if (value.toObject().value("id") == source.value("layerId")
            && value.toObject().value("locked").toBool()) return false;
    m_traceSource = source;
    m_traceRoot = m_projectRoot;
    m_traceRevision = m_revision;
    m_traceThreshold = threshold; m_traceSpeckle = filterSpeckle;
    m_tracePreview = {}; m_traceCancelled = false;
    m_traceState = "running";
    m_traceStatus = QStringLiteral("正在提取轮廓…");
    m_traceRequestId = beginOperation("image.trace");
    emit imageTraceChanged();
    emit imageTraceRequested(m_traceRequestId, m_revision,
        {{"assetHash", source.value("assetHash")}, {"widthMm", source.value("widthMm")},
         {"heightMm", source.value("heightMm")}, {"adjustments", source.value("adjustments")},
         {"threshold", threshold}, {"filterSpeckle", filterSpeckle}});
    return true;
}

void ProjectSession::cancelImageTrace()
{
    m_tracePreview = {};
    m_traceCancelled = true;
    if (m_traceRequestId) {
        m_traceStatus = QStringLiteral("正在取消…");
        emit imageTraceCancelRequested();
    } else {
        m_traceState = "idle";
        m_traceStatus = QStringLiteral("已取消，工程未修改");
    }
    emit imageTraceChanged();
}

void ProjectSession::finishImageTrace(quint64 requestId, bool ok, const QString &message,
                                     const QJsonObject &payload)
{
    m_pendingKinds.remove(requestId);
    if (requestId != m_traceRequestId) { emit busyChanged(); return; }
    m_traceRequestId = 0;
    const bool current = imageTraceCurrent() && !payload.value("stale").toBool()
        && payload.value("sourceRevision").toInteger(-1) == qint64(m_traceRevision)
        && payload.value("sourceAssetHash") == m_traceSource.value("assetHash")
        && payload.value("tracedWidthMm") == m_traceSource.value("widthMm")
        && payload.value("tracedHeightMm") == m_traceSource.value("heightMm");
    const auto path = payload.value("path").toObject();
    if (m_traceCancelled) {
        m_traceState = "idle"; m_traceStatus = QStringLiteral("已取消，工程未修改");
    } else if (!ok || !current || path.value("kind") != "path" || path.value("d").toString().isEmpty()) {
        m_traceState = "error";
        m_traceStatus = !ok ? QStringLiteral("提取轮廓失败：%1").arg(message)
            : QStringLiteral("源图片或工程已变化，未接受轮廓，请重新提取");
    } else {
        m_tracePreview = path;
        m_tracePreview.insert("id", "path-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
        m_tracePreview.insert("name", m_traceSource.value("name").toString() + QStringLiteral(" · 轮廓"));
        m_tracePreview.insert("layerId", m_traceSource.value("layerId"));
        m_tracePreview.insert("transform", m_traceSource.value("transform"));
        m_tracePreview.insert("output", true);
        auto laser = m_traceSource.value("laser").toObject();
        if (laser.isEmpty()) laser = {{"powerPercent", 22.}, {"feedMmMin", 1000.}, {"repeat", 1}, {"airAssist", false}};
        laser.insert("mode", "engraveLine"); laser.remove("lineIntervalMm");
        m_tracePreview.insert("laser", laser);
        m_tracePreview.insert("extensions", QJsonObject{{"cavoImageTrace", QJsonObject{
            {"schemaVersion", 1}, {"sourceObjectId", m_traceSource.value("id")},
            {"sourceAssetHash", m_traceSource.value("assetHash")}, {"sourceRevision", qint64(m_traceRevision)},
            {"widthMm", m_traceSource.value("widthMm")}, {"heightMm", m_traceSource.value("heightMm")},
            {"adjustments", m_traceSource.value("adjustments")},
            {"threshold", m_traceThreshold}, {"filterSpeckle", m_traceSpeckle}}}});
        m_traceState = "preview";
        m_traceStatus = QStringLiteral("轮廓预览 · 加入后保留源图，并设为不参与加工");
    }
    emit imageTraceChanged();
    emit busyChanged();
}

bool ProjectSession::commitImageTrace()
{
    if (busy() || m_traceState != "preview" || m_tracePreview.isEmpty() || !imageTraceCurrent()) {
        invalidateImageTrace(); return false;
    }
    // The source output change and new vector are one SDK edit batch and one undo step.
    const auto objects = m_scene.value("objects").toArray();
    QJsonArray ids, edits;
    for (const auto &value : objects) ids.append(value.toObject().value("id"));
    edits.append(QJsonObject{{"kind", "deleteObjects"}, {"ids", ids}});
    for (const auto &value : objects) {
        auto object = value.toObject();
        if (object.value("id") == m_traceSource.value("id")) {
            object.insert("output", false);
            if (object.value("border").isObject()) {
                auto border = object.value("border").toObject(); border.insert("output", false);
                object.insert("border", border);
            }
        }
        edits.append(QJsonObject{{"kind", "addObject"}, {"object", object}});
    }
    edits.append(QJsonObject{{"kind", "addObject"}, {"object", m_tracePreview}});
    for (const auto &value : space3d().value("surfaceBindings").toArray()) {
        auto binding = value.toObject();
        auto objectIds = binding.value("objectIds").toArray();
        if (!objectIds.contains(m_traceSource.value("id"))) continue;
        const auto id = binding.take("id");
        objectIds.append(m_tracePreview.value("id")); binding.insert("objectIds", objectIds);
        edits.append(QJsonObject{{"kind", "setSurfaceBinding"}, {"id", id}, {"binding", binding}});
    }
    m_traceCommittedId = m_tracePreview.value("id").toString();
    const auto request = beginOperation("image.trace.commit");
    m_tracePreview = {}; m_traceState = "idle"; m_traceStatus.clear(); emit imageTraceChanged();
    emit applyRequested(request, m_revision, {{"edits", edits}});
    return true;
}

bool ProjectSession::setObjectOutput(const QString &id, bool output)
{
    if (busy() || !m_revision || m_sceneRevision != m_revision) return false;
    for (const auto &value : m_scene.value("objects").toArray()) {
        auto object = value.toObject();
        if (object.value("id") != id) continue;
        if (object.value("output").toBool(true) == output) return true;
        object.insert("output", output);
        return replaceObject(object);
    }
    return false;
}

} // namespace cavo::project
