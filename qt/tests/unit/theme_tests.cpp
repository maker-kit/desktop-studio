#include <QGuiApplication>
#include <QJSValue>
#include <QFile>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class ThemeTests : public QObject {
    Q_OBJECT
private slots:
    void productionColorsAndPrimaryFill()
    {
        QTemporaryDir module;
        for (const auto *name : {"Theme.qml", "ActionButton.qml", "StudioIcon.qml", "BrandActivity.qml"})
            QVERIFY(QFile::copy(QStringLiteral(CAVO_SOURCE_DIR) + "/app/shell/qml/" + name, module.filePath(name)));
        QFile qmldir(module.filePath("qmldir")); QVERIFY(qmldir.open(QIODevice::WriteOnly));
        qmldir.write("singleton Theme 1.0 Theme.qml\nActionButton 1.0 ActionButton.qml\nStudioIcon 1.0 StudioIcon.qml\nBrandActivity 1.0 BrandActivity.qml\n");
        qmldir.close();
        QQmlEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        QQmlComponent component(&engine);
        const auto qml = QString(R"(
import QtQuick
import "%1"
Item {
    property QtObject theme: Theme
    ActionButton { objectName: "primary"; text: "应用到画布"; accent: true }
    ActionButton { objectName: "secondary"; text: "预览"; selected: true }
    BrandActivity { objectName: "activity"; active: false; reduceMotion: true }
})").arg(QUrl::fromLocalFile(module.path()).toString());
        component.setData(qml.toUtf8(), QUrl::fromLocalFile(QStringLiteral(CAVO_SOURCE_DIR) + "/tests/ThemeProbe.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *theme = root->property("theme").value<QObject *>(); QVERIFY(theme);
        auto *primary = root->findChild<QObject *>("primary"); QVERIFY(primary);
        auto *secondary = root->findChild<QObject *>("secondary"); QVERIFY(secondary);
        auto *background = primary->property("background").value<QObject *>(); QVERIFY(background);
        auto *secondaryBackground = secondary->property("background").value<QObject *>(); QVERIFY(secondaryBackground);
        auto *activity = root->findChild<QQuickItem *>("activity"); QVERIFY(activity);
        const auto color = [](QObject *object, const char *key) { return object->property(key).value<QColor>(); };
        const auto gradient = [](QObject *rectangle) {
            const auto value = rectangle->property("gradient");
            return value.metaType() == QMetaType::fromType<QJSValue>()
                ? value.value<QJSValue>().toQObject() : value.value<QObject *>();
        };
        const auto fill = [&] { return gradient(background); };
        QCOMPARE(theme->property("accentName").toString(), "laser");
        QCOMPARE(theme->property("themeNames").value<QJSValue>().toVariant().toStringList(),
                 QStringList({"laser", "gradient", "lavender", "tiffany", "orange", "apricot", "yellow", "cabernet", "glacier", "blue", "teal", "green", "coral"}));
        for (bool dark : {false, true}) {
            theme->setProperty("dark", dark);
            for (const auto &name : {"laser", "gradient", "lavender", "tiffany", "laser"}) {
                theme->setProperty("accentName", name);
                const bool laser = QByteArray(name) == "laser", spectrum = QByteArray(name) == "gradient";
                const bool purple = QByteArray(name) == "lavender";
                const auto brand = QColor(purple ? "#B18CFF" : laser || spectrum ? "#6C8CFF" : "#81D8D0");
                QCOMPARE(color(theme, "primaryButton"), brand);
                QCOMPARE(color(theme, "brand"), brand);
                QCOMPARE(color(theme, "selection"), brand);
                QCOMPARE(color(theme, "accentForeground"), QColor(purple ? "#241735" : laser || spectrum ? "#141827" : "#173F3C"));
                QCOMPARE(color(theme, "accent"), QColor(purple ? dark ? "#B18CFF" : "#7250B2"
                    : laser || spectrum ? dark ? "#9CAFFF" : "#4E57BD" : dark ? "#91E1D9" : "#146E69"));
                QCOMPARE(color(theme, "accentSoft"), QColor(purple ? dark ? "#322B43" : "#F3EEFC"
                    : laser || spectrum ? dark ? "#293249" : "#EFF0FF" : dark ? "#203E3C" : "#E5F7F4"));
                QVERIFY(!gradient(secondaryBackground));
                QCOMPARE(color(secondaryBackground, "color"), color(theme, "accentSoft"));
                QCOMPARE(color(activity->childItems().first(), "color"), brand);
                if (laser || spectrum) {
                    QVERIFY(fill());
                    QCOMPARE(fill()->property("orientation").toInt(), int(Qt::Horizontal));
                    const auto stops = fill()->findChildren<QObject *>(QString(), Qt::FindDirectChildrenOnly);
                    QCOMPARE(stops.size(), spectrum ? 3 : 2);
                    QCOMPARE(stops.first()->property("position").toDouble(), 0.0);
                    QCOMPARE(color(stops.first(), "color"), QColor("#6C8CFF"));
                    QCOMPARE(stops.last()->property("position").toDouble(), 1.0);
                    QCOMPARE(color(stops.last(), "color"), QColor(spectrum ? "#FB7185" : "#B18CFF"));
                    if (spectrum) {
                        QCOMPARE(stops.at(1)->property("position").toDouble(), 0.55);
                        QCOMPARE(color(stops.at(1), "color"), QColor("#B18CFF"));
                    }
                    primary->setProperty("accent", false); QVERIFY(!fill());
                    primary->setProperty("accent", true); QVERIFY(fill());
                } else {
                    QVERIFY(!fill());
                    QCOMPARE(color(background, "color"), brand);
                }
            }
        }
        theme->setProperty("accentName", "invalid");
        QVERIFY(fill()); QCOMPARE(color(theme, "brand"), QColor("#6C8CFF"));
        QCOMPARE(warnings.size(), 0);
    }
};

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    ThemeTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "theme_tests.moc"
