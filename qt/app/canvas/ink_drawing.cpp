#include "app/canvas/ink_drawing.h"

#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QSinglePointEvent>
#include <QtMath>
#include <limits>

namespace cavo::canvas {
namespace {
bool validPoint(const InkDrawing::Point &point)
{
    return qIsFinite(point.positionMm.x()) && qIsFinite(point.positionMm.y())
        && qIsFinite(point.pressure) && point.pressure >= 0 && point.pressure <= 1;
}

QPainterPath strokeOutline(const InkDrawing::Stroke &stroke)
{
    QPainterPath outline;
    outline.setFillRule(Qt::WindingFill);
    for (qsizetype i = 0; i < stroke.points.size(); ++i) {
        const auto &point = stroke.points[i];
        const auto radius = stroke.widthMm * qMax(qreal(.05), point.pressure) / 2;
        outline.addEllipse(point.positionMm, radius, radius);
        if (!i) continue;
        const auto &previous = stroke.points[i - 1];
        const auto delta = point.positionMm - previous.positionMm;
        const auto length = qHypot(delta.x(), delta.y());
        if (length == 0) continue;
        const QPointF normal(-delta.y() / length, delta.x() / length);
        const auto previousRadius = stroke.widthMm * qMax(qreal(.05), previous.pressure) / 2;
        outline.moveTo(previous.positionMm + normal * previousRadius);
        outline.lineTo(previous.positionMm - normal * previousRadius);
        outline.lineTo(point.positionMm - normal * radius);
        outline.lineTo(point.positionMm + normal * radius);
        outline.closeSubpath();
    }
    return outline;
}
} // namespace

bool InkDrawing::beginStroke(qint64 pointerId, Point point, const QColor &color, qreal widthMm, bool eraser)
{
    if (drawing() || !validPoint(point) || !color.isValid() || !qIsFinite(widthMm) || widthMm <= 0)
        return false;
    m_pointerId = pointerId;
    m_inputDevice = nullptr;
    m_pending = Stroke{{point}, color, widthMm, eraser};
    return true;
}

bool InkDrawing::appendPoint(qint64 pointerId, Point point)
{
    if (!drawing() || pointerId != m_pointerId || !validPoint(point)) return false;
    m_pending->points.append(point);
    return true;
}

bool InkDrawing::endStroke(qint64 pointerId)
{
    if (!drawing() || pointerId != m_pointerId) return false;
    auto stroke = std::move(*m_pending);
    m_pending.reset();
    commit({{}, {std::move(stroke)}});
    return true;
}

bool InkDrawing::cancelStroke(qint64 pointerId)
{
    if (!drawing() || pointerId != m_pointerId) return false;
    m_pending.reset();
    return true;
}

bool InkDrawing::handlePointerEvent(QPointerEvent *event, const QTransform &itemToMm,
                                    const QColor &color, qreal widthMm, bool eraser)
{
    if (!event || !event->pointingDevice() || !itemToMm.isAffine() || !itemToMm.isInvertible()) return false;
    const auto accepted = [event](bool handled) {
        if (handled) event->accept();
        return handled;
    };
    switch (event->type()) {
    case QEvent::MouseButtonPress: case QEvent::MouseMove: case QEvent::MouseButtonRelease:
    case QEvent::TabletPress: case QEvent::TabletMove: case QEvent::TabletRelease:
    case QEvent::TouchBegin: case QEvent::TouchUpdate: case QEvent::TouchEnd: break;
    case QEvent::TouchCancel:
        return accepted(m_inputDevice == event->pointingDevice() && cancelStroke(m_pointerId));
    default: return false;
    }
    if (drawing() && m_inputDevice != event->pointingDevice()) return false;
    for (const auto &point : event->points()) {
        const auto pressure = event->pointingDevice()->capabilities().testFlag(QInputDevice::Capability::Pressure)
            ? point.pressure() : 1;
        const Point sample{itemToMm.map(point.position()), pressure};
        if (point.state() == QEventPoint::State::Pressed && !drawing()) {
            if (const auto single = dynamic_cast<QSinglePointEvent *>(event);
                single && single->button() != Qt::LeftButton) return false;
            if (!beginStroke(point.id(), sample, color, widthMm, eraser)) return false;
            m_inputDevice = event->pointingDevice();
        } else if (drawing() && point.id() == m_pointerId) {
            if (point.state() == QEventPoint::State::Updated) return accepted(appendPoint(point.id(), sample));
            if (point.state() == QEventPoint::State::Released) {
                if (!appendPoint(point.id(), sample)) return false;
                return accepted(endStroke(point.id()));
            }
            continue;
        } else continue;
        return accepted(true);
    }
    return false;
}

void InkDrawing::commit(Edit edit)
{
    m_strokes.resize(m_strokes.size() - edit.removed.size());
    m_strokes.append(edit.added);
    m_undo.append(std::move(edit));
    m_redo.clear();
}

bool InkDrawing::undo()
{
    if (!canUndo()) return false;
    auto edit = m_undo.takeLast();
    m_strokes.resize(m_strokes.size() - edit.added.size());
    m_strokes.append(edit.removed);
    m_redo.append(std::move(edit));
    return true;
}

bool InkDrawing::redo()
{
    if (!canRedo()) return false;
    auto edit = m_redo.takeLast();
    m_strokes.resize(m_strokes.size() - edit.removed.size());
    m_strokes.append(edit.added);
    m_undo.append(std::move(edit));
    return true;
}

bool InkDrawing::clear()
{
    if (drawing() || m_strokes.isEmpty()) return false;
    commit({m_strokes, {}});
    return true;
}

QImage InkDrawing::render(const QRectF &boundsMm, qreal dpi, QString &error) const
{
    error.clear();
    const auto pixelsPerMm = dpi / 25.4;
    const auto pixelWidth = boundsMm.width() * pixelsPerMm;
    const auto pixelHeight = boundsMm.height() * pixelsPerMm;
    if (!qIsFinite(dpi) || dpi <= 0 || !qIsFinite(boundsMm.x()) || !qIsFinite(boundsMm.y())
        || !qIsFinite(boundsMm.width()) || !qIsFinite(boundsMm.height()) || boundsMm.isEmpty()
        || !qIsFinite(pixelWidth) || !qIsFinite(pixelHeight)
        || pixelWidth <= 0 || pixelHeight <= 0 || pixelWidth > 32768 || pixelHeight > 32768
        || dpi / .0254 > std::numeric_limits<int>::max()) {
        error = QStringLiteral("绘图范围或输出分辨率无效，图片最多为 6400 万像素。两边均须不超过 32768 像素。");
        return {};
    }
    const auto width = qCeil(pixelWidth), height = qCeil(pixelHeight);
    if (qint64(width) * height > 64000000) {
        error = QStringLiteral("输出图片超过 6400 万像素，请降低分辨率。");
        return {};
    }
    QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) { error = QStringLiteral("无法分配绘图图片。"); return {}; }
    image.fill(Qt::transparent);
    image.setDotsPerMeterX(qRound(dpi / .0254));
    image.setDotsPerMeterY(qRound(dpi / .0254));
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setTransform(QTransform(pixelsPerMm, 0, 0, pixelsPerMm,
        -boundsMm.x() * pixelsPerMm, -boundsMm.y() * pixelsPerMm));
    const auto paintStroke = [&painter](const Stroke &stroke) {
        painter.setCompositionMode(stroke.eraser ? QPainter::CompositionMode_Clear : QPainter::CompositionMode_SourceOver);
        // Fill each stroke once so translucent overlaps within one stroke keep their intended alpha.
        painter.fillPath(strokeOutline(stroke), stroke.color);
    };
    for (const auto &stroke : m_strokes) paintStroke(stroke);
    if (m_pending) paintStroke(*m_pending);
    return image;
}

bool InkDrawing::writePng(const QString &path, const QRectF &boundsMm, qreal dpi, QString &error) const
{
    if (drawing()) { error = QStringLiteral("请先结束当前笔画。"); return false; }
    const auto image = render(boundsMm, dpi, error);
    if (image.isNull()) return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !image.save(&file, "PNG") || !file.commit()) {
        error = QStringLiteral("无法保存透明 PNG：") + file.errorString();
        return false;
    }
    return true;
}
} // namespace cavo::canvas
