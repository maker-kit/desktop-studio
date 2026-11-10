#include "app/canvas/inline_text_input.h"

#include <QInputMethod>
#include <QGuiApplication>
#include <QJsonArray>
#include <QMouseEvent>
#include <QLineF>
#include <QMap>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QTextBoundaryFinder>
#include <cmath>
#include <limits>

namespace cavo::canvas {

QTransform InlineTextInput::textTransform() const
{
    const auto values = m_original.value("transform").toList();
    if (!m_canvas || values.size() != 6)
        return {};
    const auto s = m_canvas->workspaceScale();
    return {values[0].toDouble() * s, values[1].toDouble() * s,
            values[2].toDouble() * s, values[3].toDouble() * s,
            m_canvas->workspaceOriginX() + values[4].toDouble() * s,
            m_canvas->workspaceOriginY() + values[5].toDouble() * s};
}

QVector<QPointF> InlineTextInput::caretStops() const
{
    const auto glyphs = m_shaped.value("glyphs").toArray();
    QVector<QPointF> stops(m_layoutContent.size() + 1);
    if (glyphs.isEmpty())
        return stops;
    // HarfBuzz clusters are UTF-8 byte offsets; Qt input positions are UTF-16.
    const auto bytes = m_layoutContent.toUtf8();
    QMap<int, QPair<QPointF, QPointF>> clusters;
    for (const auto &value : glyphs) {
        const auto glyph = value.toObject();
        const int byte = qBound(0, glyph.value("cluster").toInt(), int(bytes.size()));
        const int index = QString::fromUtf8(bytes.left(byte)).size();
        const QPointF origin(glyph.value("xMm").toDouble(), glyph.value("yMm").toDouble());
        const QPointF advance(glyph.value("advanceXMm").toDouble(), glyph.value("advanceYMm").toDouble());
        if (!clusters.contains(index))
            clusters.insert(index, {origin, origin});
        clusters[index].second += advance;
    }
    const bool rtl = glyphs.first().toObject().value("cluster").toInt()
        > glyphs.last().toObject().value("cluster").toInt();
    for (auto it = clusters.cbegin(); it != clusters.cend(); ++it) {
        const auto next = std::next(it);
        const int end = next == clusters.cend() ? m_layoutContent.size() : next.key();
        const auto startPoint = rtl ? it.value().second : it.value().first;
        const auto endPoint = rtl ? it.value().first : it.value().second;
        for (int index = it.key(); index <= end; ++index)
            stops[index] = startPoint + (endPoint - startPoint) * (qreal(index - it.key()) / qMax(1, end - it.key()));
    }
    return stops;
}

QRectF InlineTextInput::textRect() const
{
    const auto stops = caretStops();
    const qreal size = m_original.value("sizeMm").toDouble();
    const bool vertical = m_original.value("direction").toString() == "ttb";
    QRectF rect(0, -size, 0.1, size * 1.25);
    for (const auto &stop : stops)
        rect = rect.united(vertical ? QRectF(stop.x() - size, stop.y(), size * 1.25, 0.1)
                                    : QRectF(stop.x(), stop.y() - size, 0.1, size * 1.25));
    return rect;
}

QRectF InlineTextInput::cursorRectangle() const
{
    const auto stops = caretStops();
    const auto caret = stops[qBound(0, displayCursor(), int(stops.size() - 1))];
    const qreal size = m_original.value("sizeMm").toDouble();
    const auto rect = m_original.value("direction").toString() == "ttb"
        ? QRectF(caret.x() - size, caret.y(), size * 1.25, 0)
        : QRectF(caret.x(), caret.y() - size, 0, size * 1.25);
    return textTransform().mapRect(rect).adjusted(-0.5, -0.5, 0.5, 0.5);
}

bool InlineTextInput::contains(const QPointF &point) const
{
    if (!m_active || m_committing)
        return false;
    bool invertible = false;
    const auto local = textTransform().inverted(&invertible).map(point);
    return invertible && textRect().contains(local);
}

int InlineTextInput::positionAt(const QPointF &point) const
{
    const auto stops = caretStops();
    const auto local = textTransform().inverted().map(point);
    const bool vertical = m_original.value("direction").toString() == "ttb";
    QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, m_layoutContent);
    qreal nearest = std::numeric_limits<qreal>::max();
    int position = 0;
    for (int i = 0; i < stops.size(); ++i) {
        graphemes.setPosition(i);
        if (!graphemes.isAtBoundary())
            continue;
        const auto distance = vertical ? qAbs(local.y() - stops[i].y()) : qAbs(local.x() - stops[i].x());
        if (distance < nearest) { nearest = distance; position = i; }
    }
    return qMin(position, int(m_text.size()));
}

void InlineTextInput::mousePressEvent(QMouseEvent *event)
{
    if (!m_preedit.isEmpty()) QGuiApplication::inputMethod()->commit();
    forceActiveFocus(Qt::MouseFocusReason);
    m_cursor = positionAt(event->position());
    if (!event->modifiers().testFlag(Qt::ShiftModifier)) m_anchor = m_cursor;
    changedSelection();
    event->accept();
}

void InlineTextInput::mouseMoveEvent(QMouseEvent *event)
{
    m_cursor = positionAt(event->position());
    changedSelection();
    event->accept();
}

void InlineTextInput::mouseReleaseEvent(QMouseEvent *event) { event->accept(); }

void InlineTextInput::mouseDoubleClickEvent(QMouseEvent *event)
{
    const auto index = positionAt(event->position());
    QTextBoundaryFinder words(QTextBoundaryFinder::Word, m_text);
    words.setPosition(index);
    m_anchor = qMax(0, words.toPreviousBoundary());
    words.setPosition(index);
    const auto end = words.toNextBoundary();
    m_cursor = end < 0 ? m_text.size() : end;
    changedSelection();
    event->accept();
}

QVariant InlineTextInput::inputMethodQuery(Qt::InputMethodQuery query) const
{
    const int cursor = m_preedit.isEmpty() ? m_cursor : m_compositionStart;
    switch (query) {
    case Qt::ImEnabled: return m_active && !m_committing;
    case Qt::ImCursorRectangle: return cursorRectangle();
    case Qt::ImAnchorRectangle: return cursorRectangle();
    case Qt::ImCursorPosition: case Qt::ImAbsolutePosition: return cursor;
    case Qt::ImAnchorPosition: return m_preedit.isEmpty() ? m_anchor : cursor;
    case Qt::ImSurroundingText: return m_text;
    case Qt::ImCurrentSelection: return m_text.mid(qMin(m_cursor, m_anchor), qAbs(m_cursor - m_anchor));
    case Qt::ImTextBeforeCursor: return m_text.left(cursor);
    case Qt::ImTextAfterCursor: return m_text.mid(cursor);
    case Qt::ImHints: return int(Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText);
    default: return QQuickItem::inputMethodQuery(query);
    }
}

QSGNode *InlineTextInput::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    delete oldNode;
    if (!m_active || m_committing)
        return nullptr;
    auto *root = new QSGNode;
    const auto stops = caretStops();
    const auto transform = textTransform();
    const qreal size = m_original.value("sizeMm").toDouble();
    const bool vertical = m_original.value("direction").toString() == "ttb";
    const auto append = [&](const QVector<QPointF> &points, const QColor &color) {
        if (points.isEmpty()) return;
        auto *geometry = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), points.size());
        geometry->setDrawingMode(QSGGeometry::DrawTriangles);
        auto *vertices = geometry->vertexDataAsPoint2D();
        for (int i = 0; i < points.size(); ++i) vertices[i].set(points[i].x(), points[i].y());
        auto *material = new QSGFlatColorMaterial;
        material->setColor(color);
        auto *node = new QSGGeometryNode;
        node->setGeometry(geometry); node->setFlag(QSGNode::OwnsGeometry);
        node->setMaterial(material); node->setFlag(QSGNode::OwnsMaterial);
        root->appendChildNode(node);
    };
    const auto quad = [](QVector<QPointF> &points, const QPolygonF &polygon) {
        points << polygon[0] << polygon[1] << polygon[2] << polygon[0] << polygon[2] << polygon[3];
    };
    QVector<QPointF> selections;
    if (m_preedit.isEmpty()) {
        const auto start = qMin(m_cursor, m_anchor), end = qMin(qMax(m_cursor, m_anchor), int(stops.size() - 1));
        QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, m_layoutContent);
        for (int i = start; i < end;) {
            graphemes.setPosition(i);
            const int next = graphemes.toNextBoundary();
            if (next <= i) break;
            const auto rect = (vertical
                ? QRectF(-size, stops[i].y(), size * 1.25, stops[next].y() - stops[i].y())
                : QRectF(stops[i].x(), -size, stops[next].x() - stops[i].x(), size * 1.25)).normalized();
            quad(selections, transform.map(QPolygonF(rect)));
            i = next;
        }
    }
    append(selections, m_selectionColor);
    QVector<QPointF> caret;
    const auto stop = stops[qBound(0, displayCursor(), int(stops.size() - 1))];
    const auto top = transform.map(stop + (vertical ? QPointF(-size, 0) : QPointF(0, -size)));
    const auto bottom = transform.map(stop + (vertical ? QPointF(size * 0.25, 0) : QPointF(0, size * 0.25)));
    const auto direction = bottom - top;
    const auto length = std::hypot(direction.x(), direction.y());
    const auto normal = length > 0 ? QPointF(-direction.y(), direction.x()) / length * 0.65 : QPointF(0.65, 0);
    if (m_preedit.isEmpty() || m_preeditCursorVisible)
        quad(caret, {top - normal, top + normal, bottom + normal, bottom - normal});
    if (!m_preedit.isEmpty()) {
        const int start = qMin(m_compositionStart, int(stops.size() - 1));
        const int end = qMin(start + int(m_preedit.size()), int(stops.size() - 1));
        const auto rect = (vertical
            ? QRectF(size * 0.12, stops[start].y(), size * 0.025, stops[end].y() - stops[start].y())
            : QRectF(stops[start].x(), size * 0.12, stops[end].x() - stops[start].x(), size * 0.025)).normalized();
        quad(caret, transform.map(QPolygonF(rect)));
    }
    append(caret, m_caretColor);
    return root;
}

} // namespace cavo::canvas
