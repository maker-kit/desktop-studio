#pragma once

#include <QAbstractListModel>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QVariantList>

namespace cavo::layout {

struct MaterialInstance {
    QString id;
    QString name;
    QRectF rectMm;
    qreal rotation = 0.0;
};

class MaterialModel final : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole, XRole, YRole, WidthRole, HeightRole, RotationRole };
    Q_ENUM(Role)

    explicit MaterialModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void append(MaterialInstance material);
    bool moveBy(int row, const QPointF &deltaMm);
    void clear();
    [[nodiscard]] const QList<MaterialInstance> &items() const;

private:
    QList<MaterialInstance> m_items;
};

class LayoutSession final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QAbstractListModel *materials READ materials CONSTANT)
    Q_PROPERTY(QVariantList materialRects READ materialRects NOTIFY materialRectsChanged)
    Q_PROPERTY(bool photoAvailable READ photoAvailable NOTIFY photoChanged)
    Q_PROPERTY(QString photoLabel READ photoLabel NOTIFY photoChanged)
    Q_PROPERTY(QString photoSource READ photoSource NOTIFY photoChanged)
    Q_PROPERTY(bool calibrationValid READ calibrationValid NOTIFY photoChanged)
    Q_PROPERTY(bool locked READ locked NOTIFY lockedChanged)
    Q_PROPERTY(bool canLock READ canLock NOTIFY canLockChanged)

public:
    explicit LayoutSession(QObject *parent = nullptr);

    [[nodiscard]] QAbstractListModel *materials();
    [[nodiscard]] QVariantList materialRects() const;
    [[nodiscard]] bool photoAvailable() const;
    [[nodiscard]] QString photoLabel() const;
    [[nodiscard]] QString photoSource() const;
    [[nodiscard]] bool calibrationValid() const;
    [[nodiscard]] bool locked() const;
    [[nodiscard]] bool canLock() const;

    Q_INVOKABLE void addMaterial();
    Q_INVOKABLE void clearMaterials();
    Q_INVOKABLE bool moveMaterial(int index, qreal dxMm, qreal dyMm);
    Q_INVOKABLE void confirmPlacement();
    Q_INVOKABLE void unlockPlacement();
    void setPhoto(QString label, bool calibrationValid, QString source = {});
    void clearPhoto(const QString &reason);

signals:
    void materialRectsChanged();
    void photoChanged();
    void lockedChanged();
    void canLockChanged();
    void layoutInvalidated(const QString &reason);
    void layoutLocked();

private:
    void invalidate(const QString &reason);

    MaterialModel m_materials;
    QString m_photoLabel = QStringLiteral("尚未取得设备照片");
    QString m_photoSource;
    bool m_photoAvailable = false;
    bool m_calibrationValid = false;
    bool m_locked = false;
};

} // namespace cavo::layout
