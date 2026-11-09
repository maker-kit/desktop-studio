#pragma once

#include <QPointF>
#include <QHash>
#include <QImage>
#include <QQuickItem>
#include <QTransform>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace cavo::canvas {

class BatchCanvas : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList materialRects READ materialRects WRITE setMaterialRects NOTIFY materialRectsChanged)
    Q_PROPERTY(bool layoutLocked READ layoutLocked WRITE setLayoutLocked NOTIFY layoutLockedChanged)
    Q_PROPERTY(bool editingEnabled READ editingEnabled WRITE setEditingEnabled NOTIFY editingEnabledChanged)
    Q_PROPERTY(QColor canvasColor READ canvasColor WRITE setCanvasColor NOTIFY canvasColorChanged)
    Q_PROPERTY(QVariantList previewSegments READ previewSegments WRITE setPreviewSegments NOTIFY previewSegmentsChanged)
    Q_PROPERTY(QVariantList previewRasterRows READ previewRasterRows WRITE setPreviewRasterRows NOTIFY previewRasterRowsChanged)
    Q_PROPERTY(QVariantList sceneObjects READ sceneObjects WRITE setSceneObjects NOTIFY sceneObjectsChanged)
    Q_PROPERTY(QString selectedObjectId READ selectedObjectId WRITE setSelectedObjectId NOTIFY selectedObjectIdChanged)
    Q_PROPERTY(qreal workspaceScale READ workspaceScale NOTIFY workspaceTransformChanged)
    Q_PROPERTY(qreal workspaceOriginX READ workspaceOriginX NOTIFY workspaceTransformChanged)
    Q_PROPERTY(qreal workspaceOriginY READ workspaceOriginY NOTIFY workspaceTransformChanged)
    Q_PROPERTY(int batchNodeCount READ batchNodeCount NOTIFY batchNodeCountChanged)
    Q_PROPERTY(QVariantList selectionCorners READ selectionCorners NOTIFY selectionGeometryChanged)
    Q_PROPERTY(QPointF rotationHandle READ rotationHandle NOTIFY selectionGeometryChanged)
    Q_PROPERTY(QVariantMap selectionGeometry READ selectionGeometry NOTIFY selectionGeometryChanged)

public:
    explicit BatchCanvas(QQuickItem *parent = nullptr);

    [[nodiscard]] QVariantList materialRects() const;
    void setMaterialRects(const QVariantList &rects);
    [[nodiscard]] bool layoutLocked() const;
    void setLayoutLocked(bool locked);
    [[nodiscard]] bool editingEnabled() const;
    void setEditingEnabled(bool enabled);
    [[nodiscard]] QColor canvasColor() const;
    void setCanvasColor(const QColor &color);
    [[nodiscard]] QVariantList previewSegments() const;
    void setPreviewSegments(const QVariantList &segments);
    [[nodiscard]] QVariantList previewRasterRows() const;
    void setPreviewRasterRows(const QVariantList &rows);
    [[nodiscard]] QVariantList sceneObjects() const;
    void setSceneObjects(const QVariantList &objects);
    [[nodiscard]] QString selectedObjectId() const;
    void setSelectedObjectId(const QString &id);
    [[nodiscard]] qreal workspaceScale() const;
    [[nodiscard]] qreal workspaceOriginX() const;
    [[nodiscard]] qreal workspaceOriginY() const;
    [[nodiscard]] int batchNodeCount() const;
    [[nodiscard]] QVariantList selectionCorners() const;
    [[nodiscard]] QPointF rotationHandle() const;
    [[nodiscard]] QVariantMap selectionGeometry() const;
    Q_INVOKABLE bool cancelInteraction();

signals:
    void materialRectsChanged();
    void layoutLockedChanged();
    void editingEnabledChanged();
    void canvasColorChanged();
    void previewSegmentsChanged();
    void previewRasterRowsChanged();
    void sceneObjectsChanged();
    void selectedObjectIdChanged();
    void workspaceTransformChanged();
    void batchNodeCountChanged();
    void materialMoveCommitted(int index, qreal dxMm, qreal dyMm);
    void objectSelected(const QString &id);
    void objectMoveCommitted(const QString &id, qreal dxMm, qreal dyMm);
    void objectTransformCommitted(const QString &id, const QVariantList &transform);
    void textEditRequested(const QString &id);
    void selectionGeometryChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    [[nodiscard]] qreal scale() const;
    [[nodiscard]] QPointF origin() const;
    [[nodiscard]] QPointF itemToMm(const QPointF &point) const;
    [[nodiscard]] QRectF materialRect(int index) const;
    [[nodiscard]] QRectF displayedMaterialRect(int index) const;
    [[nodiscard]] QTransform sceneObjectTransform(int index, bool includeDrag) const;
    [[nodiscard]] QRectF sceneObjectBounds(int index, bool includeDrag) const;
    [[nodiscard]] int sceneObjectIndexAt(const QPointF &pointMm) const;
    [[nodiscard]] QRectF localObjectBounds(int index) const;
    [[nodiscard]] int selectedObjectIndex() const;
    void refreshInteractionGeometry();

    QVariantList m_materialRects;
    QVariantList m_previewSegments;
    QVariantList m_previewRasterRows;
    QVariantList m_sceneObjects;
    QHash<QString, QImage> m_sceneImages;
    QColor m_canvasColor = QColor(QStringLiteral("#F3EEE3"));
    bool m_layoutLocked = false;
    bool m_editingEnabled = true;
    int m_dragIndex = -1;
    int m_objectDragIndex = -1;
    QPointF m_dragStart;
    QPointF m_dragOffset;
    enum class ObjectDrag { Move, Scale, Rotate };
    ObjectDrag m_objectDrag = ObjectDrag::Move;
    QTransform m_initialTransform;
    QTransform m_dragTransform;
    QPointF m_transformAnchor;
    QPointF m_transformStart;
    QString m_selectedObjectId;
    int m_batchNodeCount = 0;
};

} // namespace cavo::canvas
