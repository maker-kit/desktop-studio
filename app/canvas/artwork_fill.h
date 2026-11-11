#pragma once

#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QVariantMap>
#include <QtMath>

namespace cavo::canvas {

inline bool isSolidPattern(const QVariantMap &object)
{
    return object.value("kind").toString() == QStringLiteral("path")
        && !object.value("extensions").toMap().value("cavoPattern").toString().isEmpty();
}

inline QImage patternFill(const QPainterPath &path)
{
    const auto bounds = path.boundingRect();
    if (bounds.isEmpty()) return {};
    const auto factor = qMin(4.0, 2048.0 / qMax(bounds.width(), bounds.height()));
    QImage image(qMax(1, qCeil(bounds.width() * factor)),
                 qMax(1, qCeil(bounds.height() * factor)), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(image.width() / bounds.width(), image.height() / bounds.height());
    painter.translate(-bounds.topLeft());
    painter.fillPath(path, QColor("#D95D48"));
    return image;
}

} // namespace cavo::canvas
