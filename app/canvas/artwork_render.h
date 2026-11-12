#pragma once

#include <QImage>
#include <QPainterPath>
#include <QRectF>
#include <QTransform>
#include <QVariantList>

class QPainter;

namespace cavo::canvas {

QPainterPath parseCanonicalPath(const QString &source);
void paintArtwork(QPainter &painter, const QVariantList &objects, const QTransform &view);
QImage artworkTexture(const QVariantList &objects, const QRectF &bounds);

} // namespace cavo::canvas
