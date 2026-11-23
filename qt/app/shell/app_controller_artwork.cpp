#include "app/shell/app_controller.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>
#include <QtMath>

namespace cavo::shell {
namespace {

const QJsonObject &artworkCatalog()
{
    static const auto catalog = [] {
        QFile file(QStringLiteral(":/qt/qml/Cavo/Studio/app/shell/assets/artwork/catalog.json"));
        if (!file.open(QIODevice::ReadOnly))
            return QJsonObject{};
        return QJsonDocument::fromJson(file.readAll()).object();
    }();
    return catalog;
}

QVariantList catalogEntries(const QString &section, bool border)
{
    QVariantList result;
    for (const auto &entry : artworkCatalog().value(section).toArray()) {
        auto item = entry.toObject();
        const auto style = border
            ? QStringLiteral("fill='none' stroke='black' stroke-width='2' stroke-linejoin='round' stroke-linecap='round'")
            : QStringLiteral("fill='black'");
        const auto dash = item.value(QStringLiteral("dashArray")).toString();
        const auto svg = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='-5 -5 110 110'><path %1 %2 d='%3'/></svg>")
                             .arg(style, dash.isEmpty() ? QString{} : QStringLiteral("stroke-dasharray='%1'").arg(dash),
                                  item.value(QStringLiteral("d")).toString());
        item.insert(QStringLiteral("thumbnail"),
                    QStringLiteral("data:image/svg+xml,") + QString::fromLatin1(QUrl::toPercentEncoding(svg)));
        result.append(item.toVariantMap());
    }
    return result;
}

} // namespace

QVariantList AppController::patterns() const
{
    return catalogEntries(QStringLiteral("patterns"), false);
}

QVariantList AppController::borderPreviews() const
{
    return catalogEntries(QStringLiteral("borderPreviews"), true);
}

bool AppController::artworkEditable() const
{
    const auto phase = m_device.jobPhase();
    const bool readOnly = projectContext().process.state() == QStringLiteral("ready")
        || projectContext().process.state() == QStringLiteral("generating")
        || phase == QStringLiteral("downloading") || phase == QStringLiteral("downloaded")
        || phase == QStringLiteral("loaded") || phase == QStringLiteral("running");
    return !aiDraft() && !proposalScene() && projectContext().project.revision() > 0
        && !projectContext().project.busy() && !workflowBusy() && !readOnly;
}

bool AppController::setSelectedBorder(const QVariantMap &design)
{
    if (!artworkEditable()) {
        showToast(QStringLiteral("请先返回编辑，再修改边框"));
        return false;
    }
    const auto object = selectedSceneObject();
    const auto kind = object.value("kind").toString();
    if (kind != QStringLiteral("path") && kind != QStringLiteral("text") && kind != QStringLiteral("image")) {
        showToast(QStringLiteral("请选择有面积的二维对象"));
        return false;
    }
    const auto requested = QJsonObject::fromVariantMap(design);
    const auto style = requested.value("style").toObject();
    if (!projectContext().project.supportedBorderStyles().contains(style.value("kind").toString())) {
        showToast(QStringLiteral("此版本暂不支持该边框样式"));
        return false;
    }
    const auto padding = requested.value("paddingMm");
    const auto laser = requested.value("laser");
    const auto mode = laser.toObject().value("mode").toString();
    if (mode == QStringLiteral("cut") && (style.value("kind") == QStringLiteral("dash")
        || style.value("kind") == QStringLiteral("corners"))) {
        showToast(QStringLiteral("此边框为开放路径，仅支持描线"));
        return false;
    }
    if (!padding.isDouble() || !qIsFinite(padding.toDouble()) || padding.toDouble() < 0
        || (requested.value("output").toBool() && !laser.isObject())
        || (laser.isObject() && mode != QStringLiteral("engraveLine") && mode != QStringLiteral("cut"))) {
        showToast(QStringLiteral("边框间距或加工参数无效"));
        return false;
    }
    const QJsonObject border{{"style", style}, {"paddingMm", padding},
        {"output", requested.value("output").toBool()}, {"laser", laser.isObject() ? laser : QJsonValue::Null}};
    const auto current = object.value("border").toObject();
    if (current.value("style") == border.value("style") && current.value("paddingMm") == border.value("paddingMm")
        && current.value("output") == border.value("output") && current.value("laser") == border.value("laser"))
        return true;
    return projectContext().project.applyCommand(QStringLiteral("setObjectBorder"), {{"id", projectContext().selectedObjectId}, {"border", border}});
}

void AppController::setSelectedProcessMode(const QString &mode)
{
    if (!artworkEditable() || (mode != QStringLiteral("engraveFill")
        && mode != QStringLiteral("engraveLine") && mode != QStringLiteral("cut")))
        return;
    auto object = selectedSceneObject();
    auto laser = object.value("laser").toObject();
    if (object.isEmpty() || laser.isEmpty() || laser.value("mode").toString() == mode)
        return;
    laser.insert("mode", mode);
    if (mode == QStringLiteral("engraveFill")) {
        if (!laser.value("lineIntervalMm").isDouble()) laser.insert("lineIntervalMm", 0.2);
    } else {
        laser.remove("lineIntervalMm");
    }
    object.insert("laser", laser);
    if (!projectContext().project.replaceObject(object))
        showToast(QStringLiteral("无法更新当前对象加工方式"));
}

bool AppController::removeSelectedBorder(const QString &id, qulonglong revision, const QString &root)
{
    if (!artworkEditable() || id != projectContext().selectedObjectId || root != projectContext().project.projectRoot()
        || revision != projectContext().project.revision() || !selectedSceneObject().value("border").isObject()
        || !projectContext().project.supportedBorderStyles().contains(selectedSceneObject().value("border").toObject()
                .value("style").toObject().value("kind").toString())) {
        showToast(QStringLiteral("对象或编辑状态已变化，请重新选择要移除的边框"));
        return false;
    }
    return projectContext().project.applyCommand(QStringLiteral("setObjectBorder"), {{"id", id}, {"border", QJsonValue::Null}});
}

void AppController::applyPattern(const QString &key, const QVariantMap &geometry)
{
    if (!artworkEditable()) {
        showToast(QStringLiteral("请先返回编辑，再修改图案"));
        return;
    }
    QJsonObject pattern;
    for (const auto &entry : artworkCatalog().value(QStringLiteral("patterns")).toArray()) {
        if (entry.toObject().value(QStringLiteral("key")).toString() == key) {
            pattern = entry.toObject();
            break;
        }
    }
    if (pattern.isEmpty())
        return;

    auto object = selectedSceneObject();
    const bool replace = object.value(QStringLiteral("kind")).toString() == QStringLiteral("path")
        && object.value(QStringLiteral("extensions")).toObject().value(QStringLiteral("cavoRole")).toString().isEmpty();
    if (replace) {
        const auto width = geometry.value(QStringLiteral("localWidth")).toDouble();
        const auto height = geometry.value(QStringLiteral("localHeight")).toDouble();
        const auto x = geometry.value(QStringLiteral("localX")).toDouble();
        const auto y = geometry.value(QStringLiteral("localY")).toDouble();
        if (geometry.value(QStringLiteral("objectId")).toString() != projectContext().selectedObjectId
            || !qIsFinite(width) || !qIsFinite(height) || !qIsFinite(x) || !qIsFinite(y)
            || width <= 0.0 || height <= 0.0) {
            showToast(QStringLiteral("请重新选择要修改的图形"));
            return;
        }
        const auto t = object.value(QStringLiteral("transform")).toArray();
        if (t.size() != 6)
            return;
        // All catalog artwork uses the same 100 x 100 bounds. Fit that artwork
        // into the old local bounds before applying the existing affine transform.
        const auto a = t.at(0).toDouble(), b = t.at(1).toDouble();
        const auto c = t.at(2).toDouble(), d = t.at(3).toDouble();
        object.insert(QStringLiteral("transform"), QJsonArray{
            a * width / 100.0, b * width / 100.0, c * height / 100.0, d * height / 100.0,
            t.at(4).toDouble() + a * x + c * y, t.at(5).toDouble() + b * x + d * y});
    } else {
        const auto id = QStringLiteral("pattern-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        object = {{QStringLiteral("id"), id},
                  {QStringLiteral("layerId"), QStringLiteral("layer-default")},
                  {QStringLiteral("output"), true},
                  {QStringLiteral("kind"), QStringLiteral("path")},
                  {QStringLiteral("transform"), QJsonArray{0.4, 0.0, 0.0, 0.4, 52.0, 52.0}},
                  {QStringLiteral("laser"), QJsonObject{
                       {QStringLiteral("mode"), QStringLiteral("engraveFill")},
                       {QStringLiteral("powerPercent"), 18.0},
                       {QStringLiteral("feedMmMin"), 1200.0},
                       {QStringLiteral("repeat"), 1},
                       {QStringLiteral("airAssist"), false},
                       {QStringLiteral("lineIntervalMm"), 0.2}}}};
    }
    object.insert(QStringLiteral("name"), pattern.value(QStringLiteral("label")));
    object.insert(QStringLiteral("d"), pattern.value(QStringLiteral("d")));
    object.insert(QStringLiteral("fillRule"), QStringLiteral("nonzero"));
    auto extensions = object.value(QStringLiteral("extensions")).toObject();
    extensions.insert(QStringLiteral("cavoPattern"), key);
    object.insert(QStringLiteral("extensions"), extensions);
    const auto accepted = replace ? projectContext().project.replaceObject(object)
        : projectContext().project.addObject(object, projectContext().scene3d.surfaceContext());
    if (accepted && !replace)
        projectContext().pendingSelectionId = object.value(QStringLiteral("id")).toString();
    if (!accepted)
        showToast(QStringLiteral("无法更新图案，请稍后重试"));
}

} // namespace cavo::shell
