#include "app/shell/app_controller.h"

#include <QJsonDocument>
#include <QDir>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#include <QtMath>

namespace cavo::shell {

bool AppController::generatePanelPreview()
{
    auto &ctx = projectContext();
    if (workflowBusy() || ctx.project.busy() || ctx.project.sceneRevision() != ctx.project.revision()
        || ctx.process.state() == "ready" || ctx.process.state() == "generating") return false;
    bool supported = false;
    for (const auto &value : ctx.project.space3d().value("definitions").toArray()) {
        const auto generator = value.toObject().value("extensions").toObject().value("generator").toObject();
        if (generator.value("id") == "finger-joint-box"
            && generator.value("params").toObject().value("virtualLaserCut").isObject()) supported = true;
    }
    if (!supported) return false;
    const auto audit = ctx.scene3d.furnitureLayoutAudit();
    const auto layoutId = audit.value("layoutId").toString();
    if (layoutId.isEmpty()) return false;
    const auto root = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/jobs";
    if (!QDir().mkpath(root)) return false;
    ctx.process.requestGenerate();
    if (ctx.project.generateCam({{"panelLayoutId", layoutId}, {"profileId", "cavo-virtual-c-v1"}, {"profileVersion", "1"},
        {"toleranceMm", .05}, {"jobOutputPath", root + "/job-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".gcode"}})) return true;
    ctx.process.setUnavailable(QStringLiteral("无法启动板式盒虚拟加工"));
    return false;
}

bool AppController::generateFurniturePreview(qreal toolDiameter, qreal stepDown)
{
    auto &ctx = projectContext();
    if (workflowBusy() || ctx.project.busy() || ctx.scene3d.furnitureKind() != "single-sheet-table"
        || ctx.scene3d.viewMode() != "layout" || ctx.scene3d.revision() != ctx.project.revision()
        || ctx.process.state() == "ready" || ctx.process.state() == "generating"
        || !qIsFinite(toolDiameter) || toolDiameter < 1 || toolDiameter > 8
        || !qIsFinite(stepDown) || stepDown < 1 || stepDown > 5) return false;
    const auto audit = ctx.scene3d.furnitureLayoutAudit();
    if (audit.isEmpty()) { showToast(QStringLiteral("请先重新生成板件并检查排版")); return false; }
    const auto thickness = ctx.scene3d.furnitureParams().value("materialThicknessMm").toDouble();
    const QJsonObject router{{"toolDiameterMm", toolDiameter}, {"stockThicknessMm", thickness},
        {"stepDownMm", stepDown}, {"stockAllowanceMm", 0}, {"insideCornerRelief", "dogbone"},
        {"tabs", QJsonObject{{"widthMm", 8}, {"heightMm", 2}, {"countPerOuterContour", 4}}}};
    ctx.process.requestGenerate();
    if (!ctx.project.generateCam({{"furnitureLayoutId", QJsonValue::fromVariant(audit.value("layoutId"))},
        {"router", router}, {"toleranceMm", .05}})) {
        ctx.process.setUnavailable(QStringLiteral("无法启动整板刀路预览"));
        return false;
    }
    return true;
}

void AppController::cancelFurniturePreview()
{
    auto &ctx = projectContext();
    if (ctx.process.state() == "generating") {
        emit ctx.project.camCancelRequested();
        return;
    }
    if (ctx.process.plan().value("process") == "router2.5d" || ctx.process.plan().contains("panelProcess")) beginProcessEdit();
}

bool AppController::exportFurniturePlan(const QString &destination, const QString &sourceRoot,
                                       qulonglong revision, const QString &planHash)
{
    const auto &ctx = projectContext();
    const auto plan = QJsonObject::fromVariantMap(ctx.process.plan());
    if (ctx.project.busy() || ctx.process.state() != "ready" || destination.isEmpty()
        || sourceRoot != ctx.project.projectRoot() || revision != ctx.project.revision()
        || ctx.scene3d.revision() != revision || plan.value("sourceRevision").toInteger(-1) != qint64(revision)
        || planHash.isEmpty() || plan.value("planHash") != planHash || plan.value("schemaVersion") != 3
        || plan.value("process") != "router2.5d" || plan.value("physicalMachine") != false
        || plan.value("validation") != "virtual-geometry-only") return false;
    QSaveFile file(destination);
    const auto data = QJsonDocument(plan).toJson(QJsonDocument::Indented);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        showToast(QStringLiteral("无法导出整板预览计划：") + file.errorString());
        return false;
    }
    return true;
}

} // namespace cavo::shell
