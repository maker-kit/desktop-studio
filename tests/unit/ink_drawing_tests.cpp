#include "app/canvas/ink_drawing.h"

#include <QFile>
#include <QImageReader>
#include <QTemporaryDir>
#include <QTabletEvent>
#include <QTouchEvent>
#include <QTest>
#include <limits>

using cavo::canvas::InkDrawing;

class InkDrawingTests : public QObject {
    Q_OBJECT
private slots:
    void pressureAndOutputResolution();
    void eraserAndHistory();
    void pointerOwnershipAndCancellation();
    void qtPointerInput();
    void pngRoundTrip();
    void invalidInputAndOutput();
};

void InkDrawingTests::pressureAndOutputResolution()
{
    InkDrawing ink;
    QVERIFY(ink.beginStroke(1, {{5, 10}, .25}, QColor(20, 100, 180, 128), 4));
    QVERIFY(ink.appendPoint(1, {{15, 10}, 1}));
    QVERIFY(ink.endStroke(1));
    QString error;
    const auto image = ink.render({0, 0, 20, 20}, 254, error);
    QVERIFY2(!image.isNull(), qPrintable(error));
    QCOMPARE(image.size(), QSize(200, 200));
    QCOMPARE(image.pixelColor(0, 0).alpha(), 0);
    QCOMPARE(image.pixelColor(80, 100).alpha(), 128);
    QCOMPARE(image.pixelColor(150, 100).alpha(), 128);
    QVERIFY(image.pixelColor(150, 115).alpha() > 0);
    QCOMPARE(image.pixelColor(50, 115).alpha(), 0);
    const auto large = ink.render({0, 0, 20, 20}, 508, error);
    QCOMPARE(large.size(), QSize(400, 400));
    QCOMPARE(large.pixelColor(300, 200).alpha(), 128);
    QCOMPARE(ink.strokes()[0].points[1].positionMm, QPointF(15, 10));
}

void InkDrawingTests::eraserAndHistory()
{
    InkDrawing ink;
    QString error;
    QVERIFY(ink.beginStroke(1, {{2, 5}, 1}, Qt::black, 4));
    QVERIFY(ink.appendPoint(1, {{8, 5}, 1}));
    QVERIFY(ink.endStroke(1));
    const auto before = ink.render({0, 0, 10, 10}, 254, error);
    QVERIFY(ink.beginStroke(2, {{5, 5}, 1}, Qt::black, 2, true));
    QVERIFY(ink.endStroke(2));
    const auto erased = ink.render({0, 0, 10, 10}, 254, error);
    QCOMPARE(erased.pixelColor(50, 50).alpha(), 0);
    QCOMPARE(erased.pixelColor(30, 50).alpha(), 255);
    QVERIFY(ink.undo());
    QCOMPARE(ink.render({0, 0, 10, 10}, 254, error), before);
    QVERIFY(ink.redo());
    QCOMPARE(ink.render({0, 0, 10, 10}, 254, error), erased);
    QVERIFY(ink.clear());
    QCOMPARE(ink.strokes().size(), 0);
    QVERIFY(ink.undo());
    QCOMPARE(ink.render({0, 0, 10, 10}, 254, error), erased);
    QVERIFY(ink.redo());
    QCOMPARE(ink.strokes().size(), 0);
}

void InkDrawingTests::pointerOwnershipAndCancellation()
{
    InkDrawing ink;
    QVERIFY(ink.beginStroke(1, {{1, 1}, 1}, Qt::black, 1));
    QVERIFY(!ink.beginStroke(2, {{2, 2}, 1}, Qt::red, 1));
    QVERIFY(!ink.appendPoint(2, {{2, 2}, 1}));
    QVERIFY(!ink.endStroke(2));
    QVERIFY(!ink.undo());
    QString error;
    QCOMPARE(ink.render({0, 0, 5, 5}, 254, error).pixelColor(10, 10).alpha(), 255);
    QVERIFY(ink.cancelStroke(1));
    QCOMPARE(ink.strokes().size(), 0);
    QCOMPARE(ink.render({0, 0, 5, 5}, 254, error).pixelColor(10, 10).alpha(), 0);
    QVERIFY(ink.beginStroke(1, {{1, 1}, 1}, Qt::black, 1));
    QVERIFY(ink.endStroke(1));
    QVERIFY(ink.undo());
    QVERIFY(ink.beginStroke(2, {{2, 2}, 1}, Qt::red, 1));
    QVERIFY(ink.cancelStroke(2));
    QVERIFY(ink.canRedo());
    QVERIFY(ink.beginStroke(3, {{3, 3}, 1}, Qt::blue, 1));
    QVERIFY(ink.endStroke(3));
    QVERIFY(!ink.canRedo());
}

void InkDrawingTests::pngRoundTrip()
{
    InkDrawing ink;
    QTemporaryDir directory;
    QString error;
    const auto path = directory.filePath("drawing.png");
    QVERIFY(ink.beginStroke(1, {{-5, 0}, 1}, Qt::blue, 1));
    QVERIFY(!ink.writePng(path, {-10, -5, 20, 10}, 254, error));
    QVERIFY(ink.endStroke(1));
    QVERIFY2(ink.writePng(path, {-10, -5, 20, 10}, 254, error), qPrintable(error));
    QImageReader reader(path);
    const auto image = reader.read();
    QCOMPARE(image.size(), QSize(200, 100));
    QCOMPARE(image.pixelColor(50, 50), QColor(Qt::blue));
    QCOMPARE(image.pixelColor(0, 0).alpha(), 0);
    QCOMPARE(image.dotsPerMeterX(), 10000);
    QCOMPARE(QImageReader::imageFormat(path), QByteArray("png"));
}

void InkDrawingTests::qtPointerInput()
{
    InkDrawing ink;
    const QTransform itemToMm(.1, 0, 0, .1, -10, -5);
    QMouseEvent mousePress(QEvent::MouseButtonPress, {120, 80}, {120, 80}, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent mouseRelease(QEvent::MouseButtonRelease, {180, 80}, {180, 80}, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    mousePress.setAccepted(false);
    QVERIFY(ink.handlePointerEvent(&mousePress, itemToMm, Qt::black, 1));
    QVERIFY(mousePress.isAccepted());
    QVERIFY(ink.handlePointerEvent(&mouseRelease, itemToMm, Qt::black, 1));
    QCOMPARE(ink.strokes()[0].points[0].positionMm, QPointF(2, 3));
    QCOMPARE(ink.strokes()[0].points[0].pressure, 1);
    QCOMPARE(ink.strokes()[0].points.last().positionMm, QPointF(8, 3));
    QPointingDevice pen("Test pen", 7, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
                        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 1);
    QTabletEvent penPress(QEvent::TabletPress, &pen, {120, 80}, {120, 80}, .2, 0, 0, 0, 0, 0,
                          Qt::NoModifier, Qt::LeftButton, Qt::LeftButton);
    QTabletEvent penRelease(QEvent::TabletRelease, &pen, {180, 80}, {180, 80}, .8, 0, 0, 0, 0, 0,
                            Qt::NoModifier, Qt::LeftButton, Qt::NoButton);
    QVERIFY(ink.handlePointerEvent(&penPress, itemToMm, Qt::blue, 2));
    QVERIFY(!ink.handlePointerEvent(&mousePress, itemToMm, Qt::red, 1));
    QVERIFY(ink.handlePointerEvent(&penRelease, itemToMm, Qt::blue, 2));
    QCOMPARE(ink.strokes()[1].points[0].pressure, .2);
    QCOMPARE(ink.strokes()[1].points.last().pressure, .8);
    QPointingDevice touch("Test touch", 8, QInputDevice::DeviceType::TouchScreen, QPointingDevice::PointerType::Finger,
                          QInputDevice::Capability::Position, 2, 0);
    QTouchEvent touchBegin(QEvent::TouchBegin, &touch, Qt::NoModifier,
                           {QEventPoint(9, QEventPoint::State::Pressed, {120, 80}, {120, 80})});
    QTouchEvent touchCancel(QEvent::TouchCancel, &touch);
    QVERIFY(ink.handlePointerEvent(&touchBegin, itemToMm, Qt::black, 1));
    QVERIFY(ink.handlePointerEvent(&touchCancel, itemToMm, Qt::black, 1));
    QVERIFY(!ink.drawing());
    QCOMPARE(ink.strokes().size(), 2);
}

void InkDrawingTests::invalidInputAndOutput()
{
    InkDrawing ink;
    const auto nan = std::numeric_limits<qreal>::quiet_NaN();
    QVERIFY(!ink.beginStroke(1, {{nan, 0}, 1}, Qt::black, 1));
    QVERIFY(!ink.beginStroke(1, {{0, 0}, 2}, Qt::black, 1));
    QVERIFY(!ink.beginStroke(1, {{0, 0}, 1}, Qt::black, 0));
    QString error;
    QVERIFY(ink.render({0, 0, 10, 10}, nan, error).isNull());
    QVERIFY(!error.isEmpty());
    QVERIFY(ink.render({0, 0, 1000000, 1000000}, 300, error).isNull());
    QVERIFY(ink.render({0, 0, 9000, 9000}, 25.4, error).isNull());
    QVERIFY(ink.render({nan, 0, 10, 10}, 300, error).isNull());
    QVERIFY(ink.render({}, 300, error).isNull());
}

QTEST_MAIN(InkDrawingTests)
#include "ink_drawing_tests.moc"
