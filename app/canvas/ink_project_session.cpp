#include "app/canvas/ink_project_session.h"
#include "app/project/project_session.h"

#include <QBuffer>
#include <QJsonObject>

namespace cavo::canvas {

InkProjectSession::InkProjectSession(project::ProjectSession *project, QObject *parent)
    : QObject(parent), m_project(project)
{
    connect(project, &project::ProjectSession::projectOpened, this, &InkProjectSession::reset);
    connect(project, &project::ProjectSession::revisionChanged, this, [this] {
        if (m_readRequest && !current()) {
            m_readRequest = 0;
            m_error = QStringLiteral("工程已变化，请重新读取笔迹");
        }
        emit changed();
    });
    connect(project, &project::ProjectSession::inkSourceReady, this,
        [this](quint64 request, quint64 revision, const QString &id, const QByteArray &source,
               const QJsonObject &payload, const QString &message) {
            if (request != m_readRequest) return;
            m_readRequest = 0;
            if (!current() || revision != m_revision || id != m_objectId) { emit changed(); return; }
            m_originalSource = source;
            m_error = message;
            const auto link = payload.value("object").toObject().value("extensions").toObject().value("cavoInkDrawing").toObject();
            const auto object = payload.value("object").toObject();
            m_widthMm = object.value("widthMm").toDouble();
            m_heightMm = object.value("heightMm").toDouble();
            m_sourceHash = link.value("sourceAssetHash").toString();
            if (payload.value("readOnly").toBool() || source.isEmpty()) {
                if (m_error.isEmpty()) m_error = QStringLiteral("此笔迹源只读，保留当前图片显示与加工");
            } else {
                bool unsupported = false;
                m_drawing = InkDrawing::decodeSource(source, m_bounds, m_dpi, m_error, unsupported);
            }
            emit changed();
        });
    connect(project, &project::ProjectSession::inkStored, this,
        [this](quint64 request, bool ok, const QString &message, const QJsonObject &payload) {
            if (request != m_storeRequest) return;
            m_storeRequest = 0;
            m_error = message;
            if (ok && m_project && m_root == m_project->projectRoot()) {
                m_revision = payload.value("revision").toInteger();
                m_objectId = payload.value("sceneObjectId").toString();
                m_sourceHash = payload.value("sourceAssetHash").toString();
                m_originalSource = m_pendingSource;
            }
            m_pendingSource.clear();
            emit changed();
        });
    connect(project, &project::ProjectSession::busyChanged, this, &InkProjectSession::changed);
}

bool InkProjectSession::editable() const
{
    return m_drawing.has_value() && !busy() && current() && !m_project->busy()
        && m_project->sceneRevision() == m_revision;
}

bool InkProjectSession::current() const
{
    return m_project && !m_root.isEmpty() && m_root == m_project->projectRoot()
        && m_revision == m_project->revision();
}

void InkProjectSession::reset()
{
    m_readRequest = m_storeRequest = m_revision = 0;
    m_root.clear(); m_objectId.clear(); m_sourceHash.clear(); m_error.clear();
    m_originalSource.clear(); m_pendingSource.clear(); m_drawing.reset();
    emit changed();
}

bool InkProjectSession::create(const QRectF &boundsMm, qreal dpi)
{
    if (!m_project || m_project->busy() || !m_project->revision() || busy()) return false;
    InkDrawing drawing;
    if (drawing.encodeSource(boundsMm, dpi, m_error).isEmpty()) return false;
    reset();
    m_drawing = std::move(drawing); m_bounds = boundsMm; m_dpi = dpi;
    m_widthMm = boundsMm.width(); m_heightMm = boundsMm.height();
    m_root = m_project->projectRoot(); m_revision = m_project->revision();
    emit changed();
    return true;
}

bool InkProjectSession::open(const QString &objectId)
{
    if (!m_project || busy()) return false;
    const auto request = m_project->requestInkSource(objectId);
    if (!request) return false;
    reset();
    m_readRequest = request; m_objectId = objectId;
    m_root = m_project->projectRoot(); m_revision = m_project->revision();
    emit changed();
    return true;
}

bool InkProjectSession::save()
{
    if (!editable() || m_project->busy() || m_drawing->drawing()) return false;
    const auto source = m_drawing->encodeSource(m_bounds, m_dpi, m_error);
    if (source.isEmpty()) return false;
    const auto image = m_drawing->render(m_bounds, m_dpi, m_error);
    if (image.isNull()) return false;
    QByteArray png;
    QBuffer buffer(&png); buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "PNG")) { m_error = QStringLiteral("无法生成透明 PNG"); return false; }
    m_storeRequest = m_project->storeInkDrawing(m_revision, {{"id", m_objectId}, {"expectedSourceAssetHash", m_sourceHash},
        {"widthMm", m_widthMm}, {"heightMm", m_heightMm}, {"xMm", m_bounds.x()}, {"yMm", m_bounds.y()}}, source, png);
    if (!m_storeRequest) return false;
    m_pendingSource = source;
    emit changed();
    return true;
}

} // namespace cavo::canvas
