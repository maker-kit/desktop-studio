#pragma once

#include "app/canvas/batch_canvas.h"
#include "app/project/project_session.h"

#include <QJsonObject>
#include <QPointer>
#include <QTimer>

namespace cavo::canvas {

class InlineTextInput : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(cavo::project::ProjectSession *project READ project WRITE setProject NOTIFY projectChanged)
    Q_PROPERTY(BatchCanvas *canvas READ canvas WRITE setCanvas NOTIFY canvasChanged)
    Q_PROPERTY(bool editable READ editable WRITE setEditable NOTIFY editableChanged)
    Q_PROPERTY(bool editing READ editing NOTIFY editingChanged)
    Q_PROPERTY(QString text READ text NOTIFY textChanged)
    Q_PROPERTY(QString preeditText READ preeditText NOTIFY textChanged)
    Q_PROPERTY(int cursorPosition READ cursorPosition NOTIFY selectionChanged)
    Q_PROPERTY(int anchorPosition READ anchorPosition NOTIFY selectionChanged)
    Q_PROPERTY(QRectF cursorRectangle READ cursorRectangle NOTIFY selectionChanged)
    Q_PROPERTY(bool layoutReady READ layoutReady NOTIFY layoutChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorChanged)
    Q_PROPERTY(QColor caretColor MEMBER m_caretColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor selectionColor MEMBER m_selectionColor NOTIFY colorsChanged)

public:
    explicit InlineTextInput(QQuickItem *parent = nullptr);
    cavo::project::ProjectSession *project() const { return m_project; }
    void setProject(cavo::project::ProjectSession *project);
    BatchCanvas *canvas() const { return m_canvas; }
    void setCanvas(BatchCanvas *canvas);
    bool editable() const { return m_editable; }
    void setEditable(bool editable);
    bool editing() const { return m_active; }
    QString text() const { return m_text; }
    QString preeditText() const { return m_preedit; }
    int cursorPosition() const { return m_cursor; }
    int anchorPosition() const { return m_anchor; }
    QRectF cursorRectangle() const;
    bool layoutReady() const;
    QString errorMessage() const { return m_error; }
    Q_INVOKABLE void begin(const QString &id);
    Q_INVOKABLE void finish();
    Q_INVOKABLE void cancel();
    bool contains(const QPointF &point) const override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

signals:
    void projectChanged();
    void canvasChanged();
    void editableChanged();
    void editingChanged();
    void textChanged();
    void selectionChanged();
    void layoutChanged();
    void errorChanged();
    void colorsChanged();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;

private:
    void requestLayout();
    void dispatchLayout();
    void receiveLayout(quint64 requestId, bool ok, const QString &message, const QJsonObject &payload);
    void publishPreview(const QJsonObject &shaped);
    void commit();
    void changedSelection();
    void setError(const QString &error);
    void replaceSelection(const QString &value);
    void rememberEdit();
    QString displayText() const;
    int displayCursor() const;
    int boundary(int position, bool forward) const;
    QVector<QPointF> caretStops() const;
    QTransform textTransform() const;
    QRectF textRect() const;
    int positionAt(const QPointF &point) const;

    QPointer<cavo::project::ProjectSession> m_project;
    QPointer<BatchCanvas> m_canvas;
    QTimer m_layoutTimer;
    QVariantMap m_original;
    QJsonObject m_shaped;
    QString m_id, m_root, m_text, m_preedit, m_layoutContent, m_error;
    quint64 m_revision = 0, m_generation = 0, m_pendingGeneration = 0, m_pendingRequest = 0;
    int m_cursor = 0, m_anchor = 0, m_compositionStart = 0, m_compositionEnd = 0, m_preeditCursor = 0;
    bool m_editable = false, m_active = false, m_committing = false, m_finishRequested = false;
    bool m_preeditCursorVisible = true;
    struct EditState { QString text; int cursor; int anchor; };
    QVector<EditState> m_undo, m_redo;
    QColor m_caretColor = QColor("#087E8B");
    QColor m_selectionColor = QColor("#50087E8B");
};

} // namespace cavo::canvas
