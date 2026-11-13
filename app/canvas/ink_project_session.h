#pragma once

#include "app/canvas/ink_drawing.h"
#include <QObject>
#include <QPointer>

namespace cavo::project { class ProjectSession; }

namespace cavo::canvas {

// Internal application seam; tool entry points wait for the approved drawing UI.
class InkProjectSession final : public QObject {
    Q_OBJECT
public:
    explicit InkProjectSession(project::ProjectSession *project, QObject *parent = nullptr);
    bool create(const QRectF &boundsMm, qreal dpi);
    bool open(const QString &objectId);
    bool save();
    InkDrawing *drawing() { return editable() ? &*m_drawing : nullptr; }
    bool editable() const;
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
    QRectF m_bounds;
    qreal m_dpi = 254;
    qreal m_widthMm = 0, m_heightMm = 0;
    QString m_root, m_objectId, m_sourceHash, m_error;
    QByteArray m_originalSource, m_pendingSource;
    quint64 m_revision = 0, m_readRequest = 0, m_storeRequest = 0;
};

} // namespace cavo::canvas
