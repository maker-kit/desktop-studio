#pragma once

#include <QAbstractListModel>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QVariantList>

namespace cavo::project {
class ProjectSession;
}

namespace cavo::layout {

// A nameplate plate is a derived view over a maker-sdk scene object: a closed
// rectangular path tagged in its extensions. LayoutSession never owns authoritative
// geometry; it reads plates back from the project scene snapshot and writes every
// placement change back through atomic, revision-guarded SDK commands.
struct MaterialInstance {
    QString id;      // maker-sdk scene object id
    QString name;
    QRectF rectMm;   // derived: position from transform, size from extensions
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

    void reset(QList<MaterialInstance> items);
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

    // Binds the authoritative project source. Must be called before the layout can
    // add, move, delete or read plates; without it the session stays empty.
    void bindProject(project::ProjectSession *project);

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
    // Rebuilds the derived plate cache from the current project scene snapshot.
    void syncFromScene();

    project::ProjectSession *m_project = nullptr;
    MaterialModel m_materials;
    QString m_photoLabel = QStringLiteral("尚未取得设备照片");
    QString m_photoSource;
    bool m_photoAvailable = false;
    bool m_calibrationValid = false;
    bool m_locked = false;
};

} // namespace cavo::layout
