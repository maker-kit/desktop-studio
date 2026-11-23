#pragma once

#include <QByteArray>
#include <QMetaType>
#include <QString>
#include <QVector>
#include <QVector3D>
#include <QVector2D>
#include <memory>
#include <array>

namespace cavo::project {

struct MeshAsset {
    QVector<QVector2D> textureCoordinates;
    QVector<QVector3D> positions;
    QVector<quint32> indices;
    QVector3D minimum;
    QVector3D maximum;
    static std::shared_ptr<const MeshAsset> decode(const QByteArray &bytes, QString &error);
};

using MeshAssetPtr = std::shared_ptr<const MeshAsset>;

struct PointAsset {
    QVector<QVector3D> positions;
    QVector3D minimum, maximum;
    std::array<double, 3> authorMinimum{}, authorMaximum{};
    static std::shared_ptr<const PointAsset> decode(const QByteArray &bytes, QString &error);
};

using PointAssetPtr = std::shared_ptr<const PointAsset>;

} // namespace cavo::project

Q_DECLARE_METATYPE(cavo::project::MeshAssetPtr)
Q_DECLARE_METATYPE(cavo::project::PointAssetPtr)
