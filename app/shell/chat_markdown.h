#pragma once

#include <QColor>
#include <QObject>
#include <QQuickTextDocument>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace cavo::shell {

class ChatMarkdown : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString sourceText READ sourceText WRITE setSourceText NOTIFY sourceTextChanged)
    Q_PROPERTY(QColor foreground MEMBER m_foreground NOTIFY styleChanged)
    Q_PROPERTY(QColor mutedColor MEMBER m_mutedColor NOTIFY styleChanged)
    Q_PROPERTY(QColor codeBackground MEMBER m_codeBackground NOTIFY styleChanged)
    Q_PROPERTY(QColor linkColor MEMBER m_linkColor NOTIFY styleChanged)
    Q_PROPERTY(QString fontFamily MEMBER m_fontFamily NOTIFY styleChanged)
    Q_PROPERTY(bool selectionActive READ selectionActive WRITE setSelectionActive NOTIFY selectionActiveChanged)
    Q_PROPERTY(QVariantList segments READ segments NOTIFY segmentsChanged)
public:
    explicit ChatMarkdown(QObject *parent = nullptr);
    QString sourceText() const { return m_sourceText; }
    void setSourceText(const QString &text);
    bool selectionActive() const { return m_selectionActive; }
    void setSelectionActive(bool active);
    QVariantList segments() const { return m_segments; }
    Q_INVOKABLE bool copySource() const;
    Q_INVOKABLE static bool copyText(const QString &text);
    Q_INVOKABLE void stylePlainText(QQuickTextDocument *document) const;
    Q_INVOKABLE static bool isSafeLink(const QString &link);
signals:
    void sourceTextChanged();
    void styleChanged();
    void selectionActiveChanged();
    void segmentsChanged();
private:
    void render();
    QString m_sourceText;
    QString m_fontFamily = QStringLiteral("Avenir Next");
    QColor m_foreground = QColor("#202733");
    QColor m_mutedColor = QColor("#687283");
    QColor m_codeBackground = QColor("#F1F3F6");
    QColor m_linkColor = QColor("#087E8B");
    bool m_selectionActive = false;
    QVariantList m_segments;
};

} // namespace cavo::shell
