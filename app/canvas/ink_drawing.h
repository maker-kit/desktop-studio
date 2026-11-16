#pragma once

#include <QColor>
#include <QImage>
#include <QPointF>
#include <QRectF>
#include <QPointerEvent>
#include <QTransform>
#include <QVector>
#include <optional>

namespace cavo::canvas {

// Source points use the existing 2D workspace's local millimetres, never screen pixels.
class InkDrawing final {
public:
    struct Point {
        QPointF positionMm;
        qreal pressure = 1;
        bool operator==(const Point &) const = default;
    };
    struct Stroke {
        QVector<Point> points;
        QColor color;
        qreal widthMm = 1;
        bool eraser = false;
        bool operator==(const Stroke &) const = default;
    };

    bool beginStroke(qint64 pointerId, Point point, const QColor &color, qreal widthMm, bool eraser = false);
    bool appendPoint(qint64 pointerId, Point point);
    bool endStroke(qint64 pointerId);
    bool cancelStroke(qint64 pointerId);
    bool cancelStroke() { return cancelStroke(m_pointerId); }
    bool handlePointerEvent(QPointerEvent *event, const QTransform &itemToMm,
                            const QColor &color, qreal widthMm, bool eraser = false);
    bool undo();
    bool redo();
    bool clear();
    bool drawing() const { return m_pending.has_value(); }
    bool canUndo() const { return !drawing() && !m_undo.isEmpty(); }
    bool canRedo() const { return !drawing() && !m_redo.isEmpty(); }
    const QVector<Stroke> &strokes() const { return m_strokes; }
    QImage render(const QRectF &boundsMm, qreal dpi, QString &error) const;
    bool writePng(const QString &path, const QRectF &boundsMm, qreal dpi, QString &error) const;
    QByteArray encodeSource(const QRectF &boundsMm, qreal dpi, QString &error) const;
    static std::optional<InkDrawing> decodeSource(const QByteArray &source, QRectF &boundsMm,
                                                 qreal &dpi, QString &error, bool &unsupported);

private:
    struct Edit { QVector<Stroke> removed, added; };
    void commit(Edit edit);
    QVector<Stroke> m_strokes;
    QVector<Edit> m_undo, m_redo;
    std::optional<Stroke> m_pending;
    qint64 m_pointerId = 0;
    const QPointingDevice *m_inputDevice = nullptr;
};

} // namespace cavo::canvas
