#include "app/project/maker_sdk_adapter.h"

#include <QCborStreamReader>
#include <QCborValue>
#include <QRegularExpression>
#include <QSet>

namespace cavo::project {
namespace {

QJsonObject layoutAudit(const QJsonObject &scene, const QString &id)
{
    for (const auto &value : scene.value("layers").toArray()) {
        const auto audit = value.toObject().value("cavoFurnitureLayout").toObject();
        if (audit.value("layoutId") == id) return audit;
    }
    return {};
}

QJsonArray layoutObjects(const QJsonObject &scene, const QJsonObject &audit)
{
    QJsonArray objects;
    for (const auto &part : audit.value("parts").toArray())
        for (const auto &value : scene.value("objects").toArray())
            if (value.toObject().value("id") == part.toObject().value("layoutObjectId")) objects.append(value);
    return objects;
}

bool hash(const QJsonValue &value)
{
    static const QRegularExpression pattern("^sha256:[0-9a-f]{64}$");
    return pattern.match(value.toString()).hasMatch();
}

PortResult mismatch()
{
    return PortResult::failure("router_mismatch", QStringLiteral("整板刀路与冻结的排版、参数或预览不一致"));
}

} // namespace

PortResult MakerSdkAdapter::freezeRouterRequest(std::uint64_t revision, const QJsonObject &context,
                                               QJsonObject &request, QJsonObject &frozen)
{
    const auto cap = m_capabilities.value("cam").toObject().value("router2.5d").toObject();
    if (cap.value("planSchemaVersion") != 3 || cap.value("requestField") != "furnitureLayoutId"
        || cap.value("jobReader") != false || cap.value("physicalMachine") != false
        || cap.value("validation") != "virtual-geometry-only")
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持整板虚拟刀路"));
    if (context.contains("jobOutputPath") || context.value("furnitureLayoutId").toString().isEmpty())
        return PortResult::failure("invalid_argument", QStringLiteral("整板预览不生成设备作业"));
    const auto source = snapshot();
    if (!source.ok) return source;
    if (source.payload.value("revision").toInteger(-1) != qint64(revision))
        return PortResult::failure("revision_conflict", QStringLiteral("排版已变化，请重新生成整板预览"));
    const auto scene = source.payload.value("scene").toObject();
    const auto audit = layoutAudit(scene, context.value("furnitureLayoutId").toString());
    const auto objects = layoutObjects(scene, audit);
    if (audit.value("schemaVersion") != 1 || objects.size() != 5)
        return PortResult::failure("invalid_layout", QStringLiteral("请重新生成板件并完成排版检查"));
    request.insert("furnitureLayoutId", context.value("furnitureLayoutId"));
    request.insert("router", context.value("router"));
    frozen = request;
    frozen.insert("layoutAudit", audit);
    frozen.insert("layoutObjects", objects);
    return PortResult::success();
}

PortResult MakerSdkAdapter::validateRouterPlan(const QJsonObject &plan, const QJsonObject &poll,
                                              const QJsonObject &current)
{
    const auto id = m_camRequest.value("furnitureLayoutId");
    const auto router = m_camRequest.value("router").toObject();
    const auto profile = plan.value("machineProfile").toObject();
    const auto requestedProfile = m_camRequest.value("machineProfile").toObject();
    const auto scene = current.value("scene").toObject();
    const auto audit = layoutAudit(scene, id.toString());
    if (plan.value("schemaVersion") != 3 || plan.value("process") != "router2.5d"
        || poll.value("process") != "router2.5d" || plan.value("furnitureLayoutId") != id
        || poll.value("furnitureLayoutId") != id || plan.value("sourceRevision") != m_camRequest.value("sourceRevision")
        || plan.value("planHash") != poll.value("planHash") || !hash(plan.value("planHash"))
        || !hash(plan.value("layoutContourHash")) || audit != m_camRequest.value("layoutAudit")
        || layoutObjects(scene, audit) != m_camRequest.value("layoutObjects")
        || profile.value("id") != requestedProfile.value("id") || profile.value("version") != requestedProfile.value("version")
        || profile.value("physicalMachine") != false || profile.value("validation") != "virtual-geometry-only"
        || plan.value("physicalMachine") != false || poll.value("physicalMachine") != false
        || plan.value("validation") != "virtual-geometry-only" || poll.value("validation") != "virtual-geometry-only"
        || plan.value("tool").toObject().value("diameterMm") != router.value("toolDiameterMm")
        || plan.value("stock").toObject().value("thicknessMm") != router.value("stockThicknessMm")
        || plan.value("stock").toObject().value("allowanceMm") != router.value("stockAllowanceMm")
        || plan.value("stepDownMm") != router.value("stepDownMm") || plan.value("requestedTabs") != router.value("tabs")
        || plan.value("insideCornerRelief") != router.value("insideCornerRelief")
        || plan.value("toleranceMm") != m_camRequest.value("toleranceMm")) return mismatch();
    QSet<QString> covered;
    for (const auto &value : plan.value("operations").toArray()) {
        const auto operation = value.toObject();
        bool found = false;
        for (const auto &partValue : audit.value("parts").toArray()) {
            const auto part = partValue.toObject();
            if (part.value("partId") == operation.value("partId")
                && part.value("layoutObjectId") == operation.value("layoutObjectId")) found = true;
        }
        if (!found || (operation.value("kind") != "router-profile-inside" && operation.value("kind") != "router-profile-outside")) return mismatch();
        covered.insert(operation.value("partId").toString());
    }
    return covered.size() == 5 ? PortResult::success() : mismatch();
}

PortResult MakerSdkAdapter::takeRouterPreview(QJsonObject &payload)
{
    QByteArray data;
    const auto read = readTaskReader(m_taskTakePreviewReader, data, 64LL * 1024 * 1024);
    if (!read.ok) return read;
    qsizetype offset = 0;
    auto next = [&]() {
        QCborStreamReader reader(data.constData() + offset, data.size() - offset);
        const auto value = QCborValue::fromCbor(reader);
        if (reader.lastError() != QCborError::NoError || reader.currentOffset() <= 0 || !value.isMap()) return QJsonObject{};
        offset += reader.currentOffset();
        return value.toJsonValue().toObject();
    };
    const auto plan = payload.value("plan").toObject();
    const auto header = next();
    if (header.value("schemaVersion") != 1 || header.value("process") != "router2.5d"
        || header.value("planHash") != plan.value("planHash") || header.value("sourceRevision") != plan.value("sourceRevision")
        || header.value("bounds") != plan.value("bounds") || header.value("unit") != "mm") return mismatch();
    QJsonArray passes;
    const auto operations = plan.value("operations").toArray();
    for (qsizetype index = 0; index < operations.size(); ++index) {
        const auto operation = operations[index].toObject();
        for (const auto &depth : operation.value("depthPassesMm").toArray()) {
            if (offset >= data.size()) return mismatch();
            const auto pass = next();
            if (pass.value("batchIndex").toInteger(-1) != passes.size()
                || pass.value("operationIndex").toInteger(-1) != index || pass.value("depthMm") != depth
                || pass.value("path") != operation.value("compensatedPath")
                || pass.value("kind") != operation.value("kind") || pass.value("partId") != operation.value("partId")
                || pass.value("layoutObjectId") != operation.value("layoutObjectId") || pass.value("tabs") != operation.value("tabs")
                || pass.value("tabTopDepthMm") != operation.value("tabTopDepthMm")
                || pass.value("tabLimited") != operation.value("tabLimitedPassesMm").toArray().contains(depth)) return mismatch();
            passes.append(pass);
        }
    }
    if (passes.isEmpty() || offset != data.size()) return mismatch();
    payload.insert("preview", QJsonObject{{"mediaType", "application/cbor-seq"}, {"byteSize", data.size()},
        {"header", header}, {"routerPasses", passes}});
    return PortResult::success();
}

} // namespace cavo::project
