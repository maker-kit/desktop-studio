#include "app/canvas/ink_drawing.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtMath>

namespace cavo::canvas {
namespace {
constexpr qsizetype maximumBytes = 64 * 1024 * 1024;
constexpr qsizetype maximumPoints = 1000000;

bool validOutput(const QRectF &bounds, qreal dpi)
{
    return qIsFinite(bounds.x()) && qIsFinite(bounds.y()) && qIsFinite(bounds.width())
        && qIsFinite(bounds.height()) && !bounds.isEmpty() && qIsFinite(dpi) && dpi > 0;
}
} // namespace

QByteArray InkDrawing::encodeSource(const QRectF &boundsMm, qreal dpi, QString &error) const
{
    error.clear();
    if (drawing() || !validOutput(boundsMm, dpi)) {
        error = QStringLiteral("笔画尚未结束，或绘图范围与分辨率无效");
        return {};
    }
    QJsonArray strokes;
    qsizetype count = 0;
    for (const auto &stroke : m_strokes) {
        count += stroke.points.size();
        if (count > maximumPoints) { error = QStringLiteral("笔迹源超过一百万个采样点"); return {}; }
        QJsonArray points;
        for (const auto &point : stroke.points)
            points.append(QJsonArray{point.positionMm.x(), point.positionMm.y(), point.pressure});
        const auto color = stroke.color.rgba64();
        strokes.append(QJsonObject{{"points", points}, {"widthMm", stroke.widthMm}, {"eraser", stroke.eraser},
            {"rgba16", QJsonArray{color.red(), color.green(), color.blue(), color.alpha()}}});
    }
    const auto source = QJsonDocument(QJsonObject{{"schemaVersion", 1}, {"codec", "maker-desktop-ink"},
        {"rendererVersion", 1}, {"unit", "mm"}, {"boundsMm", QJsonArray{boundsMm.x(), boundsMm.y(), boundsMm.width(), boundsMm.height()}},
        {"dpi", dpi}, {"strokes", strokes}}).toJson(QJsonDocument::Compact);
    if (source.size() > maximumBytes) { error = QStringLiteral("笔迹源超过 64 MiB"); return {}; }
    return source;
}

std::optional<InkDrawing> InkDrawing::decodeSource(const QByteArray &source, QRectF &boundsMm,
                                                  qreal &dpi, QString &error, bool &unsupported)
{
    unsupported = false;
    error = QStringLiteral("笔迹源内容无效，保留当前图片只读");
    if (source.isEmpty() || source.size() > maximumBytes) return {};
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(source, &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) return {};
    const auto object = document.object();
    if (object.value("codec") != "maker-desktop-ink" || object.value("schemaVersion") != 1
        || object.value("rendererVersion") != 1 || object.value("unit") != "mm") {
        unsupported = true;
        error = QStringLiteral("暂不支持此笔迹源版本，保留当前图片只读");
        return {};
    }
    const auto bounds = object.value("boundsMm").toArray();
    if (bounds.size() != 4 || !object.value("dpi").isDouble() || !object.value("strokes").isArray()) return {};
    for (const auto &value : bounds) if (!value.isDouble()) return {};
    const QRectF resolved(bounds[0].toDouble(), bounds[1].toDouble(), bounds[2].toDouble(), bounds[3].toDouble());
    const auto resolution = object.value("dpi").toDouble();
    if (!validOutput(resolved, resolution)) return {};
    InkDrawing drawing;
    qsizetype count = 0;
    for (const auto &value : object.value("strokes").toArray()) {
        if (!value.isObject()) return {};
        const auto record = value.toObject();
        const auto color = record.value("rgba16").toArray(), points = record.value("points").toArray();
        if (color.size() != 4 || points.isEmpty() || !record.value("eraser").isBool()
            || !record.value("widthMm").isDouble() || record.value("widthMm").toDouble() <= 0) return {};
        for (const auto &channel : color)
            if (!channel.isDouble() || channel.toDouble() < 0 || channel.toDouble() > 65535
                || channel.toInteger(-1) != channel.toDouble()) return {};
        count += points.size();
        if (count > maximumPoints) return {};
        Stroke stroke{{}, QColor::fromRgba64(color[0].toInt(), color[1].toInt(), color[2].toInt(), color[3].toInt()),
            record.value("widthMm").toDouble(), record.value("eraser").toBool()};
        for (const auto &pointValue : points) {
            const auto point = pointValue.toArray();
            if (point.size() != 3) return {};
            for (const auto &coordinate : point) if (!coordinate.isDouble()) return {};
            const auto pressure = point[2].toDouble();
            if (pressure < 0 || pressure > 1) return {};
            stroke.points.append({{point[0].toDouble(), point[1].toDouble()}, pressure});
        }
        drawing.m_strokes.append(std::move(stroke));
    }
    boundsMm = resolved;
    dpi = resolution;
    error.clear();
    return drawing;
}

} // namespace cavo::canvas
