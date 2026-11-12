#include "app/project/geometry_asset.h"

#include <QDataStream>
#include <QtMath>
#include <limits>

namespace cavo::project {

MeshAssetPtr MeshAsset::decode(const QByteArray &bytes, QString &error)
{
    error.clear();
    const auto invalid = [&error] {
        error = QStringLiteral("三维网格资产格式或索引无效");
        return MeshAssetPtr{};
    };
    if (bytes.size() < 24 || bytes.first(8) != QByteArrayLiteral("CAVOMSH1")) return invalid();
    QDataStream stream(bytes);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
    stream.skipRawData(8);
    quint64 vertices = 0, triangles = 0;
    stream >> vertices >> triangles;
    const auto available = static_cast<quint64>(bytes.size() - 24);
    if (vertices == 0 || triangles == 0 || vertices > available / 12 || triangles > available / 12
        || vertices > std::numeric_limits<int>::max() || triangles > std::numeric_limits<int>::max() / 3
        || vertices * 12 + triangles * 12 != available) return invalid();
    auto mesh = std::make_shared<MeshAsset>();
    mesh->positions.reserve(static_cast<qsizetype>(vertices));
    mesh->indices.reserve(static_cast<qsizetype>(triangles * 3));
    for (quint64 i = 0; i < vertices; ++i) {
        float x, y, z;
        stream >> x >> y >> z;
        if (!qIsFinite(x) || !qIsFinite(y) || !qIsFinite(z)) return invalid();
        const QVector3D position(x, y, z);
        mesh->positions.append(position);
        if (i == 0) mesh->minimum = mesh->maximum = position;
        for (int axis = 0; axis < 3; ++axis) {
            mesh->minimum[axis] = qMin(mesh->minimum[axis], position[axis]);
            mesh->maximum[axis] = qMax(mesh->maximum[axis], position[axis]);
        }
    }
    for (quint64 i = 0; i < triangles * 3; ++i) {
        quint32 index;
        stream >> index;
        if (index >= vertices) return invalid();
        mesh->indices.append(index);
    }
    if (stream.status() != QDataStream::Ok || !stream.atEnd()) return invalid();
    return mesh;
}

PointAssetPtr PointAsset::decode(const QByteArray &bytes, QString &error)
{
    error.clear();
    const auto invalid = [&error] {
        error = QStringLiteral("点资产必须是有效的毫米坐标 CSV（x_mm,y_mm,z_mm）");
        return PointAssetPtr{};
    };
    if (bytes.size() > 64LL * 1024 * 1024 || !bytes.isValidUtf8()) return invalid();
    const auto text = QString::fromUtf8(bytes);
    const auto lines = QStringView(text).split(u'\n');
    if (lines.isEmpty() || lines.first().trimmed() != u"x_mm,y_mm,z_mm") return invalid();
    auto asset = std::make_shared<PointAsset>();
    for (qsizetype line = 1; line < lines.size(); ++line) {
        if (lines[line].trimmed().isEmpty()) continue;
        if (asset->positions.size() >= 1000000) return invalid();
        const auto fields = lines[line].split(u',');
        if (fields.size() != 3) return invalid();
        QVector3D point;
        for (int axis = 0; axis < 3; ++axis) {
            bool valid;
            const auto value = fields[axis].trimmed().toDouble(&valid);
            if (!valid || !qIsFinite(value) || !qIsFinite(static_cast<float>(value))) return invalid();
            point[axis] = static_cast<float>(value);
            if (asset->positions.isEmpty()) asset->authorMinimum[axis] = asset->authorMaximum[axis] = value;
            else {
                asset->authorMinimum[axis] = qMin(asset->authorMinimum[axis], value);
                asset->authorMaximum[axis] = qMax(asset->authorMaximum[axis], value);
            }
        }
        if (asset->positions.isEmpty()) asset->minimum = asset->maximum = point;
        else for (int axis = 0; axis < 3; ++axis) {
            asset->minimum[axis] = qMin(asset->minimum[axis], point[axis]);
            asset->maximum[axis] = qMax(asset->maximum[axis], point[axis]);
        }
        asset->positions.append(point);
    }
    if (asset->positions.isEmpty()) return invalid();
    return asset;
}

} // namespace cavo::project
