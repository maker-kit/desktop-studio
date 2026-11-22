#include "app/layout/layout_session.h"

#include "app/project/project_session.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QUuid>

namespace cavo::layout {

namespace {

// Host-side convention tagging a scene object as a nameplate plate. The plate stays
// an ordinary maker-sdk closed path object; this marker lives only in its extensions,
// which the SDK stores and reads back verbatim without schema changes.
const QString kPlateRoleKey = QStringLiteral("cavoRole");
const QString kPlateRoleValue = QStringLiteral("nameplate");
const QString kPlateWidthKey = QStringLiteral("plateWidthMm");
const QString kPlateHeightKey = QStringLiteral("plateHeightMm");

constexpr double kDefaultPlateWidthMm = 82.0;
constexpr double kDefaultPlateHeightMm = 46.0;

bool isPlate(const QVariantMap &object)
{
    return object.value(QStringLiteral("extensions")).toMap()
               .value(kPlateRoleKey).toString() == kPlateRoleValue;
}

// Closed rectangle path in the plate's local coordinates. Position is carried by the
// object transform; CAM consumes this as a cut contour like any other closed path.
QString plateOutline(double widthMm, double heightMm)
{
    return QStringLiteral("M0 0 L%1 0 L%1 %2 L0 %2 Z")
        .arg(widthMm, 0, 'f', 3)
        .arg(heightMm, 0, 'f', 3);
}

} // namespace

MaterialModel::MaterialModel(QObject *parent) : QAbstractListModel(parent) {}

int MaterialModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_items.size();
}

QVariant MaterialModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const auto &item = m_items.at(index.row());
    switch (role) {
    case IdRole: return item.id;
    case NameRole: return item.name;
    case XRole: return item.rectMm.x();
    case YRole: return item.rectMm.y();
    case WidthRole: return item.rectMm.width();
    case HeightRole: return item.rectMm.height();
    case RotationRole: return item.rotation;
    default: return {};
    }
}

QHash<int, QByteArray> MaterialModel::roleNames() const
{
    return {{IdRole, "materialId"}, {NameRole, "name"}, {XRole, "xMm"}, {YRole, "yMm"},
            {WidthRole, "widthMm"}, {HeightRole, "heightMm"}, {RotationRole, "rotation"}};
}

void MaterialModel::reset(QList<MaterialInstance> items)
{
    beginResetModel();
    m_items = std::move(items);
    endResetModel();
}

const QList<MaterialInstance> &MaterialModel::items() const { return m_items; }

LayoutSession::LayoutSession(QObject *parent) : QObject(parent) {}

void LayoutSession::bindProject(project::ProjectSession *project)
{
    if (m_project == project)
        return;
    if (m_project)
        m_project->disconnect(this);
    m_project = project;
    if (m_project) {
        // The project scene is the single authoritative source for plate geometry.
        // Any scene change (manual, AI, undo, refresh) re-derives the plate cache.
        connect(m_project, &project::ProjectSession::sceneChanged,
                this, &LayoutSession::syncFromScene);
        // A new project root means a different fact source; drop host-side lock.
        connect(m_project, &project::ProjectSession::projectRootChanged, this, [this] {
            if (m_locked)
                invalidate(QStringLiteral("已切换工程"));
        });
    }
    syncFromScene();
}

QAbstractListModel *LayoutSession::materials() { return &m_materials; }

QVariantList LayoutSession::materialRects() const
{
    QVariantList result;
    for (const auto &item : m_materials.items()) {
        result.append(QVariantMap{{QStringLiteral("x"), item.rectMm.x()},
                                  {QStringLiteral("y"), item.rectMm.y()},
                                  {QStringLiteral("width"), item.rectMm.width()},
                                  {QStringLiteral("height"), item.rectMm.height()},
                                  {QStringLiteral("name"), item.name}});
    }
    return result;
}

bool LayoutSession::photoAvailable() const { return m_photoAvailable; }
QString LayoutSession::photoLabel() const { return m_photoLabel; }
QString LayoutSession::photoSource() const { return m_photoSource; }
bool LayoutSession::calibrationValid() const { return m_calibrationValid; }
bool LayoutSession::locked() const { return m_locked; }
bool LayoutSession::canLock() const
{
    return (!m_photoAvailable || m_calibrationValid) && !m_materials.items().isEmpty() && !m_locked;
}

void LayoutSession::syncFromScene()
{
    QList<MaterialInstance> plates;
    if (m_project) {
        for (const auto &value : m_project->sceneObjects()) {
            const auto object = value.toMap();
            if (!isPlate(object))
                continue;
            const auto transform = object.value(QStringLiteral("transform")).toList();
            if (transform.size() != 6)
                continue;
            const auto extensions = object.value(QStringLiteral("extensions")).toMap();
            const auto widthMm = extensions.value(kPlateWidthKey, kDefaultPlateWidthMm).toDouble();
            const auto heightMm = extensions.value(kPlateHeightKey, kDefaultPlateHeightMm).toDouble();
            MaterialInstance plate;
            plate.id = object.value(QStringLiteral("id")).toString();
            plate.name = object.value(QStringLiteral("name")).toString();
            plate.rectMm = QRectF(transform.at(4).toDouble(), transform.at(5).toDouble(),
                                  widthMm, heightMm);
            plates.append(std::move(plate));
        }
    }
    m_materials.reset(std::move(plates));
    emit materialRectsChanged();
    emit canLockChanged();
}

void LayoutSession::addMaterial()
{
    if (!m_project)
        return;
    const auto count = m_materials.items().size();
    const auto column = count % 3;
    const auto row = count / 3;
    const double xMm = 35.0 + column * 96.0;
    const double yMm = 48.0 + row * 72.0;
    const auto id = QStringLiteral("plate-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QJsonObject object{
        {QStringLiteral("id"), id},
        {QStringLiteral("layerId"), QStringLiteral("layer-default")},
        {QStringLiteral("name"), QStringLiteral("铭牌 %1").arg(count + 1)},
        {QStringLiteral("transform"), QJsonArray{1.0, 0.0, 0.0, 1.0, xMm, yMm}},
        {QStringLiteral("output"), true},
        {QStringLiteral("kind"), QStringLiteral("path")},
        {QStringLiteral("d"), plateOutline(kDefaultPlateWidthMm, kDefaultPlateHeightMm)},
        {QStringLiteral("fillRule"), QStringLiteral("nonzero")},
        {QStringLiteral("laser"), QJsonObject{{QStringLiteral("mode"), QStringLiteral("cut")},
                                              {QStringLiteral("powerPercent"), 20.0},
                                              {QStringLiteral("feedMmMin"), 800.0},
                                              {QStringLiteral("repeat"), 1},
                                              {QStringLiteral("airAssist"), false}}},
        {QStringLiteral("extensions"), QJsonObject{{kPlateRoleKey, kPlateRoleValue},
                                                   {kPlateWidthKey, kDefaultPlateWidthMm},
                                                   {kPlateHeightKey, kDefaultPlateHeightMm}}}};
    // Authoritative add: a revision-guarded atomic SDK command. The scene snapshot
    // that comes back re-derives the plate list; no local geometry is invented here.
    m_project->applyCommand(QStringLiteral("addObject"), {{QStringLiteral("object"), object}});
}

void LayoutSession::clearMaterials()
{
    if (!m_project)
        return;
    QJsonArray ids;
    for (const auto &item : m_materials.items())
        ids.append(item.id);
    if (ids.isEmpty())
        return;
    m_project->applyCommand(QStringLiteral("deleteObjects"), {{QStringLiteral("ids"), ids}});
}

bool LayoutSession::moveMaterial(int index, qreal dxMm, qreal dyMm)
{
    if (!m_project || m_locked || index < 0 || index >= m_materials.items().size())
        return false;
    const auto id = m_materials.items().at(index).id;
    // Gesture end commits one atomic, revision-guarded translate. On conflict the SDK
    // rejects it and the authoritative snapshot is restored on the next sceneChanged.
    return m_project->applyCommand(QStringLiteral("translateObjects"),
                                   {{QStringLiteral("ids"), QJsonArray{id}},
                                    {QStringLiteral("dxMm"), dxMm},
                                    {QStringLiteral("dyMm"), dyMm}});
}

void LayoutSession::confirmPlacement()
{
    if (!canLock())
        return;
    m_locked = true;
    emit lockedChanged();
    emit canLockChanged();
    emit layoutLocked();
}

void LayoutSession::unlockPlacement()
{
    invalidate(QStringLiteral("用户解除材料锁定"));
}

void LayoutSession::setPhoto(QString label, bool calibrationValid, QString source)
{
    m_photoLabel = std::move(label);
    m_photoSource = std::move(source);
    m_photoAvailable = true;
    m_calibrationValid = calibrationValid;
    invalidate(QStringLiteral("设备照片已更新"));
    emit photoChanged();
    emit canLockChanged();
}

void LayoutSession::clearPhoto(const QString &reason)
{
    m_photoLabel = reason;
    m_photoSource.clear();
    m_photoAvailable = false;
    m_calibrationValid = false;
    invalidate(reason);
    emit photoChanged();
    emit canLockChanged();
}

void LayoutSession::invalidate(const QString &reason)
{
    const auto wasLocked = m_locked;
    m_locked = false;
    if (wasLocked) {
        emit lockedChanged();
        emit canLockChanged();
    }
    emit layoutInvalidated(reason);
}

} // namespace cavo::layout
