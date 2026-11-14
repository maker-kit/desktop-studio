#pragma once

#include "app/scene3d/scene_renderer.h"
#include <QQuickItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace cavo::scene3d {

class SceneViewport : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Scene3dSession *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(QColor backgroundColor READ backgroundColor WRITE setBackgroundColor NOTIFY backgroundColorChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool showMaterial READ showMaterial WRITE setShowMaterial NOTIFY showMaterialChanged)
    Q_PROPERTY(bool moveMode READ moveMode WRITE setMoveMode NOTIFY moveModeChanged)
    Q_PROPERTY(bool editable READ editable WRITE setEditable NOTIFY editableChanged)
    Q_PROPERTY(QColor accentColor READ accentColor WRITE setAccentColor NOTIFY paletteChanged)
    Q_PROPERTY(QColor foregroundColor READ foregroundColor WRITE setForegroundColor NOTIFY paletteChanged)
    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY paletteChanged)
public:
    explicit SceneViewport(QQuickItem *parent = nullptr);
    ~SceneViewport() override;
    Scene3dSession *session() const { return m_session; }
    void setSession(Scene3dSession *session);
    QColor backgroundColor() const { return m_background; }
    void setBackgroundColor(const QColor &color);
    QString status() const { return m_status; }
    bool showMaterial() const { return m_showMaterial; }
    void setShowMaterial(bool value);
    bool moveMode() const { return m_moveMode; }
    void setMoveMode(bool value);
    bool editable() const { return m_editable; }
    void setEditable(bool value);
    QColor accentColor() const { return m_accent; }
    void setAccentColor(const QColor &value);
    QColor foregroundColor() const { return m_foreground; }
    void setForegroundColor(const QColor &value);
    bool darkMode() const { return m_darkMode; }
    void setDarkMode(bool value);
    Q_INVOKABLE void fit();
    Q_INVOKABLE void setView(const QString &name);
    Q_INVOKABLE void zoom(qreal steps);
    Q_INVOKABLE void cancelInteraction() { cancelGesture(); }
    QString pick(const QPointF &position) const;
    const SceneCamera &camera() const { return m_camera; }

signals:
    void sessionChanged();
    void backgroundColorChanged();
    void statusChanged();
    void showMaterialChanged();
    void moveModeChanged();
    void editableChanged();
    void paletteChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mouseUngrabEvent() override;

private:
    void synchronize();
    void requestFrame();
    void invalidateFrames();
    void advance();
    void setStatus(const QString &status);
    void refreshStatus();
    void cancelGesture();
    QPointer<Scene3dSession> m_session;
    RenderScene m_scene;
    SceneCamera m_camera;
    QColor m_background = QColor("#F1F3F6");
    QColor m_accent = QColor("#087E8B"), m_foreground = QColor("#202733");
    bool m_darkMode = false;
    QString m_selectionKey;
    project::MeshAssetPtr m_selectionMesh;
    QString m_status, m_rendererError;
    QString m_sourceRoot;
    quint64 m_sourceRevision = 0;
    std::unique_ptr<SceneRenderer> m_renderer;
    std::shared_ptr<SceneFrame> m_frame;
    struct ReadState { std::shared_ptr<SceneFrame> frame; };
    std::shared_ptr<ReadState> m_readState = std::make_shared<ReadState>();
    QMetaObject::Connection m_recordConnection;
    QTimer m_poll;
    quint64 m_generation = 1;
    quint64 m_minGeneration = 1;
    QSize m_pixelSize;
    bool m_requested = true, m_fitPending = true, m_rendererAttempted = false;
    QPointF m_press, m_last;
    bool m_showMaterial = true;
    bool m_moveMode = false, m_editable = false;
    bool m_pressed = false, m_moveGesture = false, m_dragged = false;
};

} // namespace cavo::scene3d
