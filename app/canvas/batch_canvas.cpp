#include "app/canvas/batch_canvas.h"
#include "app/canvas/artwork_fill.h"

#include <QMouseEvent>
#include <QLineF>
#include <QMatrix4x4>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPainter>
#include <QRegularExpression>
#include <QQuickWindow>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QSGSimpleTextureNode>
#include <QSGTransformNode>
#include <QSGImageNode>
#include <QSGRendererInterface>
#include <QUrl>
#include <QtMath>
#include <cmath>

namespace cavo::canvas {
namespace {

QSGGeometryNode *makeGeometryNode(QSGGeometry::DrawingMode mode, const QColor &color,
                                  const QVector<QPointF> &points)
{
    auto *geometry = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), points.size());
    geometry->setDrawingMode(mode);
    auto *vertices = geometry->vertexDataAsPoint2D();
    for (qsizetype i = 0; i < points.size(); ++i)
        vertices[i].set(points[i].x(), points[i].y());

    auto *material = new QSGFlatColorMaterial;
    material->setColor(color);
    auto *node = new QSGGeometryNode;
    node->setGeometry(geometry);
    node->setFlag(QSGNode::OwnsGeometry);
    node->setMaterial(material);
    node->setFlag(QSGNode::OwnsMaterial);
    return node;
}

void appendRectTriangles(QVector<QPointF> &points, const QRectF &rect)
{
    points << rect.topLeft() << rect.bottomLeft() << rect.topRight()
           << rect.topRight() << rect.bottomLeft() << rect.bottomRight();
}

void appendRectLines(QVector<QPointF> &points, const QRectF &rect)
{
    points << rect.topLeft() << rect.topRight() << rect.topRight() << rect.bottomRight()
           << rect.bottomRight() << rect.bottomLeft() << rect.bottomLeft() << rect.topLeft();
}

QPainterPath parseCanonicalPath(const QString &source)
{
    static const QRegularExpression tokenPattern(
        QStringLiteral("([MLQCZmlqcz])|([-+]?(?:[0-9]*\\.[0-9]+|[0-9]+\\.?)(?:[eE][-+]?[0-9]+)?)"));
    QStringList tokens;
    auto matches = tokenPattern.globalMatch(source);
    while (matches.hasNext())
        tokens.append(matches.next().captured());

    QPainterPath path;
    QChar command;
    int index = 0;
    const auto isCommand = [](const QString &token) {
        return token.size() == 1 && QStringLiteral("MLQCZmlqcz").contains(token.front());
    };
    const auto takeNumber = [&tokens, &index](double &value) {
        if (index >= tokens.size())
            return false;
        bool ok = false;
        value = tokens.at(index++).toDouble(&ok);
        return ok && qIsFinite(value);
    };
    while (index < tokens.size()) {
        if (isCommand(tokens.at(index)))
            command = tokens.at(index++).front();
        if (command.isNull())
            return {};
        const auto relative = command.isLower();
        const auto upper = command.toUpper();
        if (upper == QLatin1Char('Z')) {
            path.closeSubpath();
            command = {};
            continue;
        }
        const auto current = path.currentPosition();
        if (upper == QLatin1Char('M') || upper == QLatin1Char('L')) {
            double x = 0.0;
            double y = 0.0;
            if (!takeNumber(x) || !takeNumber(y))
                return {};
            const QPointF point = relative ? current + QPointF(x, y) : QPointF(x, y);
            if (upper == QLatin1Char('M')) {
                path.moveTo(point);
                command = relative ? QLatin1Char('l') : QLatin1Char('L');
            } else {
                path.lineTo(point);
            }
        } else if (upper == QLatin1Char('Q')) {
            double x1 = 0.0;
            double y1 = 0.0;
            double x = 0.0;
            double y = 0.0;
            if (!takeNumber(x1) || !takeNumber(y1) || !takeNumber(x) || !takeNumber(y))
                return {};
            const QPointF control = relative ? current + QPointF(x1, y1) : QPointF(x1, y1);
            const QPointF end = relative ? current + QPointF(x, y) : QPointF(x, y);
            path.quadTo(control, end);
        } else if (upper == QLatin1Char('C')) {
            double x1 = 0.0;
            double y1 = 0.0;
            double x2 = 0.0;
            double y2 = 0.0;
            double x = 0.0;
            double y = 0.0;
            if (!takeNumber(x1) || !takeNumber(y1) || !takeNumber(x2) || !takeNumber(y2)
                || !takeNumber(x) || !takeNumber(y))
                return {};
            const QPointF control1 = relative ? current + QPointF(x1, y1) : QPointF(x1, y1);
            const QPointF control2 = relative ? current + QPointF(x2, y2) : QPointF(x2, y2);
            const QPointF end = relative ? current + QPointF(x, y) : QPointF(x, y);
            path.cubicTo(control1, control2, end);
        } else {
            return {};
        }
    }
    return path;
}

QTransform objectTransform(const QVariantList &values)
{
    if (values.size() != 6)
        return {};
    return {values.at(0).toReal(), values.at(1).toReal(), values.at(2).toReal(),
            values.at(3).toReal(), values.at(4).toReal(), values.at(5).toReal()};
}

void appendPathLines(QVector<QPointF> &target, const QPainterPath &path,
                     const QTransform &transform, const QPointF &origin, qreal scale)
{
    for (const auto &polygon : path.toSubpathPolygons(transform)) {
        for (qsizetype index = 1; index < polygon.size(); ++index) {
            target << origin + polygon.at(index - 1) * scale
                   << origin + polygon.at(index) * scale;
        }
    }
}


} // namespace

BatchCanvas::BatchCanvas(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    setAcceptedMouseButtons(Qt::LeftButton);
}

QVariantList BatchCanvas::materialRects() const { return m_materialRects; }

void BatchCanvas::setMaterialRects(const QVariantList &rects)
{
    if (m_materialRects == rects)
        return;
    m_materialRects = rects;
    update();
    emit materialRectsChanged();
}

bool BatchCanvas::layoutLocked() const { return m_layoutLocked; }

void BatchCanvas::setLayoutLocked(bool locked)
{
    if (m_layoutLocked == locked)
        return;
    m_layoutLocked = locked;
    update();
    emit layoutLockedChanged();
}

bool BatchCanvas::editingEnabled() const { return m_editingEnabled; }

void BatchCanvas::setEditingEnabled(bool enabled)
{
    if (m_editingEnabled == enabled)
        return;
    m_editingEnabled = enabled;
    if (!enabled)
        cancelInteraction();
    update();
    emit editingEnabledChanged();
    emit selectionGeometryChanged();
}

QColor BatchCanvas::canvasColor() const { return m_canvasColor; }

void BatchCanvas::setCanvasColor(const QColor &color)
{
    if (m_canvasColor == color)
        return;
    m_canvasColor = color;
    update();
    emit canvasColorChanged();
}

bool BatchCanvas::proportionalScaling() const { return m_proportionalScaling; }

void BatchCanvas::setProportionalScaling(bool enabled)
{
    if (m_proportionalScaling == enabled)
        return;
    cancelInteraction();
    m_proportionalScaling = enabled;
    emit proportionalScalingChanged();
}

QVariantList BatchCanvas::previewSegments() const { return m_previewSegments; }

void BatchCanvas::setPreviewSegments(const QVariantList &segments)
{
    if (m_previewSegments == segments)
        return;
    m_previewSegments = segments;
    update();
    emit previewSegmentsChanged();
}

QVariantList BatchCanvas::previewRasterRows() const { return m_previewRasterRows; }

void BatchCanvas::setPreviewRasterRows(const QVariantList &rows)
{
    if (m_previewRasterRows == rows)
        return;
    m_previewRasterRows = rows;
    update();
    emit previewRasterRowsChanged();
}

QVariantList BatchCanvas::sceneObjects() const { return m_sceneObjects; }

QVariantMap BatchCanvas::textPreview() const { return m_textPreview; }

void BatchCanvas::setTextPreview(const QVariantMap &object)
{
    if (m_textPreview == object)
        return;
    if (m_textPreview.value(QStringLiteral("pathData")) != object.value(QStringLiteral("pathData")))
        m_previewPath = parseCanonicalPath(object.value(QStringLiteral("pathData")).toString());
    m_textPreview = object;
    emit textPreviewChanged();
    refreshInteractionGeometry();
}

QVariantMap BatchCanvas::displayedObject(int index) const
{
    const auto object = m_sceneObjects.value(index).toMap();
    if (!m_textPreview.isEmpty() && object.value(QStringLiteral("id"))
        == m_textPreview.value(QStringLiteral("id")))
        return m_textPreview;
    return object;
}

const QPainterPath &BatchCanvas::displayedPath(int index) const
{
    const auto id = m_sceneObjects.value(index).toMap().value(QStringLiteral("id")).toString();
    if (!m_textPreview.isEmpty() && m_textPreview.value(QStringLiteral("id")).toString() == id)
        return m_previewPath;
    const auto found = m_scenePaths.constFind(id);
    static const QPainterPath empty;
    return found == m_scenePaths.cend() ? empty : found->path;
}

void BatchCanvas::setSceneObjects(const QVariantList &objects)
{
    if (m_sceneObjects == objects)
        return;
    m_sceneObjects = objects;
    // Transform-only revisions reuse parsed paths and immutable image assets.
    QHash<QString, CachedPath> paths;
    QHash<QString, QImage> patternFills;
    QHash<QString, CachedPath> borders;
    QHash<QString, QImage> images;
    for (const auto &value : m_sceneObjects) {
        const auto object = value.toMap();
        const auto kind = object.value(QStringLiteral("kind")).toString();
        const auto objectId = object.value(QStringLiteral("id")).toString();
        const auto borderPath = object.value("border").toMap().value("pathD").toString();
        if (!borderPath.isEmpty()) {
            const auto found = m_borderPaths.constFind(objectId);
            borders.insert(objectId, found != m_borderPaths.cend() && found->source == borderPath
                ? *found : CachedPath{borderPath, parseCanonicalPath(borderPath)});
        }
        if (kind == QStringLiteral("path") || kind == QStringLiteral("text")) {
            const auto id = object.value(QStringLiteral("id")).toString();
            const auto source = object.value(QStringLiteral("pathData")).toString();
            const auto found = m_scenePaths.constFind(id);
            const auto fillRule = object.value("fillRule").toString() == QStringLiteral("evenodd")
                ? Qt::OddEvenFill : Qt::WindingFill;
            const bool cached = found != m_scenePaths.cend() && found->source == source
                && found->path.fillRule() == fillRule;
            auto path = cached ? *found : CachedPath{source, parseCanonicalPath(source)};
            path.path.setFillRule(fillRule);
            paths.insert(id, path);
            // Catalog fill is a stored visual style, independent of the object's CAM mode.
            if (isSolidPattern(object))
                patternFills.insert(id, cached && m_patternFills.contains(id)
                    ? m_patternFills.value(id) : patternFill(path.path));
        }
        if (object.value(QStringLiteral("kind")).toString() != QStringLiteral("image"))
            continue;
        const auto source = object.value(QStringLiteral("assetSource")).toUrl();
        const auto path = source.toLocalFile();
        if (!path.isEmpty())
            images.insert(path, m_sceneImages.contains(path) ? m_sceneImages.value(path) : QImage(path));
    }
    m_scenePaths = std::move(paths);
    m_patternFills = std::move(patternFills);
    m_borderPaths = std::move(borders);
    m_sceneImages = std::move(images);
    cancelInteraction();
    update();
    emit sceneObjectsChanged();
    emit selectionGeometryChanged();
}

QString BatchCanvas::selectedObjectId() const { return m_selectedObjectId; }

void BatchCanvas::setSelectedObjectId(const QString &id)
{
    if (m_selectedObjectId == id)
        return;
    m_selectedObjectId = id;
    update();
    emit selectedObjectIdChanged();
    emit selectionGeometryChanged();
}

qreal BatchCanvas::workspaceScale() const { return scale(); }
qreal BatchCanvas::workspaceOriginX() const { return origin().x(); }
qreal BatchCanvas::workspaceOriginY() const { return origin().y(); }

int BatchCanvas::batchNodeCount() const { return m_batchNodeCount; }

qreal BatchCanvas::workspaceWidthMm() const { return m_workspaceWidthMm; }
qreal BatchCanvas::workspaceHeightMm() const { return m_workspaceHeightMm; }

void BatchCanvas::setWorkspaceWidthMm(qreal value)
{
    if (!qIsFinite(value) || value <= 0 || value == m_workspaceWidthMm)
        return;
    cancelInteraction();
    m_workspaceWidthMm = value;
    emit workspaceTransformChanged();
    refreshInteractionGeometry();
}

void BatchCanvas::setWorkspaceHeightMm(qreal value)
{
    if (!qIsFinite(value) || value <= 0 || value == m_workspaceHeightMm)
        return;
    cancelInteraction();
    m_workspaceHeightMm = value;
    emit workspaceTransformChanged();
    refreshInteractionGeometry();
}

int BatchCanvas::selectedObjectIndex() const
{
    if (m_selectedObjectId.isEmpty())
        return -1;
    for (int i = 0; i < m_sceneObjects.size(); ++i)
        if (m_sceneObjects[i].toMap().value(QStringLiteral("id")).toString() == m_selectedObjectId)
            return i;
    return -1;
}

QVariantList BatchCanvas::selectionCorners() const
{
    const int index = selectedObjectIndex();
    if (index < 0)
        return {};
    const auto rect = localObjectBounds(index);
    const auto transform = sceneObjectTransform(index, true);
    QVariantList corners;
    for (const auto &point : {rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft()})
        corners.append(origin() + transform.map(point) * scale());
    return corners;
}

QPointF BatchCanvas::rotationHandle() const
{
    const auto corners = selectionCorners();
    if (corners.size() != 4)
        return {};
    const auto top = (corners[0].toPointF() + corners[1].toPointF()) / 2;
    const auto bottom = (corners[2].toPointF() + corners[3].toPointF()) / 2;
    const auto direction = top - bottom;
    const auto length = std::hypot(direction.x(), direction.y());
    return length > 0 ? top + direction * (26 / length) : top - QPointF(0, 26);
}

QVariantMap BatchCanvas::selectionGeometry() const
{
    const auto index = selectedObjectIndex();
    if (index < 0)
        return {};
    const auto rect = localObjectBounds(index);
    const auto transform = sceneObjectTransform(index, true);
    const auto topLeft = origin() + transform.map(rect.topLeft()) * scale();
    const auto factor = std::hypot(transform.m11(), transform.m12()) * scale();
    return {{QStringLiteral("objectId"), m_selectedObjectId},
            {QStringLiteral("localX"), rect.x()}, {QStringLiteral("localY"), rect.y()},
            {QStringLiteral("localWidth"), rect.width()}, {QStringLiteral("localHeight"), rect.height()},
            {QStringLiteral("x"), topLeft.x()}, {QStringLiteral("y"), topLeft.y()},
            {QStringLiteral("width"), rect.width() * factor},
            {QStringLiteral("height"), rect.height() * factor},
            {QStringLiteral("widthMm"), rect.width() * std::hypot(transform.m11(), transform.m12())},
            {QStringLiteral("heightMm"), rect.height() * std::hypot(transform.m21(), transform.m22())},
            {QStringLiteral("objectX"), transform.dx()}, {QStringLiteral("objectY"), transform.dy()},
            {QStringLiteral("centerXMm"), transform.map(rect.center()).x()},
            {QStringLiteral("centerYMm"), transform.map(rect.center()).y()},
            {QStringLiteral("rotation"), qRadiansToDegrees(std::atan2(transform.m12(), transform.m11()))},
            {QStringLiteral("scale"), factor}};
}

bool BatchCanvas::cancelInteraction()
{
    const bool active = m_dragIndex >= 0 || m_objectDragIndex >= 0;
    m_dragIndex = -1;
    m_objectDragIndex = -1;
    m_dragOffset = {};
    refreshInteractionGeometry();
    return active;
}

void BatchCanvas::refreshInteractionGeometry()
{
    update();
    emit selectionGeometryChanged();
}

void BatchCanvas::setArtworkOnly(bool value)
{
    if (m_artworkOnly == value) return;
    m_artworkOnly = value;
    update();
    emit artworkOnlyChanged();
    emit workspaceTransformChanged();
}

QRectF BatchCanvas::artworkBounds() const
{
    QRectF bounds;
    for (int i = 0; i < m_sceneObjects.size(); ++i) {
        const auto border = m_borderPaths.value(m_sceneObjects.at(i).toMap().value("id").toString()).path;
        const auto rect = sceneObjectTransform(i, false).mapRect(localObjectBounds(i).united(border.boundingRect()));
        if (rect.isNull()) continue;
        bounds = bounds.united(rect.adjusted(-0.01, -0.01, 0.01, 0.01));
    }
    return bounds;
}

QSGNode *BatchCanvas::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    delete oldNode;
    const auto s = scale();
    const auto o = origin();
    // Qt's software scene graph cannot draw custom geometry nodes. Reuse the
    // viewport's parsed SDK paths for the offscreen thumbnail in that backend.
    if (m_artworkOnly && window()
        && window()->rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
        QImage image(qMax(1, qCeil(width())), qMax(1, qCeil(height())), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        QTransform view(s, 0, 0, s, o.x(), o.y());
        for (int i = 0; i < m_sceneObjects.size(); ++i) {
            const auto object = displayedObject(i);
            const auto transform = sceneObjectTransform(i, false) * view;
            if (object.value("kind").toString() == QStringLiteral("image")) {
                painter.save();
                painter.setTransform(transform);
                painter.drawImage(QRectF(0, 0, object.value("widthMm").toDouble(), object.value("heightMm").toDouble()),
                    m_sceneImages.value(object.value("assetSource").toUrl().toLocalFile()));
                painter.restore();
            }
        }
        for (const auto &kind : {QStringLiteral("path"), QStringLiteral("text")}) {
            painter.setPen(QPen(kind == QStringLiteral("path") ? QColor("#D95D48") : QColor("#24786E"), 1));
            for (int i = 0; i < m_sceneObjects.size(); ++i) {
                const auto object = displayedObject(i);
                if (object.value("kind").toString() != kind) continue;
                const auto path = (sceneObjectTransform(i, false) * view).map(displayedPath(i));
                if (isSolidPattern(object)) painter.fillPath(path, QColor("#D95D48"));
                else painter.drawPath(path);
            }
        }
        painter.setPen(QPen(QColor("#D95D48"), 1));
        for (int i = 0; i < m_sceneObjects.size(); ++i) {
            const auto border = m_borderPaths.value(m_sceneObjects.at(i).toMap().value("id").toString()).path;
            painter.drawPath((sceneObjectTransform(i, false) * view).map(border));
        }
        painter.end();
        auto *node = window()->createImageNode();
        node->setTexture(window()->createTextureFromImage(image));
        node->setOwnsTexture(true);
        node->setRect(boundingRect());
        return node;
    }
    auto *root = new QSGNode;

    QVector<QPointF> grid;
    const auto gridStep = qPow(10.0, qCeil(qLn(20.0 / s) / qLn(10.0)));
    for (qreal x = 0; !m_artworkOnly && x <= m_workspaceWidthMm; x += gridStep)
        grid << o + QPointF(x * s, 0) << o + QPointF(x * s, m_workspaceHeightMm * s);
    for (qreal y = 0; !m_artworkOnly && y <= m_workspaceHeightMm; y += gridStep)
        grid << o + QPointF(0, y * s) << o + QPointF(m_workspaceWidthMm * s, y * s);
    root->appendChildNode(makeGeometryNode(QSGGeometry::DrawLines, QColor(127, 137, 132, 45), grid));

    QVector<QPointF> fills;
    QVector<QPointF> outlines;
    for (int i = 0; i < m_materialRects.size(); ++i) {
        auto rect = displayedMaterialRect(i);
        rect = QRectF(o + rect.topLeft() * s, rect.size() * s);
        appendRectTriangles(fills, rect);
        appendRectLines(outlines, rect);
    }
    if (!fills.isEmpty())
        root->appendChildNode(makeGeometryNode(QSGGeometry::DrawTriangles,
                                               QColor(m_layoutLocked ? "#D7B66B" : "#E9C875"), fills));
    if (!outlines.isEmpty())
        root->appendChildNode(makeGeometryNode(QSGGeometry::DrawLines,
                                               QColor(m_layoutLocked ? "#24786E" : "#8D6428"), outlines));

    QVector<QPointF> objectPaths;
    QVector<QPointF> objectText;
    for (int objectIndex = 0; objectIndex < m_sceneObjects.size(); ++objectIndex) {
        const auto object = displayedObject(objectIndex);
        const auto kind = object.value(QStringLiteral("kind")).toString();
        const auto transform = sceneObjectTransform(objectIndex, true);
        const auto border = m_borderPaths.value(object.value("id").toString()).path;
        appendPathLines(objectPaths, border, transform, o, s);
        const bool solid = isSolidPattern(object);
        if (!solid && (kind == QStringLiteral("path") || kind == QStringLiteral("text"))) {
            appendPathLines(kind == QStringLiteral("text") ? objectText : objectPaths,
                            displayedPath(objectIndex), transform, o, s);
            continue;
        }
        if ((!solid && kind != QStringLiteral("image")) || !window())
            continue;
        const auto path = object.value(QStringLiteral("assetSource")).toUrl().toLocalFile();
        const auto image = solid ? m_patternFills.value(object.value("id").toString()) : m_sceneImages.value(path);
        if (image.isNull())
            continue;
        auto *texture = window()->createTextureFromImage(image);
        auto *imageNode = new QSGSimpleTextureNode;
        imageNode->setTexture(texture);
        imageNode->setFiltering(QSGTexture::Linear);
        imageNode->setOwnsTexture(true);
        imageNode->setRect(solid ? displayedPath(objectIndex).boundingRect()
            : QRectF(0, 0, object.value("widthMm").toReal(), object.value("heightMm").toReal()));
        QMatrix4x4 matrix;
        matrix.translate(o.x(), o.y());
        matrix.scale(s, s);
        const QMatrix4x4 affine(
            transform.m11(), transform.m21(), 0.0f, transform.dx(),
            transform.m12(), transform.m22(), 0.0f, transform.dy(),
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f);
        matrix *= affine;
        auto *transformNode = new QSGTransformNode;
        transformNode->setMatrix(matrix);
        transformNode->appendChildNode(imageNode);
        root->appendChildNode(transformNode);
    }
    if (!objectPaths.isEmpty())
        root->appendChildNode(makeGeometryNode(QSGGeometry::DrawLines,
                                               QColor("#D95D48"), objectPaths));
    if (!objectText.isEmpty())
        root->appendChildNode(makeGeometryNode(QSGGeometry::DrawLines,
                                               QColor("#24786E"), objectText));

    if (m_artworkOnly)
        return root;

    const auto corners = selectionCorners();
    if (corners.size() == 4) {
        QVector<QPointF> selection;
        for (int i = 0; i < 4; ++i)
            selection << corners[i].toPointF() << corners[(i + 1) % 4].toPointF();
        if (m_editingEnabled) {
            const auto handle = rotationHandle();
            selection << (corners[0].toPointF() + corners[1].toPointF()) / 2 << handle;
            QVector<QPointF> handleFills;
            for (const auto &corner : corners) {
                const QRectF box(corner.toPointF() - QPointF(4, 4), QSizeF(8, 8));
                appendRectTriangles(handleFills, box);
                appendRectLines(selection, box);
            }
            for (int i = 0; i < 16; ++i) {
                const auto a = i * 2 * M_PI / 16;
                const auto b = (i + 1) * 2 * M_PI / 16;
                handleFills << handle << handle + QPointF(qCos(a), qSin(a)) * 5
                            << handle + QPointF(qCos(b), qSin(b)) * 5;
                selection << handle + QPointF(qCos(a), qSin(a)) * 5
                          << handle + QPointF(qCos(b), qSin(b)) * 5;
            }
            root->appendChildNode(makeGeometryNode(QSGGeometry::DrawTriangles,
                                                   QColor("#FFFFFF"), handleFills));
        }
        root->appendChildNode(makeGeometryNode(QSGGeometry::DrawLines,
                                               QColor("#087E8B"), selection));
    }

    QVector<QPointF> moveSegments;
    QVector<QPointF> workSegments;
    for (const auto &value : m_previewSegments) {
        const auto segment = value.toMap();
        const auto from = segment.value(QStringLiteral("from")).toList();
        const auto to = segment.value(QStringLiteral("to")).toList();
        if (from.size() != 2 || to.size() != 2)
            continue;
        auto &points = segment.value(QStringLiteral("motion")).toString() == QStringLiteral("work")
            ? workSegments : moveSegments;
        points << o + QPointF(from.at(0).toReal(), from.at(1).toReal()) * s
               << o + QPointF(to.at(0).toReal(), to.at(1).toReal()) * s;
    }
    for (const auto &value : m_previewRasterRows) {
        const auto row = value.toMap();
        const auto y = row.value(QStringLiteral("yMm")).toReal();
        for (const auto &segmentValue : row.value(QStringLiteral("segments")).toList()) {
            const auto segment = segmentValue.toList();
            if (segment.size() < 2)
                continue;
            workSegments << o + QPointF(segment.at(0).toReal(), y) * s
                         << o + QPointF(segment.at(1).toReal(), y) * s;
        }
    }
    if (!moveSegments.isEmpty())
        root->appendChildNode(makeGeometryNode(QSGGeometry::DrawLines,
                                               QColor(95, 112, 107, 130), moveSegments));
    if (!workSegments.isEmpty())
        root->appendChildNode(makeGeometryNode(QSGGeometry::DrawLines,
                                               QColor("#E05A45"), workSegments));

    const auto nodeCount = root->childCount();
    if (m_batchNodeCount != nodeCount) {
        m_batchNodeCount = nodeCount;
        emit batchNodeCountChanged();
    }
    return root;
}

void BatchCanvas::mousePressEvent(QMouseEvent *event)
{
    forceActiveFocus(Qt::MouseFocusReason);
    const auto pointMm = itemToMm(event->position());
    const auto corners = selectionCorners();
    const auto selected = selectedObjectIndex();
    if (m_editingEnabled && selected >= 0 && corners.size() == 4) {
        int corner = -1;
        for (int i = 0; i < 4; ++i)
            if (QLineF(event->position(), corners[i].toPointF()).length() <= 11)
                corner = i;
        const bool rotate = QLineF(event->position(), rotationHandle()).length() <= 11;
        if (corner >= 0 || rotate) {
            m_objectDragIndex = selected;
            m_initialTransform = sceneObjectTransform(selected, false);
            m_dragTransform = m_initialTransform;
            m_objectDrag = rotate ? ObjectDrag::Rotate : ObjectDrag::Scale;
            m_transformAnchor = rotate
                ? m_initialTransform.map(localObjectBounds(selected).center())
                : itemToMm(corners[(corner + 2) % 4].toPointF());
            m_transformStart = pointMm - m_transformAnchor;
            event->accept();
            return;
        }
    }
    const auto objectIndex = sceneObjectIndexAt(pointMm);
    if (objectIndex >= 0) {
        m_objectDragIndex = m_editingEnabled ? objectIndex : -1;
        m_objectDrag = ObjectDrag::Move;
        m_initialTransform = sceneObjectTransform(objectIndex, false);
        m_dragTransform = m_initialTransform;
        m_dragStart = event->position();
        m_dragOffset = {};
        const auto id = m_sceneObjects.at(objectIndex).toMap()
                            .value(QStringLiteral("id")).toString();
        emit objectSelected(id);
        event->accept();
        return;
    }
    emit objectSelected({});
    if (m_layoutLocked || !m_editingEnabled) {
        event->ignore();
        return;
    }
    for (int i = m_materialRects.size() - 1; i >= 0; --i) {
        if (materialRect(i).contains(pointMm)) {
            m_dragIndex = i;
            m_dragStart = event->position();
            m_dragOffset = {};
            event->accept();
            return;
        }
    }
    event->ignore();
}

void BatchCanvas::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragIndex < 0 && m_objectDragIndex < 0)
        return;
    if (m_objectDragIndex >= 0 && m_objectDrag != ObjectDrag::Move) {
        const auto current = itemToMm(event->position()) - m_transformAnchor;
        const auto &t = m_initialTransform;
        if (m_objectDrag == ObjectDrag::Scale && !m_proportionalScaling) {
            // Resolve the drag along local axes to preserve rotation, shear and mirroring.
            bool invertible = false;
            const auto inverse = QTransform(t.m11(), t.m12(), t.m21(), t.m22(), 0, 0).inverted(&invertible);
            if (!invertible)
                return;
            const auto start = inverse.map(m_transformStart);
            const auto target = inverse.map(current);
            if (qFuzzyIsNull(start.x()) || qFuzzyIsNull(start.y()))
                return;
            const auto scaleX = std::hypot(t.m11(), t.m12());
            const auto scaleY = std::hypot(t.m21(), t.m22());
            const auto x = qBound(0.001 / scaleX, target.x() / start.x(), 100.0 / scaleX);
            const auto y = qBound(0.001 / scaleY, target.y() / start.y(), 100.0 / scaleY);
            const auto localAnchor = t.inverted().map(m_transformAnchor);
            m_dragTransform = QTransform(t.m11() * x, t.m12() * x, t.m21() * y, t.m22() * y,
                m_transformAnchor.x() - t.m11() * x * localAnchor.x() - t.m21() * y * localAnchor.y(),
                m_transformAnchor.y() - t.m12() * x * localAnchor.x() - t.m22() * y * localAnchor.y());
        } else if (m_objectDrag == ObjectDrag::Scale) {
            const auto denominator = QPointF::dotProduct(m_transformStart, m_transformStart);
            const auto originalScale = std::hypot(t.m11(), t.m12());
            const auto factor = qBound(0.001 / originalScale,
                denominator > 0 ? QPointF::dotProduct(current, m_transformStart) / denominator : 1.0,
                100.0 / originalScale);
            const auto offset = m_transformAnchor + (QPointF(t.dx(), t.dy()) - m_transformAnchor) * factor;
            m_dragTransform = QTransform(t.m11() * factor, t.m12() * factor,
                                        t.m21() * factor, t.m22() * factor, offset.x(), offset.y());
        } else {
            const auto angle = std::atan2(current.y(), current.x())
                - std::atan2(m_transformStart.y(), m_transformStart.x());
            const auto c = qCos(angle);
            const auto s = qSin(angle);
            const auto offset = QPointF(t.dx(), t.dy()) - m_transformAnchor;
            m_dragTransform = QTransform(c * t.m11() - s * t.m12(), s * t.m11() + c * t.m12(),
                c * t.m21() - s * t.m22(), s * t.m21() + c * t.m22(),
                m_transformAnchor.x() + c * offset.x() - s * offset.y(),
                m_transformAnchor.y() + s * offset.x() + c * offset.y());
        }
    } else {
        m_dragOffset = (event->position() - m_dragStart) / scale();
    }
    refreshInteractionGeometry();
    event->accept();
}

void BatchCanvas::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_objectDragIndex >= 0) {
        const auto index = m_objectDragIndex;
        const auto delta = m_dragOffset;
        const auto id = m_sceneObjects.at(index).toMap()
                            .value(QStringLiteral("id")).toString();
        const auto transform = m_dragTransform;
        const bool transformed = m_objectDrag != ObjectDrag::Move && transform != m_initialTransform;
        m_objectDragIndex = -1;
        m_dragOffset = {};
        refreshInteractionGeometry();
        if (!id.isEmpty() && transformed)
            emit objectTransformCommitted(id, {transform.m11(), transform.m12(), transform.m21(),
                                               transform.m22(), transform.dx(), transform.dy()});
        else if (!id.isEmpty() && m_objectDrag == ObjectDrag::Move
                 && (!qFuzzyIsNull(delta.x()) || !qFuzzyIsNull(delta.y())))
            emit objectMoveCommitted(id, delta.x(), delta.y());
        event->accept();
        return;
    }
    if (m_dragIndex < 0)
        return;
    const auto index = m_dragIndex;
    const auto delta = m_dragOffset;
    m_dragIndex = -1;
    m_dragOffset = {};
    update();
    if (!qFuzzyIsNull(delta.x()) || !qFuzzyIsNull(delta.y()))
        emit materialMoveCommitted(index, delta.x(), delta.y());
    event->accept();
}

void BatchCanvas::mouseDoubleClickEvent(QMouseEvent *event)
{
    const auto index = sceneObjectIndexAt(itemToMm(event->position()));
    if (m_editingEnabled && index >= 0) {
        const auto object = m_sceneObjects[index].toMap();
        if (object.value(QStringLiteral("kind")).toString() == QStringLiteral("text")) {
            cancelInteraction();
            const auto id = object.value(QStringLiteral("id")).toString();
            emit objectSelected(id);
            emit textEditRequested(id);
            event->accept();
            return;
        }
    }
    QQuickItem::mouseDoubleClickEvent(event);
}

void BatchCanvas::mouseUngrabEvent()
{
    cancelInteraction();
    QQuickItem::mouseUngrabEvent();
}

void BatchCanvas::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    update();
    emit workspaceTransformChanged();
    emit selectionGeometryChanged();
}

qreal BatchCanvas::scale() const
{
    if (m_artworkOnly) {
        const auto bounds = artworkBounds();
        return qMax<qreal>(0.000001, qMin((width() - 48.0) / qMax(0.01, bounds.width()),
                                        (height() - 48.0) / qMax(0.01, bounds.height())));
    }
    return qMax<qreal>(0.000001, qMin((width() - 48.0) / m_workspaceWidthMm,
                                     (height() - 48.0) / m_workspaceHeightMm));
}

QPointF BatchCanvas::origin() const
{
    const auto s = scale();
    if (m_artworkOnly)
        return QPointF(width() / 2, height() / 2) - artworkBounds().center() * s;
    return {(width() - m_workspaceWidthMm * s) / 2.0,
            (height() - m_workspaceHeightMm * s) / 2.0};
}

QPointF BatchCanvas::itemToMm(const QPointF &point) const { return (point - origin()) / scale(); }

QRectF BatchCanvas::materialRect(int index) const
{
    const auto value = m_materialRects.value(index).toMap();
    return {value.value(QStringLiteral("x")).toReal(), value.value(QStringLiteral("y")).toReal(),
            value.value(QStringLiteral("width")).toReal(), value.value(QStringLiteral("height")).toReal()};
}

QRectF BatchCanvas::displayedMaterialRect(int index) const
{
    auto rect = materialRect(index);
    if (index == m_dragIndex)
        rect.translate(m_dragOffset);
    return rect;
}

QTransform BatchCanvas::sceneObjectTransform(int index, bool includeDrag) const
{
    const auto values = m_sceneObjects.value(index).toMap()
                            .value(QStringLiteral("transform")).toList();
    auto transform = objectTransform(values);
    if (includeDrag && index == m_objectDragIndex) {
        if (m_objectDrag != ObjectDrag::Move)
            return m_dragTransform;
        transform = QTransform(transform.m11(), transform.m12(),
                               transform.m21(), transform.m22(),
                               transform.dx() + m_dragOffset.x(),
                               transform.dy() + m_dragOffset.y());
    }
    return transform;
}

QRectF BatchCanvas::localObjectBounds(int index) const
{
    const auto object = displayedObject(index);
    QRectF localBounds;
    const auto kind = object.value(QStringLiteral("kind")).toString();
    if (kind == QStringLiteral("image")) {
        localBounds = {0.0, 0.0,
                       object.value(QStringLiteral("widthMm")).toReal(),
                       object.value(QStringLiteral("heightMm")).toReal()};
    } else {
        localBounds = displayedPath(index).boundingRect();
    }
    return localBounds;
}

QRectF BatchCanvas::sceneObjectBounds(int index, bool includeDrag) const
{
    return sceneObjectTransform(index, includeDrag).mapRect(localObjectBounds(index));
}

int BatchCanvas::sceneObjectIndexAt(const QPointF &pointMm) const
{
    for (int index = m_sceneObjects.size() - 1; index >= 0; --index) {
        const auto transform = sceneObjectTransform(index, false);
        bool invertible = false;
        const auto inverse = transform.inverted(&invertible);
        const auto tolerance = 5.0 / (scale() * qMax(0.001, std::hypot(transform.m11(), transform.m12())));
        auto bounds = localObjectBounds(index);
        bounds.adjust(-tolerance, -tolerance, tolerance, tolerance);
        if (invertible && bounds.contains(inverse.map(pointMm)))
            return index;
        if (invertible) {
            const auto border = m_borderPaths.value(m_sceneObjects.at(index).toMap().value("id").toString()).path;
            QPainterPathStroker stroke;
            stroke.setWidth(2 * tolerance);
            if (stroke.createStroke(border).contains(inverse.map(pointMm)))
                return index;
        }
    }
    return -1;
}

} // namespace cavo::canvas
