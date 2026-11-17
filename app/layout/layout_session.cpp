#include "app/layout/layout_session.h"

#include <QUuid>

namespace cavo::layout {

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

void MaterialModel::append(MaterialInstance material)
{
    const auto row = m_items.size();
    beginInsertRows({}, row, row);
    m_items.append(std::move(material));
    endInsertRows();
}

bool MaterialModel::moveBy(int row, const QPointF &deltaMm)
{
    if (row < 0 || row >= m_items.size())
        return false;
    m_items[row].rectMm.translate(deltaMm);
    emit dataChanged(index(row), index(row), {XRole, YRole});
    return true;
}

void MaterialModel::clear()
{
    if (m_items.isEmpty())
        return;
    beginResetModel();
    m_items.clear();
    endResetModel();
}

const QList<MaterialInstance> &MaterialModel::items() const { return m_items; }

LayoutSession::LayoutSession(QObject *parent) : QObject(parent) {}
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

void LayoutSession::addMaterial()
{
    const auto count = m_materials.items().size();
    const auto column = count % 3;
    const auto row = count / 3;
    m_materials.append({QUuid::createUuid().toString(QUuid::WithoutBraces),
                        QStringLiteral("铭牌 %1").arg(count + 1),
                        QRectF(35.0 + column * 96.0, 48.0 + row * 72.0, 82.0, 46.0), 0.0});
    invalidate(QStringLiteral("材料布局已修改"));
    emit materialRectsChanged();
    emit canLockChanged();
}

void LayoutSession::clearMaterials()
{
    m_materials.clear();
    invalidate(QStringLiteral("材料布局已清空"));
    emit materialRectsChanged();
    emit canLockChanged();
}

bool LayoutSession::moveMaterial(int index, qreal dxMm, qreal dyMm)
{
    if (m_locked || !m_materials.moveBy(index, {dxMm, dyMm}))
        return false;
    invalidate(QStringLiteral("材料位置已修改"));
    emit materialRectsChanged();
    return true;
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
    if (wasLocked)
        emit lockedChanged();
    emit layoutInvalidated(reason);
}

} // namespace cavo::layout
