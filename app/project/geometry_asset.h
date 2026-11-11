#pragma once

#include <QByteArray>
#include <QMetaType>
#include <QString>
#include <QVector>
#include <QVector3D>
#include <memory>

namespace cavo::project {

struct MeshAsset {
    QVector<QVector3D> positions;
    QVector<quint32> indices;
    QVector3D minimum;
    QVector3D maximum;
    static std::shared_ptr<const MeshAsset> decode(const QByteArray &bytes, QString &error);
};

using MeshAssetPtr = std::shared_ptr<const MeshAsset>;

} // namespace cavo::project

Q_DECLARE_METATYPE(cavo::project::MeshAssetPtr)
