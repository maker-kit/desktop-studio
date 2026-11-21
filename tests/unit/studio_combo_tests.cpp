#include <QGuiApplication>
#include <QQmlEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>
#include <QLibraryInfo>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QWheelEvent>
#include <QTest>

class StudioComboTests : public QObject {
    Q_OBJECT
private slots:
    void longModelList()
    {
        QTemporaryDir stage;
        QVERIFY(QDir().mkpath(stage.filePath("assets/icons")));
        for (const auto &name : {"Theme.qml", "StudioComboBox.qml", "StudioIcon.qml"})
            QVERIFY(QFile::copy(QStringLiteral(CAVO_SOURCE_DIR) + "/app/shell/qml/" + name, stage.filePath(name)));
        QVERIFY(QFile::copy(QStringLiteral(CAVO_SOURCE_DIR) + "/app/shell/assets/icons/chevron-down.svg", stage.filePath("assets/icons/chevron-down.svg")));
        // The production icon resolves ../assets from the component directory.
        QVERIFY(QDir().mkpath(stage.filePath("qml")));
        for (const auto &name : {"Theme.qml", "StudioComboBox.qml", "StudioIcon.qml"})
            QVERIFY(QFile::rename(stage.filePath(name), stage.filePath(QString("qml/")+name)));
        QFile module(stage.filePath("qml/qmldir")); QVERIFY(module.open(QIODevice::WriteOnly));
        module.write("singleton Theme 1.0 Theme.qml\nStudioComboBox 1.0 StudioComboBox.qml\nStudioIcon 1.0 StudioIcon.qml\n"); module.close();
        QQmlEngine engine;
        engine.setImportPathList({QLibraryInfo::path(QLibraryInfo::QmlImportsPath)});
        QQmlComponent component(&engine);
        component.setData(R"(
import QtQuick
import QtQuick.Controls
import "qml"
ApplicationWindow {
    width: 600; height: 440; visible: false
    StudioComboBox {
        objectName: "combo"; x: 320; y: 380; width: 240
        model: Array.from({length: 100}, (_,i) => "Model " + i)
        currentIndex: 80
    }
})", QUrl::fromLocalFile(stage.filePath("Probe.qml")));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow*>(root.get()); QVERIFY(window);
        // The test main forces the offscreen platform before creating QGuiApplication.
        window->show(); QTest::qWait(30);
        auto *combo = root->findChild<QQuickItem*>("combo"); QVERIFY(combo);
        auto *popup = qvariant_cast<QObject*>(combo->property("popup")); QVERIFY(popup);
        QVERIFY(QMetaObject::invokeMethod(popup,"open")); QTest::qWait(40);
        auto *list = popup->findChild<QQuickItem*>("studioComboOptions"); QVERIFY(list);
        auto *bar = popup->findChild<QObject*>("studioComboScrollBar"); QVERIFY(bar);
        QVERIFY(popup->property("height").toDouble() <= 320);
        QVERIFY(popup->property("y").toDouble() < 0);
        QVERIFY(bar->property("visible").toBool()); QVERIFY(bar->property("size").toDouble()<1);
        QVERIFY(list->property("contentY").toDouble()>0);
        for (bool pixel : {true,false}) {
            const auto before=list->property("contentY").toDouble();
            QWheelEvent wheel({50,50},{50,50},pixel?QPoint(0,100):QPoint(),{0,120},Qt::NoButton,Qt::NoModifier,Qt::ScrollUpdate,false);
            QCoreApplication::sendEvent(list,&wheel); QTest::qWait(180);
            QVERIFY(list->property("contentY").toDouble()<before);
        }
        combo->forceActiveFocus();
        QTest::keyClick(window,Qt::Key_Down); QCOMPARE(combo->property("highlightedIndex").toInt(),81);
        QTest::keyClick(window,Qt::Key_Up); QCOMPARE(combo->property("highlightedIndex").toInt(),80);
        QTest::keyClick(window,Qt::Key_Down); QTest::keyClick(window,Qt::Key_Return);
        QCOMPARE(combo->property("currentIndex").toInt(),81);
        QTRY_VERIFY(!popup->property("visible").toBool()); QVERIFY(combo->hasActiveFocus());
        combo->setY(8); QVERIFY(QMetaObject::invokeMethod(popup,"open")); QTest::qWait(40);
        QVERIFY(popup->property("y").toDouble()>0); QVERIFY(list->property("contentY").toDouble()>0);
        // Window resizing keeps the same production component within the viewport.
        window->setHeight(180); QTest::qWait(40);
        QVERIFY(popup->property("height").toDouble() <= 124);
    }
};
int main(int argc,char **argv) {
    qputenv("QT_QPA_PLATFORM","offscreen"); qputenv("QT_QUICK_BACKEND","software");
    QGuiApplication app(argc,argv); QQuickStyle::setStyle("Basic");
    StudioComboTests tests; return QTest::qExec(&tests,argc,argv);
}
#include "studio_combo_tests.moc"
