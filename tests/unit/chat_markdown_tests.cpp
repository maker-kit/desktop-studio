#include "app/shell/chat_markdown.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextList>
#include <QTextTable>
#include <QTest>

using cavo::shell::ChatMarkdown;

class ChatMarkdownTests : public QObject {
    Q_OBJECT
private slots:
    void structureAndCompactSpacing() {
        ChatMarkdown markdown;
        markdown.setSourceText("## Title\n\nFirst **bold** and `code`.\nSoft continuation.\n\nNext paragraph.\n\n- One\n- Two\n\n> Quoted text\n\n```cpp\n  first();\n\n    last();\n```\n\n| Part | Width |\n| --- | --- |\n| Front | 300 |\n");
        bool heading = false, bold = false, list = false, quote = false, code = false, table = false;
        for (const auto &value : markdown.segments()) {
            const auto segment = value.toMap();
            QTextDocument document; document.setHtml(segment.value("html").toString());
            const auto kind = segment.value("kind").toString();
            if (kind == "code") {
                code = true;
                QCOMPARE(document.toPlainText(), "  first();\n\n    last();");
            }
            if (kind == "table") {
                table = true;
                QVERIFY(document.toPlainText().contains("Front"));
                bool found = false;
                for (auto it = document.rootFrame()->begin(); !it.atEnd(); ++it)
                    if (auto *frame = qobject_cast<QTextTable *>(it.currentFrame())) { found = true; QCOMPARE(frame->columns(), 2); }
                QVERIFY(found);
            }
            for (auto block = document.begin(); block.isValid(); block = block.next()) {
                if (block.text().isEmpty()) continue;
                const auto format = block.blockFormat();
                QCOMPARE(format.topMargin(), 0);
                if (block.text() == "Title") { heading = true; QCOMPARE(format.lineHeight(), 120); }
                else QCOMPARE(format.lineHeight(), 115);
                if (block.text() == "Next paragraph.") QCOMPARE(format.bottomMargin(), 3);
                if (block.text() == "One") { list = true; QVERIFY(block.textList()); QCOMPARE(format.bottomMargin(), 1); }
                if (block.text() == "Quoted text") quote = true;
                for (auto it = block.begin(); !it.atEnd(); ++it)
                    if (it.fragment().text() == "bold") { bold = true; QCOMPARE(it.fragment().charFormat().fontWeight(), QFont::DemiBold); }
            }
        }
        QVERIFY(heading && bold && list && quote && code && table);
    }
    void htmlImagesAndDangerousLinksAreInert() {
        const QString source = "<img src=\"https://remote.invalid/raw.png\">\n\n<script>alert('x')</script>\n\n![alt](https://remote.invalid/image.png)\n\n[bad](javascript:alert) [local](file:///tmp/a) [good](https://example.com/docs)";
        ChatMarkdown markdown; markdown.setSourceText(source);
        QCOMPARE(markdown.sourceText(), source);
        bool safeAnchor = false;
        for (const auto &value : markdown.segments()) {
            const auto html = value.toMap().value("html").toString();
            QVERIFY(!html.contains("<img ", Qt::CaseInsensitive));
            QVERIFY(!html.contains("<script", Qt::CaseInsensitive));
            QTextDocument document; document.setHtml(html);
            for (auto block = document.begin(); block.isValid(); block = block.next()) {
                for (auto it = block.begin(); !it.atEnd(); ++it) {
                    const auto format = it.fragment().charFormat();
                    QVERIFY(!format.isImageFormat());
                    if (format.isAnchor()) { QVERIFY(ChatMarkdown::isSafeLink(format.anchorHref())); safeAnchor = true; }
                }
            }
        }
        QVERIFY(safeAnchor);
        QVERIFY(!ChatMarkdown::isSafeLink("javascript:alert(1)"));
        QVERIFY(!ChatMarkdown::isSafeLink("file:///tmp/a"));
        QVERIFY(!ChatMarkdown::isSafeLink("qrc:/main.qml"));
        QVERIFY(!ChatMarkdown::isSafeLink("https://user:pass@example.com"));
        QVERIFY(ChatMarkdown::isSafeLink("https://example.com/path"));
    }
    void streamingSelectionAndSourceCopy() {
        ChatMarkdown markdown;
        markdown.setSourceText("Before **bold");
        const auto selectedRendering = markdown.segments();
        markdown.setSelectionActive(true);
        markdown.setSourceText("Before **bold**\n\n```cpp\n  unfinished(");
        QCOMPARE(markdown.segments(), selectedRendering);
        QVERIFY(markdown.sourceText().endsWith("unfinished("));
        markdown.setSelectionActive(false);
        QVERIFY(markdown.segments() != selectedRendering);
        QCOMPARE(markdown.segments().last().toMap().value("kind").toString(), "code");
        QVERIFY(markdown.segments().last().toMap().value("plainText").toString().endsWith("  unfinished("));
        QVERIFY(markdown.copySource());
        QCOMPARE(QGuiApplication::clipboard()->text(), markdown.sourceText());
        QVERIFY(!ChatMarkdown::copyText({}));
        QCOMPARE(QGuiApplication::clipboard()->text(), markdown.sourceText());
    }
    void themeChangesReformatWithoutChangingSource() {
        ChatMarkdown markdown;
        markdown.setSourceText("Body **bold** and `code`\n\n> Quote");
        const auto source = markdown.sourceText();
        QSignalSpy changes(&markdown, &ChatMarkdown::segmentsChanged);
        QVERIFY(markdown.setProperty("foreground", QColor("#edf1f8")));
        QVERIFY(markdown.setProperty("mutedColor", QColor("#a0aaba")));
        QVERIFY(markdown.setProperty("codeBackground", QColor("#17191e")));
        QCOMPARE(markdown.sourceText(), source);
        QVERIFY(changes.size() >= 3);
        const auto html = markdown.segments().first().toMap().value("html").toString();
        QVERIFY(html.contains("#edf1f8"));
        QVERIFY(html.contains("#17191e"));
    }
};
QTEST_MAIN(ChatMarkdownTests)
#include "chat_markdown_tests.moc"
