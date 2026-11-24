// Production QML and host, isolated data, offscreen input. No model or device calls.
#include "app/shell/app_controller.h"
#include <QGuiApplication>
#include <QDir>
#include <QFileInfo>
#include <QInputMethodEvent>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

static QList<QQuickItem *> namedItems(QQuickItem *parent, const QString &name)
{
    QList<QQuickItem *> result;
    if (parent->objectName() == name) result.append(parent);
    for (auto *child : parent->childItems()) result.append(namedItems(child, name));
    return result;
}

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    QCoreApplication::setOrganizationName("CavoHiddenHomeTest");
    QCoreApplication::setApplicationName("interactions-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir isolated;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, isolated.path());
    for (const auto *key : {"CAVO_USER_MCP_URL", "CAVO_DEVICE_API_ORIGIN", "CAVO_COMMUNITY_MCP_URL", "CAVO_IOT_HTTP_URL"})
        qputenv(key, "");
    QQuickStyle::setStyle("Basic");
    int checks = 0, failures = 0;
    const auto check = [&](bool ok, const char *name) {
        ++checks; if (!ok) ++failures;
        qInfo() << (ok ? "PASS" : "FAIL") << name;
        return ok;
    };
    const auto config = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const auto data = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        QObject::connect(&engine, &QQmlEngine::warnings, [&](const QList<QQmlError> &items) { warnings.append(items); });
        engine.addImportPath("qrc:/qt/qml");
        engine.setInitialProperties({{"visible", false}});
        engine.loadFromModule("Cavo.Studio", "Main");
        if (!check(!engine.rootObjects().isEmpty(), "production Main loads")) return 2;
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        const auto find = [&](const QString &name) { return namedItems(window->contentItem(), name).value(0); };
        std::function<void(QQuickItem *)> polish = [&](QQuickItem *item) {
            item->ensurePolished(); for (auto *child : item->childItems()) polish(child);
        };
        const auto settle = [&] { polish(window->contentItem()); QCoreApplication::processEvents(); polish(window->contentItem()); };
        // This runner forces the offscreen platform; no user window is created or activated.
        window->resize(1160, 900); window->show(); settle();
        const auto click = [&](QQuickItem *item, const QPointF &point) {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, item->mapToScene(point).toPoint());
        };
        QQmlComponent recent(&engine);
        recent.loadFromModule("Cavo.Studio", "RecentProjectCard");
        for (bool compact : {true, false}) {
            const QVariantMap record{{"id", "project-a"}, {"title", "测试作品"}, {"missing", false}};
            std::unique_ptr<QObject> cardObject(recent.createWithInitialProperties({{"record", record}, {"compact", compact}}));
            auto *card = qobject_cast<QQuickItem *>(cardObject.get());
            if (!check(card, "production recent card creates")) return 3;
            card->setParentItem(window->contentItem()); card->setPosition({100, 100}); card->setWidth(340); settle();
            QSignalSpy opened(card, SIGNAL(openRequested()));
            QSignalSpy renamed(card, SIGNAL(renameRequested()));
            QSignalSpy removed(card, SIGNAL(removeRequested()));
            QSignalSpy relocated(card, SIGNAL(relocateRequested()));
            auto *open = namedItems(card, "recentProjectOpen").first();
            auto *title = namedItems(card, "recentProjectTitle").first();
            click(card, {25, 25});
            click(title, {title->width() / 2, title->height() / 2});
            click(card, {4, card->height() - 4});
            check(opened.size() == 3, "cover, title and card whitespace each open once");
            open->forceActiveFocus(Qt::TabFocusReason);
            QTest::keyClick(window, Qt::Key_Return);
            QTest::keyClick(window, Qt::Key_Enter);
            QTest::keyClick(window, Qt::Key_Space);
            check(opened.size() == 6, "Enter, keypad Enter and Space each open once");
            auto *rename = namedItems(card, "recentProjectRename").first();
            auto *remove = namedItems(card, "recentProjectRemove").first();
            click(rename, {rename->width() / 2, rename->height() / 2});
            click(remove, {remove->width() / 2, remove->height() / 2});
            check(renamed.size() == 1 && removed.size() == 1 && opened.size() == 6,
                  "management actions do not bubble to open or to each other");
            auto missing = record; missing.insert("id", "project-b"); missing.insert("missing", true);
            card->setProperty("record", missing); settle();
            click(card, {4, card->height() - 4});
            check(relocated.size() == 1 && opened.size() == 6 && !rename->isVisible(),
                  "current missing record routes to relocation without opening");
        }
        auto *home = find("homePageView"); auto *prompt = find("homePrompt"); auto *send = find("homeSubmit");
        auto *timer = home ? home->findChild<QObject *>("homeSuggestionTimer") : nullptr;
        if (!check(home && prompt && send && timer, "production home input, submit and timer")) return 4;
        for (int width : {760, 1160, 1600}) {
            window->setWidth(width); settle();
            const auto cards = namedItems(home, "localExampleCard");
            bool valid = !cards.isEmpty();
            for (auto *card : cards) {
                valid &= card->width() <= 220.01 && qAbs(card->height() / card->width() - 7.0 / 5) < 0.001;
                auto *image = namedItems(card, "workCoverImage").value(0);
                valid &= image && image->property("source").toUrl().isLocalFile()
                    && QFileInfo::exists(image->property("source").toUrl().toLocalFile());
            }
            check(valid, "real example covers stay 5:7 and at most 220px across widths");
            if (width == 1160 && cards.size() >= 4)
                check(qAbs(cards[0]->y() - cards[3]->y()) < 1, "first four examples share one row");
        }
        window->resize(1160, 900); settle();
        check(!timer->property("running").toBool()
                  || QGuiApplication::applicationState() == Qt::ApplicationActive,
              "default carousel respects actual application state");
        // Override platform preferences only inside this isolated QML instance to exercise both gates.
        home->setProperty("applicationActive", true); home->setProperty("reduceMotion", false);
        home->setProperty("suggestionChars", 0); home->setProperty("suggestionHolding", false);
        check(timer->property("running").toBool() && timer->property("interval").toInt() == 70, "active empty input types at 70ms");
        const auto suggestion = home->property("suggestion").toString();
        QMetaObject::invokeMethod(timer, "triggered");
        check(prompt->property("placeholderText").toString() == suggestion.left(1), "first tick displays one character");
        for (int i = 1; i < suggestion.size(); ++i) QMetaObject::invokeMethod(timer, "triggered");
        check(prompt->property("placeholderText") == suggestion && timer->property("interval").toInt() == 2000,
              "complete suggestion holds for 2000ms");
        QMetaObject::invokeMethod(timer, "triggered");
        check(home->property("suggestion").toString() != suggestion && prompt->property("placeholderText").toString().isEmpty(),
              "hold completion advances to next suggestion");
        home->setProperty("applicationActive", false);
        check(!timer->property("running").toBool(), "inactive application pauses carousel");
        home->setProperty("applicationActive", true); home->setVisible(false);
        check(!timer->property("running").toBool(), "hidden home pauses carousel"); home->setVisible(true);
        window->setProperty("page", "recents");
        check(!timer->property("running").toBool(), "leaving home pauses carousel"); window->setProperty("page", "home");
        prompt->setProperty("text", "已输入");
        check(!timer->property("running").toBool(), "user input pauses carousel"); prompt->setProperty("text", "");
        home->setProperty("reduceMotion", true);
        check(!timer->property("running").toBool() && prompt->property("placeholderText") == home->property("suggestion"),
              "reduced motion displays complete static suggestion"); home->setProperty("reduceMotion", false);
        QSignalSpy submitted(home, SIGNAL(newProjectRequested(QString)));
        prompt->forceActiveFocus();
        QInputMethodEvent composing(QStringLiteral("组合"), {}); QCoreApplication::sendEvent(prompt, &composing);
        check(prompt->property("inputMethodComposing").toBool() && !timer->property("running").toBool(), "IME preedit pauses carousel");
        QTest::keyClick(window, Qt::Key_Return);
        click(send, {send->width() / 2, send->height() / 2});
        check(submitted.isEmpty() && prompt->property("text").toString().isEmpty(), "IME Enter and send neither submit nor fill");
        QInputMethodEvent endComposition; QCoreApplication::sendEvent(prompt, &endComposition);
        click(send, {send->width() / 2, send->height() / 2});
        check(submitted.isEmpty() && prompt->property("text") == home->property("suggestion"), "empty send only fills complete suggestion");
        prompt->setProperty("text", ""); prompt->forceActiveFocus(); QTest::keyClick(window, Qt::Key_Return);
        check(submitted.isEmpty() && prompt->property("text") == home->property("suggestion"), "empty Enter only fills complete suggestion");
        // No model is configured in the isolated application. Exercise the actual navigation without a gateway call.
        QTest::keyClick(window, Qt::Key_Return);
        check(submitted.size() == 1 && window->property("page") == "workspace" && window->property("assistantOpen").toBool(),
              "nonempty Enter submits once and immediately enters same side Chat");
        check(warnings.isEmpty(), "zero production QML warnings");
        for (const auto &warning : warnings) qWarning().noquote() << warning.toString();
    }
    QDir(config).removeRecursively(); if (data != config) QDir(data).removeRecursively();
    qInfo() << "HOME_INTERACTIONS" << checks << "checks" << failures << "failures";
    return failures ? 1 : 0;
}
