#include "app/canvas/inline_text_input.h"

#include <QClipboard>
#include <QCursor>
#include <QGuiApplication>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QJsonArray>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QTextBoundaryFinder>
#include <algorithm>
#include <limits>

namespace cavo::canvas {

InlineTextInput::InlineTextInput(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    setFlag(ItemAcceptsInputMethod);
    setAcceptedMouseButtons(Qt::LeftButton);
    setCursor(Qt::IBeamCursor);
    m_layoutTimer.setSingleShot(true);
    m_layoutTimer.setInterval(20);
    connect(&m_layoutTimer, &QTimer::timeout, this, &InlineTextInput::dispatchLayout);
    connect(this, &InlineTextInput::colorsChanged, this, [this] { update(); });
}

void InlineTextInput::setProject(project::ProjectSession *project)
{
    if (m_project == project)
        return;
    cancel();
    if (m_project)
        disconnect(m_project, nullptr, this, nullptr);
    m_project = project;
    if (m_project) {
        connect(m_project, &project::ProjectSession::textPreviewFinished,
                this, &InlineTextInput::receiveLayout);
        connect(m_project, &project::ProjectSession::revisionChanged, this, [this] {
            if (m_active && !m_committing && m_project->revision() != m_revision)
                cancel();
        });
        connect(m_project, &project::ProjectSession::projectRootChanged, this, &InlineTextInput::cancel);
        connect(m_project, &project::ProjectSession::sceneChanged, this, [this] {
            if (!m_active || !m_committing)
                return;
            for (const auto &value : m_project->sceneObjects()) {
                const auto object = value.toMap();
                if (object.value("id").toString() == m_id
                    && object.value("outlineD").toString() == m_shaped.value("outlineD").toString()) {
                    cancel();
                    return;
                }
            }
        });
        connect(m_project, &project::ProjectSession::commandFailed, this,
                [this](const QString &, const QString &message) {
            if (m_committing) {
                m_committing = m_finishRequested = false;
                setError(message);
            }
        });
    }
    emit projectChanged();
}

void InlineTextInput::setCanvas(BatchCanvas *canvas)
{
    if (m_canvas == canvas)
        return;
    cancel();
    if (m_canvas)
        disconnect(m_canvas, nullptr, this, nullptr);
    m_canvas = canvas;
    if (m_canvas)
        connect(m_canvas, &BatchCanvas::workspaceTransformChanged, this, &InlineTextInput::changedSelection);
    emit canvasChanged();
}

void InlineTextInput::setEditable(bool editable)
{
    if (m_editable == editable)
        return;
    m_editable = editable;
    if (!editable && !m_committing)
        cancel();
    emit editableChanged();
}

void InlineTextInput::begin(const QString &id)
{
    if (!m_editable || !m_project || !m_canvas || m_project->busy())
        return;
    cancel();
    for (const auto &value : m_project->sceneObjects()) {
        const auto object = value.toMap();
        if (object.value("id").toString() == id && object.value("kind").toString() == "text") {
            m_original = object;
            m_id = id;
            m_root = m_project->projectRoot();
            m_revision = m_project->revision();
            m_text = object.value("content").toString();
            m_undo.clear();
            m_redo.clear();
            m_preedit.clear();
            m_cursor = m_text.size();
            m_anchor = 0;
            m_active = true;
            m_shaped = QJsonObject::fromVariantMap(object);
            m_layoutContent = m_text;
            setError({});
            emit editingChanged();
            emit textChanged();
            emit layoutChanged();
            forceActiveFocus(Qt::OtherFocusReason);
            changedSelection();
            if (m_shaped.value("glyphs").toArray().isEmpty())
                requestLayout();
            return;
        }
    }
}

QString InlineTextInput::displayText() const
{
    return m_preedit.isEmpty() ? m_text
        : m_text.left(m_compositionStart) + m_preedit + m_text.mid(m_compositionEnd);
}

int InlineTextInput::displayCursor() const
{
    return m_preedit.isEmpty() ? m_cursor : m_compositionStart + m_preeditCursor;
}

bool InlineTextInput::layoutReady() const
{
    return m_active && m_layoutContent == displayText() && m_error.isEmpty();
}

void InlineTextInput::requestLayout()
{
    ++m_generation;
    setError({});
    if (displayText().isEmpty()) {
        auto empty = m_shaped;
        empty.insert("content", "");
        empty.insert("outlineD", "");
        empty.insert("glyphs", QJsonArray{});
        publishPreview(empty);
    } else {
        m_layoutTimer.start();
    }
    emit textChanged();
    emit layoutChanged();
    changedSelection();
}

void InlineTextInput::dispatchLayout()
{
    if (!m_active || m_pendingRequest || !m_project || displayText().isEmpty())
        return;
    m_pendingGeneration = m_generation;
    m_pendingRequest = m_project->previewText(m_revision, QJsonObject::fromVariantMap(m_original), displayText());
    if (!m_pendingRequest)
        setError(QStringLiteral("工程已变化，请取消后重新编辑"));
}

void InlineTextInput::receiveLayout(quint64 requestId, bool ok, const QString &message,
                                    const QJsonObject &payload)
{
    if (requestId != m_pendingRequest)
        return;
    m_pendingRequest = 0;
    if (!m_active || !m_project || m_project->revision() != m_revision
        || m_project->projectRoot() != m_root)
        return;
    if (m_pendingGeneration != m_generation) {
        dispatchLayout();
        return;
    }
    if (!ok) {
        m_finishRequested = false;
        setError(message);
        emit layoutChanged();
        return;
    }
    const auto shaped = payload.value("text").toObject();
    if (payload.value("sourceRevision").toInteger() != static_cast<qint64>(m_revision)
        || shaped.value("content").toString() != displayText())
        return;
    publishPreview(shaped);
    if (m_finishRequested)
        commit();
}

void InlineTextInput::publishPreview(const QJsonObject &shaped)
{
    m_shaped = shaped;
    m_layoutContent = shaped.value("content").toString();
    auto object = m_original;
    for (auto it = shaped.begin(); it != shaped.end(); ++it)
        object.insert(it.key(), it.value().toVariant());
    object.insert("pathData", shaped.value("outlineD").toString());
    m_canvas->setTextPreview(object);
    emit layoutChanged();
    changedSelection();
}

void InlineTextInput::finish()
{
    if (!m_active || m_committing || !m_preedit.isEmpty())
        return;
    if (m_text == m_original.value("content").toString()) {
        cancel();
        return;
    }
    if (m_text.trimmed().isEmpty()) {
        setError(QStringLiteral("文字不能为空"));
        return;
    }
    if (!m_error.isEmpty())
        return;
    m_finishRequested = true;
    if (layoutReady())
        commit();
    else
        dispatchLayout();
}

void InlineTextInput::commit()
{
    if (!m_editable || !layoutReady() || !m_preedit.isEmpty())
        return;
    m_committing = true;
    if (!m_project->commitTextPreview(m_revision, m_id, m_shaped)) {
        m_committing = m_finishRequested = false;
        setError(QStringLiteral("工程已变化，文字未提交"));
    }
}

void InlineTextInput::cancel()
{
    const auto restoreFocus = m_active && hasActiveFocus();
    m_active = m_committing = m_finishRequested = false;
    m_layoutTimer.stop();
    ++m_generation;
    m_pendingRequest = 0;
    m_preedit.clear();
    m_id.clear();
    if (m_canvas)
        m_canvas->setTextPreview({});
    emit editingChanged();
    emit textChanged();
    update();
    if (restoreFocus && m_canvas)
        m_canvas->forceActiveFocus();
    if (QGuiApplication::inputMethod())
        QGuiApplication::inputMethod()->update(Qt::ImQueryAll);
}

void InlineTextInput::setError(const QString &error)
{
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}

int InlineTextInput::boundary(int position, bool forward) const
{
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, m_text);
    finder.setPosition(position);
    const int result = forward ? finder.toNextBoundary() : finder.toPreviousBoundary();
    return result < 0 ? (forward ? m_text.size() : 0) : result;
}

void InlineTextInput::replaceSelection(const QString &value)
{
    rememberEdit();
    const int start = qMin(m_cursor, m_anchor), end = qMax(m_cursor, m_anchor);
    m_text.replace(start, end - start, value);
    m_cursor = m_anchor = start + value.size();
    requestLayout();
}

void InlineTextInput::rememberEdit()
{
    m_undo.append({m_text, m_cursor, m_anchor});
    m_redo.clear();
}

void InlineTextInput::keyPressEvent(QKeyEvent *event)
{
    if (!m_active || m_committing) { event->ignore(); return; }
    if (event->key() == Qt::Key_Escape) {
        if (QGuiApplication::inputMethod()) QGuiApplication::inputMethod()->reset();
        cancel();
    } else if (!m_preedit.isEmpty()) {
        event->ignore();
        return;
    } else if (event->matches(QKeySequence::Undo) || event->matches(QKeySequence::Redo)) {
        auto &source = event->matches(QKeySequence::Undo) ? m_undo : m_redo;
        auto &target = event->matches(QKeySequence::Undo) ? m_redo : m_undo;
        if (!source.isEmpty()) {
            target.append({m_text, m_cursor, m_anchor});
            const auto state = source.takeLast();
            m_text = state.text; m_cursor = state.cursor; m_anchor = state.anchor;
            requestLayout();
        }
    } else if (event->matches(QKeySequence::SelectAll)) {
        m_anchor = 0; m_cursor = m_text.size(); changedSelection();
    } else if (event->matches(QKeySequence::Copy) || event->matches(QKeySequence::Cut)) {
        QGuiApplication::clipboard()->setText(m_text.mid(qMin(m_cursor, m_anchor), qAbs(m_cursor - m_anchor)));
        if (event->matches(QKeySequence::Cut)) replaceSelection({});
    } else if (event->matches(QKeySequence::Paste)) {
        replaceSelection(QGuiApplication::clipboard()->text().replace('\n', ' ').replace('\r', ' '));
    } else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        finish();
    } else if (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right
               || event->key() == Qt::Key_Home || event->key() == Qt::Key_End) {
        const bool right = event->key() == Qt::Key_Right;
        const bool extend = event->modifiers().testFlag(Qt::ShiftModifier);
        if (event->key() == Qt::Key_Home) m_cursor = 0;
        else if (event->key() == Qt::Key_End) m_cursor = m_text.size();
        else if (!extend && m_cursor != m_anchor) m_cursor = right ? qMax(m_cursor, m_anchor) : qMin(m_cursor, m_anchor);
        else m_cursor = boundary(m_cursor, right);
        if (!extend) m_anchor = m_cursor;
        changedSelection();
    } else if (event->key() == Qt::Key_Backspace || event->key() == Qt::Key_Delete) {
        if (m_anchor == m_cursor)
            m_anchor = boundary(m_cursor, event->key() == Qt::Key_Delete);
        replaceSelection({});
    } else if (!event->text().isEmpty() && QChar::isPrint(event->text().toUcs4().first())
               && !(event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
        replaceSelection(event->text());
    } else {
        event->ignore();
        return;
    }
    event->accept();
}

void InlineTextInput::inputMethodEvent(QInputMethodEvent *event)
{
    if (!m_active || m_committing) { event->ignore(); return; }
    const bool composing = !m_preedit.isEmpty();
    if (!event->commitString().isEmpty() || event->replacementLength()) {
        rememberEdit();
        if (composing) { m_cursor = m_compositionStart; m_anchor = m_compositionEnd; }
        if (event->replacementStart() || event->replacementLength()) {
            m_cursor = qBound(0, m_cursor + event->replacementStart(), int(m_text.size()));
            m_anchor = qBound(0, m_cursor + event->replacementLength(), int(m_text.size()));
        }
        const auto start = qMin(m_cursor, m_anchor), end = qMax(m_cursor, m_anchor);
        m_text.replace(start, end - start, event->commitString());
        m_cursor = m_anchor = start + event->commitString().size();
    }
    if (!event->preeditString().isEmpty() && (!composing || !event->commitString().isEmpty())) {
        m_compositionStart = qMin(m_cursor, m_anchor);
        m_compositionEnd = qMax(m_cursor, m_anchor);
    }
    m_preedit = event->preeditString();
    m_preeditCursor = m_preedit.size();
    m_preeditCursorVisible = true;
    for (const auto &attribute : event->attributes()) {
        if (attribute.type == QInputMethodEvent::Cursor) {
            m_preeditCursor = qBound(0, attribute.start, int(m_preedit.size()));
            m_preeditCursorVisible = attribute.length != 0;
        } else if (attribute.type == QInputMethodEvent::Selection) {
            m_cursor = qBound(0, attribute.start, int(m_text.size()));
            m_anchor = qBound(0, attribute.start + attribute.length, int(m_text.size()));
        }
    }
    requestLayout();
    event->accept();
}

void InlineTextInput::changedSelection()
{
    emit selectionChanged();
    update();
    if (hasActiveFocus())
        QGuiApplication::inputMethod()->update(Qt::ImQueryAll);
}

void InlineTextInput::focusOutEvent(QFocusEvent *event)
{
    QQuickItem::focusOutEvent(event);
    if (!m_preedit.isEmpty())
        QGuiApplication::inputMethod()->commit();
    finish();
}

} // namespace cavo::canvas
