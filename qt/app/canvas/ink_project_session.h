#pragma once

#include "app/canvas/ink_drawing.h"
#include <QObject>
#include <QPointer>

namespace cavo::project { class ProjectSession; }

namespace cavo::canvas {

class InkProjectSession final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool editable READ editable NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool modified READ modified NOTIFY changed)
    Q_PROPERTY(bool drawingStroke READ drawingStroke NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(QString objectId READ objectId NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QRectF boundsMm READ boundsMm NOTIFY changed)
    Q_PROPERTY(qreal dpi READ dpi NOTIFY changed)
public:
    explicit InkProjectSession(project::ProjectSession *project, QObject *parent = nullptr);
    Q_INVOKABLE bool create(const QRectF &boundsMm, qreal dpi);
    Q_INVOKABLE bool open(const QString &objectId);
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool discard();
    Q_INVOKABLE bool undo();
    Q_INVOKABLE bool redo();
    Q_INVOKABLE bool clear();
    Q_INVOKABLE bool cancelStroke();
    bool handlePointerEvent(QPointerEvent *event, const QTransform &itemToMm,
                            const QColor &color, qreal widthMm, bool eraser);
    InkDrawing *drawing() { return editable() ? &*m_drawing : nullptr; }
    const InkDrawing *previewDrawing() const { return m_drawing ? &*m_drawing : nullptr; }
    bool active() const { return !m_root.isEmpty(); }
    bool editable() const;
    bool modified() const;
    bool drawingStroke() const { return m_drawing && m_drawing->drawing(); }
    bool canUndo() const { return editable() && m_drawing->canUndo(); }
    bool canRedo() const { return editable() && m_drawing->canRedo(); }
    bool busy() const { return m_readRequest || m_storeRequest; }
    QString objectId() const { return m_objectId; }
    QString error() const { return m_error; }
    QRectF boundsMm() const { return m_bounds; }
    qreal dpi() const { return m_dpi; }
    QByteArray originalSource() const { return m_originalSource; }

signals:
    void changed();

private:
    bool current() const;
    void reset();
    QPointer<project::ProjectSession> m_project;
    std::optional<InkDrawing> m_drawing;
    QVector<InkDrawing::Stroke> m_savedStrokes;
    QRectF m_bounds;
    qreal m_dpi = 254;
    qreal m_widthMm = 0, m_heightMm = 0;
    QString m_root, m_objectId, m_sourceHash, m_error;
    QByteArray m_originalSource, m_pendingSource;
    quint64 m_revision = 0, m_readRequest = 0, m_storeRequest = 0;
};

} // namespace cavo::canvas
