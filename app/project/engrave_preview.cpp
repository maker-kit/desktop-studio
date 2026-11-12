#include "app/project/engrave_preview.h"

#include <QCborArray>
#include <QCborMap>
#include <QCborStreamReader>
#include <QCborValue>
#include <QJsonArray>
#include <QRegularExpression>
#include <array>
#include <limits>

namespace cavo::project {

EngravePreviewPtr EngravePreview::decode(const QByteArray &sequence, const QJsonObject &plan,
                                       const QJsonObject &request, QString &error)
{
    error.clear();
    const auto fail = [&]() -> EngravePreviewPtr {
        error = QStringLiteral("点预览与源工程、材料或计划不一致");
        return {};
    };
    static const QRegularExpression hashPattern(QStringLiteral("^sha256:[0-9a-f]{64}$"));
    const auto hash = plan.value("planHash").toString();
    const auto count = plan.value("pointCount").toInteger(-1);
    const bool persistent = request.contains("setupId");
    if (persistent ? (request.value("setupId").toString().isEmpty()
            || plan.value("setupId") != request.value("setupId") || plan.value("marginMm") != request.value("marginMm"))
        : (plan.contains("setupId") || plan.contains("marginMm"))) return fail();
    if (sequence.isEmpty() || sequence.size() > 128LL * 1024 * 1024
        || plan.value("schemaVersion").toInt() != (persistent ? 2 : 1) || !hashPattern.match(hash).hasMatch()
        || plan.value("sourceRevision") != request.value("sourceRevision")
        || plan.value("sourceNodeId") != request.value("nodeId")
        || plan.value("assetHash") != request.value("assetHash")
        || plan.value("materialBoundsMm") != request.value("materialBoundsMm")
        || plan.value("physicalMachine") != QJsonValue(false)
        || plan.value("validation").toString() != QStringLiteral("virtual-runtime-only")
        || plan.value("unit").toString() != QStringLiteral("mm")
        || plan.value("coordinateSystem").toString() != QStringLiteral("right-handed-z-up")
        || plan.value("ordering").toString() != QStringLiteral("source")
        || count < 1 || count > 1000000) return fail();
    const auto material = request.value("materialBoundsMm").toObject();
    const auto usable = plan.value("usableBoundsMm").toObject();
    const auto margin = request.value("marginMm").toDouble(qQNaN());
    if (!qIsFinite(margin) || margin < 0) return fail();
    for (const auto &name : {QStringLiteral("min"), QStringLiteral("max")}) {
        const auto bounds = material.value(name).toArray(), actual = usable.value(name).toArray();
        if (bounds.size() != 3 || actual.size() != 3) return fail();
        for (int axis = 0; axis < 3; ++axis)
            if (actual[axis].toDouble(qQNaN()) != bounds[axis].toDouble(qQNaN()) + (name == "min" ? margin : -margin)) return fail();
    }
    qsizetype offset = 0;
    const auto read = [&](QCborMap &map) {
        QCborStreamReader reader(sequence.constData() + offset, sequence.size() - offset);
        const auto value = QCborValue::fromCbor(reader);
        if (reader.lastError() != QCborError::NoError || reader.currentOffset() <= 0 || !value.isMap()) return false;
        offset += reader.currentOffset();
        map = value.toMap();
        return true;
    };
    QCborMap header;
    if (!read(header) || header.value("schemaVersion").toInteger() != 1
        || header.value("planHash").toString() != hash
        || header.value("sourceRevision").toInteger() != plan.value("sourceRevision").toInteger()
        || header.value("pointCount").toInteger() != count
        || header.value("unit").toString() != QStringLiteral("mm")
        || header.value("coordinateSystem").toString() != QStringLiteral("right-handed-z-up")
        || header.value("boundsMm").toJsonValue() != plan.value("pointBoundsMm")) return fail();

    auto points = std::make_shared<PointAsset>();
    points->positions.reserve(count);
    std::array<double, 3> low, high;
    low.fill(std::numeric_limits<double>::infinity());
    high.fill(-std::numeric_limits<double>::infinity());
    qint64 batchIndex = 0;
    while (offset < sequence.size()) {
        QCborMap batch;
        if (!read(batch) || batch.value("batchIndex").toInteger(-1) != batchIndex++) return fail();
        const auto entries = batch.value("points").toArray();
        if (entries.isEmpty() || entries.size() > 2048 || points->positions.size() + entries.size() > count) return fail();
        for (const auto &entry : entries) {
            const auto point = entry.toMap();
            const auto position = point.value("positionMm").toArray();
            if (point.value("sourceIndex").toInteger(-1) != points->positions.size() || position.size() != 3) return fail();
            QVector3D render;
            for (int axis = 0; axis < 3; ++axis) {
                const auto value = position[axis].toDouble(qQNaN());
                if (!qIsFinite(value) || !qIsFinite(static_cast<float>(value))) return fail();
                low[axis] = qMin(low[axis], value); high[axis] = qMax(high[axis], value);
                render[axis] = value;
            }
            points->positions.append(render);
        }
    }
    const auto bounds = plan.value("pointBoundsMm").toObject();
    if (points->positions.size() != count || bounds.value("min").toArray() != QJsonArray{low[0], low[1], low[2]}
        || bounds.value("max").toArray() != QJsonArray{high[0], high[1], high[2]}) return fail();
    points->minimum = QVector3D(low[0], low[1], low[2]);
    points->maximum = QVector3D(high[0], high[1], high[2]);
    points->authorMinimum = low; points->authorMaximum = high;
    return std::make_shared<const EngravePreview>(EngravePreview{plan, std::move(points)});
}

} // namespace cavo::project
