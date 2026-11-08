#include "app/canvas/batch_canvas.h"

#include <QMouseEvent>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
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

QColor BatchCanvas::canvasColor() const { return m_canvasColor; }

void BatchCanvas::setCanvasColor(const QColor &color)
{
    if (m_canvasColor == color)
        return;
    m_canvasColor = color;
    update();
    emit canvasColorChanged();
}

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

    const auto nodeCount = root->childCount();
    if (m_batchNodeCount != nodeCount) {
        m_batchNodeCount = nodeCount;
        emit batchNodeCountChanged();
    }
    return root;
}

void BatchCanvas::mousePressEvent(QMouseEvent *event)
{
    if (m_layoutLocked) {
        event->ignore();
        return;
    }
    const auto pointMm = itemToMm(event->position());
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
    if (m_dragIndex < 0)
        return;
    m_dragOffset = (event->position() - m_dragStart) / scale();
    update();
    event->accept();
}

void BatchCanvas::mouseReleaseEvent(QMouseEvent *event)
{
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

} // namespace cavo::canvas
