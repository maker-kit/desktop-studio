#include "app/canvas/artwork_render.h"
#include "app/canvas/artwork_fill.h"
#include <QImageReader>
#include <QRegularExpression>
#include <QUrl>

namespace cavo::canvas {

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

void paintArtwork(QPainter &painter, const QVariantList &objects, const QTransform &view)
{
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const auto transform = [&](const QVariantMap &object) {
        const auto t = object.value("transform").toList();
        return t.size() == 6 ? QTransform(t[0].toDouble(),t[1].toDouble(),t[2].toDouble(),t[3].toDouble(),t[4].toDouble(),t[5].toDouble()) * view : view;
    };
    for (const auto &value : objects) {
        const auto object = value.toMap();
        if (object.value("kind").toString() != "image") continue;
        QImageReader reader(object.value("assetSource").toUrl().toLocalFile());
        const auto size = reader.size();
        if (size.isEmpty()) continue;
        if (size.width() > 2048 || size.height() > 2048) reader.setScaledSize(size.scaled(2048,2048,Qt::KeepAspectRatio));
        const auto image = reader.read();
        painter.save(); painter.setTransform(transform(object));
        painter.drawImage(QRectF(0,0,object.value("widthMm").toDouble(),object.value("heightMm").toDouble()), image);
        painter.restore();
    }
    for (const auto *kind : {"path", "text"}) {
        painter.setPen(QPen(QString::fromLatin1(kind) == "path" ? QColor("#D95D48") : QColor("#24786E"), 1));
        for (const auto &value : objects) {
            const auto object = value.toMap();
            if (object.value("kind").toString() != kind) continue;
            auto path = parseCanonicalPath(object.value("pathData").toString());
            path.setFillRule(object.value("fillRule").toString() == "evenodd" ? Qt::OddEvenFill : Qt::WindingFill);
            path = transform(object).map(path);
            if (isSolidPattern(object)) painter.fillPath(path, QColor("#D95D48"));
            else painter.drawPath(path);
        }
    }
    painter.setPen(QPen(QColor("#D95D48"), 1));
    for (const auto &value : objects) {
        const auto object = value.toMap();
        painter.drawPath(transform(object).map(parseCanonicalPath(object.value("border").toMap().value("pathD").toString())));
    }
}

QImage artworkTexture(const QVariantList &objects, const QRectF &bounds)
{
    if (objects.isEmpty() || bounds.isEmpty()) return {};
    const auto factor = 2048. / qMax(bounds.width(), bounds.height());
    QImage image(qMax(1,qCeil(bounds.width()*factor)),qMax(1,qCeil(bounds.height()*factor)),QImage::Format_RGBA8888);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    paintArtwork(painter, objects, QTransform(factor,0,0,factor,-bounds.x()*factor,-bounds.y()*factor));
    painter.end();
    return image;
}

} // namespace cavo::canvas
