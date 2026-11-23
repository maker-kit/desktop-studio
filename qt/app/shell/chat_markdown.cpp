#include "app/shell/chat_markdown.h"

#include <QClipboard>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQuickTextDocument>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QTextList>
#include <QTextTable>
#include <QUrl>

namespace cavo::shell {
namespace {
constexpr int bodyLineHeight = 115;
class OfflineDocument final : public QTextDocument {
protected:
    QVariant loadResource(int, const QUrl &) override { return {}; }
};

QString blockKind(const QTextBlock &block)
{
    const auto format = block.blockFormat();
    if (format.hasProperty(QTextFormat::BlockCodeFence)
        || format.hasProperty(QTextFormat::BlockCodeLanguage) || format.nonBreakableLines()) return QStringLiteral("code");
    return format.intProperty(QTextFormat::BlockQuoteLevel) > 0 ? QStringLiteral("quote") : QStringLiteral("text");
}
}

ChatMarkdown::ChatMarkdown(QObject *parent) : QObject(parent)
{
    connect(this, &ChatMarkdown::styleChanged, this, &ChatMarkdown::render);
}

void ChatMarkdown::setSourceText(const QString &text)
{
    if (m_sourceText == text) return;
    m_sourceText = text;
    emit sourceTextChanged();
    render();
}

void ChatMarkdown::setSelectionActive(bool active)
{
    if (m_selectionActive == active) return;
    m_selectionActive = active;
    emit selectionActiveChanged();
    if (!active) render();
}

bool ChatMarkdown::copySource() const
{
    return copyText(m_sourceText);
}

bool ChatMarkdown::copyText(const QString &text)
{
    auto *clipboard = QGuiApplication::clipboard();
    if (!clipboard || text.isEmpty()) return false;
    clipboard->setText(text);
    return clipboard->text() == text;
}

bool ChatMarkdown::isSafeLink(const QString &link)
{
    const QUrl url(link, QUrl::StrictMode);
    return url.isValid() && (url.scheme() == "https" || url.scheme() == "http")
        && !url.host().isEmpty() && url.userInfo().isEmpty();
}

void ChatMarkdown::stylePlainText(QQuickTextDocument *quickDocument) const
{
    if (!quickDocument || !quickDocument->textDocument()) return;
    auto *document = quickDocument->textDocument();
    for (auto block = document->begin(); block.isValid(); block = block.next()) {
        auto format = block.blockFormat();
        if (format.lineHeight() == bodyLineHeight && format.topMargin() == 0 && format.bottomMargin() == 0) continue;
        format.setLineHeight(bodyLineHeight, QTextBlockFormat::ProportionalHeight);
        format.setTopMargin(0); format.setBottomMargin(0);
        QTextCursor(block).setBlockFormat(format);
    }
}

void ChatMarkdown::render()
{
    // Keep a selected rendering stable while the immutable source continues streaming.
    if (m_selectionActive) return;
    OfflineDocument document;
    QFont bodyFont(m_fontFamily);
    bodyFont.setPixelSize(12);
    document.setDefaultFont(bodyFont);
    document.setDocumentMargin(0);
    document.setMarkdown(m_sourceText, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub)
        | QTextDocument::MarkdownNoHTML);

    // Images are inert labels; neither the parser nor the eventual QML editor gets an image URL.
    for (auto block = document.begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            if (!fragment.charFormat().isImageFormat()) continue;
            QTextCursor cursor(&document);
            cursor.setPosition(fragment.position());
            cursor.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
            cursor.insertText(QStringLiteral("[图片]"), QTextCharFormat{});
            it = block.begin();
        }
    }
    QVariantList segments;
    const auto append = [&](int start, int end, const QString &kind) {
        QTextCursor range(&document);
        range.setPosition(start);
        range.setPosition(qMin(end, document.characterCount() - 1), QTextCursor::KeepAnchor);
        OfflineDocument part;
        part.setDefaultFont(bodyFont);
        part.setDocumentMargin(0);
        QTextCursor(&part).insertFragment(QTextDocumentFragment(range));
        const auto fixedFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        for (auto block = part.begin(); block.isValid(); block = block.next()) {
            auto format = block.blockFormat();
            format.setTopMargin(0);
            format.setBottomMargin(block == part.lastBlock() || kind == "code" || kind == "table" ? 0
                : format.headingLevel() > 0 ? 4 : block.textList() ? 1 : 3);
            if (kind == "quote") { format.setLeftMargin(0); format.setRightMargin(0); format.setIndent(0); }
            format.setLineHeight(bodyLineHeight, QTextBlockFormat::ProportionalHeight);
            if (format.headingLevel() > 0) format.setLineHeight(120, QTextBlockFormat::ProportionalHeight);
            QTextCursor cursor(block);
            cursor.setBlockFormat(format);
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const auto fragment = it.fragment();
                auto character = fragment.charFormat();
                character.setForeground(format.intProperty(QTextFormat::BlockQuoteLevel) > 0 ? m_mutedColor : m_foreground);
                if (character.isAnchor()) {
                    if (isSafeLink(character.anchorHref())) character.setForeground(m_linkColor);
                    else { character.setAnchor(false); character.setAnchorHref({}); character.setFontUnderline(false); }
                }
                if (format.headingLevel() > 0) {
                    character.clearProperty(QTextFormat::FontPointSize);
                    character.setProperty(QTextFormat::FontPixelSize, 13);
                    character.setFontWeight(QFont::DemiBold);
                } else if (character.fontWeight() >= QFont::Bold) character.setFontWeight(kind == "table" ? QFont::Medium : QFont::DemiBold);
                if (kind == "table") {
                    character.clearProperty(QTextFormat::FontPointSize);
                    character.setProperty(QTextFormat::FontPixelSize, 11);
                }
                if (kind == "code" || character.fontFixedPitch()) {
                    character.setFontFamilies(fixedFont.families());
                    character.clearProperty(QTextFormat::FontPointSize);
                    character.setProperty(QTextFormat::FontPixelSize, 11);
                    character.setBackground(m_codeBackground);
                }
                cursor.setPosition(fragment.position());
                cursor.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
                cursor.setCharFormat(character);
            }
        }
        for (auto it = part.rootFrame()->begin(); !it.atEnd(); ++it) {
            if (auto *table = qobject_cast<QTextTable *>(it.currentFrame())) {
                auto format = table->format();
                format.setCellPadding(5); format.setCellSpacing(0);
                format.setBorder(0);
                table->setFormat(format);
            }
        }
        segments.append(QVariantMap{{"kind", kind}, {"html", part.toHtml()}, {"plainText", part.toPlainText()}});
    };

    // Split Qt's parsed document at structural boundaries, not by parsing Markdown again.
    int start = -1, end = -1;
    QString kind;
    const auto flush = [&] { if (start >= 0) append(start, qMax(start, end - 1), kind); start = -1; };
    for (auto it = document.rootFrame()->begin(); !it.atEnd(); ++it) {
        if (auto *frame = it.currentFrame()) {
            flush();
            append(frame->firstPosition() - 1, frame->lastPosition() + 1,
                   qobject_cast<QTextTable *>(frame) ? QStringLiteral("table") : QStringLiteral("text"));
        } else {
            const auto block = it.currentBlock();
            if (!block.isValid()) continue;
            const auto nextKind = blockKind(block);
            if (block.text().isEmpty() && nextKind != "code") continue;
            if (start >= 0 && nextKind != kind) flush();
            if (start < 0) { start = block.position(); kind = nextKind; }
            end = block.position() + block.length();
        }
    }
    flush();
    m_segments = std::move(segments);
    emit segmentsChanged();
}

} // namespace cavo::shell
