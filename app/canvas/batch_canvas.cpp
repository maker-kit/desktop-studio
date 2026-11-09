#include "app/canvas/batch_canvas.h"

#include <QMouseEvent>
#include <QMatrix4x4>
#include <QPainterPath>
#include <QRegularExpression>
#include <QQuickWindow>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QSGSimpleTextureNode>
#include <QSGTransformNode>
#include <QUrl>
#include <QtMath>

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
    if (!enabled) {
        m_dragIndex = -1;
        m_objectDragIndex = -1;
        m_dragOffset = {};
    }
    update();
    emit editingEnabledChanged();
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

void BatchCanvas::setSceneObjects(const QVariantList &objects)
{
    if (m_sceneObjects == objects)
        return;
    m_sceneObjects = objects;
    m_sceneImages.clear();
    for (const auto &value : m_sceneObjects) {
        const auto object = value.toMap();
        if (object.value(QStringLiteral("kind")).toString() != QStringLiteral("image"))
            continue;
        const auto source = object.value(QStringLiteral("assetSource")).toUrl();
        const auto path = source.toLocalFile();
        if (!path.isEmpty())
            m_sceneImages.insert(path, QImage(path));
    }
    update();
    emit sceneObjectsChanged();
}

QString BatchCanvas::selectedObjectId() const { return m_selectedObjectId; }

void BatchCanvas::setSelectedObjectId(const QString &id)
{
    if (m_selectedObjectId == id)
        return;
    m_selectedObjectId = id;
    update();
    emit selectedObjectIdChanged();
}

qreal BatchCanvas::workspaceScale() const { return scale(); }
qreal BatchCanvas::workspaceOriginX() const { return origin().x(); }
qreal BatchCanvas::workspaceOriginY() const { return origin().y(); }

int BatchCanvas::batchNodeCount() const { return m_batchNodeCount; }

QSGNode *BatchCanvas::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    delete oldNode;
    auto *root = new QSGNode;
    const auto s = scale();
    const auto o = origin();

    QVector<QPointF> grid;
    for (int x = 0; x <= 400; x += 20)
        grid << o + QPointF(x * s, 0) << o + QPointF(x * s, 280 * s);
    for (int y = 0; y <= 280; y += 20)
        grid << o + QPointF(0, y * s) << o + QPointF(400 * s, y * s);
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
        const auto value = m_sceneObjects.at(objectIndex);
        const auto object = value.toMap();
        const auto kind = object.value(QStringLiteral("kind")).toString();
        const auto transform = sceneObjectTransform(objectIndex, true);
        if (kind == QStringLiteral("path") || kind == QStringLiteral("text")) {
            const auto path = parseCanonicalPath(object.value(QStringLiteral("pathData")).toString());
            appendPathLines(kind == QStringLiteral("text") ? objectText : objectPaths,
                            path, transform, o, s);
            continue;
        }
        if (kind != QStringLiteral("image") || !window())
            continue;
        const auto path = object.value(QStringLiteral("assetSource")).toUrl().toLocalFile();
        const auto image = m_sceneImages.value(path);
        if (image.isNull())
            continue;
        auto *texture = window()->createTextureFromImage(image);
        auto *imageNode = new QSGSimpleTextureNode;
        imageNode->setTexture(texture);
        imageNode->setOwnsTexture(true);
        imageNode->setRect(0.0, 0.0,
                           object.value(QStringLiteral("widthMm")).toReal(),
                           object.value(QStringLiteral("heightMm")).toReal());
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

    if (!m_selectedObjectId.isEmpty()) {
        for (int index = 0; index < m_sceneObjects.size(); ++index) {
            if (m_sceneObjects.at(index).toMap().value(QStringLiteral("id")).toString()
                != m_selectedObjectId)
                continue;
            auto bounds = sceneObjectBounds(index, true);
            bounds.adjust(-2.0, -2.0, 2.0, 2.0);
            bounds = QRectF(o + bounds.topLeft() * s, bounds.size() * s);
            QVector<QPointF> selection;
            appendRectLines(selection, bounds);
            root->appendChildNode(makeGeometryNode(QSGGeometry::DrawLines,
                                                   QColor("#176B87"), selection));
            break;
        }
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
    const auto pointMm = itemToMm(event->position());
    const auto objectIndex = sceneObjectIndexAt(pointMm);
    if (objectIndex >= 0) {
        m_objectDragIndex = m_editingEnabled ? objectIndex : -1;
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
    m_dragOffset = (event->position() - m_dragStart) / scale();
    update();
    event->accept();
}

void BatchCanvas::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_objectDragIndex >= 0) {
        const auto index = m_objectDragIndex;
        const auto delta = m_dragOffset;
        const auto id = m_sceneObjects.at(index).toMap()
                            .value(QStringLiteral("id")).toString();
        m_objectDragIndex = -1;
        m_dragOffset = {};
        update();
        if (!id.isEmpty() && (!qFuzzyIsNull(delta.x()) || !qFuzzyIsNull(delta.y())))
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

void BatchCanvas::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    update();
    emit workspaceTransformChanged();
}

qreal BatchCanvas::scale() const
{
    return qMax<qreal>(0.01, qMin((width() - 48.0) / 400.0, (height() - 48.0) / 280.0));
}

QPointF BatchCanvas::origin() const
{
    const auto s = scale();
    return {(width() - 400.0 * s) / 2.0, (height() - 280.0 * s) / 2.0};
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
        transform = QTransform(transform.m11(), transform.m12(),
                               transform.m21(), transform.m22(),
                               transform.dx() + m_dragOffset.x(),
                               transform.dy() + m_dragOffset.y());
    }
    return transform;
}

QRectF BatchCanvas::sceneObjectBounds(int index, bool includeDrag) const
{
    const auto object = m_sceneObjects.value(index).toMap();
    QRectF localBounds;
    const auto kind = object.value(QStringLiteral("kind")).toString();
    if (kind == QStringLiteral("image")) {
        localBounds = {0.0, 0.0,
                       object.value(QStringLiteral("widthMm")).toReal(),
                       object.value(QStringLiteral("heightMm")).toReal()};
    } else {
        localBounds = parseCanonicalPath(object.value(QStringLiteral("pathData")).toString())
                          .boundingRect();
    }
    return sceneObjectTransform(index, includeDrag).mapRect(localBounds);
}

int BatchCanvas::sceneObjectIndexAt(const QPointF &pointMm) const
{
    for (int index = m_sceneObjects.size() - 1; index >= 0; --index) {
        auto bounds = sceneObjectBounds(index, false);
        bounds.adjust(-2.0, -2.0, 2.0, 2.0);
        if (bounds.contains(pointMm))
            return index;
    }
    return -1;
}

} // namespace cavo::canvas
