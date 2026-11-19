#include "app/project/maker_sdk_adapter.h"
#include "app/project/project_session.h"
#include "app/canvas/artwork_render.h"
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

using namespace cavo::project;

namespace {
const QString library = QStringLiteral(CAVO_TEST_MAKER_LIBRARY);
bool settled(const ProjectSession &project)
{
    return !project.busy() && project.revision() && project.sceneRevision() == project.revision();
}
QJsonObject object(const ProjectSession &project, int index = 0)
{
    auto result = QJsonObject::fromVariantMap(project.sceneObjects().value(index).toMap());
    result.remove("assetSource"); result.remove("pathData"); result.remove("fontSource");
    return result;
}
bool image(const QString &path, bool blank = false)
{
    QImage png(200, 100, QImage::Format_RGBA8888); png.fill(Qt::white);
    if (!blank) {
        QPainter painter(&png);
        painter.fillRect(QRect(20, 10, 160, 80), Qt::black);
        painter.fillRect(QRect(60, 30, 80, 40), Qt::white);
    }
    return png.save(path, "PNG");
}
}

class ImageTraceTests : public QObject {
    Q_OBJECT
private slots:
    void vectorRoundTripAndCam_data()
    {
        QTest::addColumn<QString>("mode");
        for (const auto mode : {"engraveLine", "engraveFill", "cut"}) QTest::newRow(mode) << QString(mode);
    }
    void vectorRoundTripAndCam()
    {
        QFETCH(QString, mode);
        QTemporaryDir dir; QVERIFY(dir.isValid());
        const auto png = dir.filePath("known.png"); QVERIFY(image(png));
        ProjectSession project(std::make_unique<MakerSdkAdapter>(library));
        QVERIFY(project.createProject(dir.filePath("project"))); QTRY_VERIFY(settled(project));
        QVERIFY(project.importImage(png, "image/png", 40, 20)); QTRY_VERIFY(settled(project));
        auto source = object(project);
        const QJsonArray transform{1.2, .3, .2, .9, 35., 45.};
        source.insert("transform", transform);
        source.insert("extensions", QJsonObject{{"fixture", "preserve-source"}});
        QVERIFY(project.replaceObject(source)); QTRY_VERIFY(settled(project));
        const QJsonObject borderLaser{{"mode", "engraveLine"}, {"powerPercent", 20.}, {"feedMmMin", 1000.}, {"repeat", 1}, {"airAssist", false}};
        const QJsonObject border{{"style", QJsonObject{{"kind", "solid"}}}, {"paddingMm", 1.}, {"output", true}, {"laser", borderLaser}};
        QVERIFY(project.applyCommand("setObjectBorder", {{"id", source.value("id")}, {"border", border}}));
        QTRY_VERIFY(settled(project));
        source = object(project);
        const auto revision = project.revision();
        const auto originalLayers = project.sceneLayers();
        QSignalSpy added(&project, &ProjectSession::objectAdded);
        bool uiResponsive = false;
        QVERIFY(project.traceImage(source.value("id").toString()));
        QCOMPARE(project.imageTraceState(), "running");
        QTimer::singleShot(0, &project, [&] { uiResponsive = true; });
        QTRY_VERIFY(!project.busy());
        QVERIFY(uiResponsive);
        QCOMPARE(project.imageTraceState(), "preview");
        QCOMPARE(project.revision(), revision); QCOMPARE(project.sceneObjects().size(), 1);
        const auto preview = project.imageTracePreview();
        QCOMPARE(preview.value("transform").toList(), transform.toVariantList());
        auto geometry = cavo::canvas::parseCanonicalPath(preview.value("d").toString());
        geometry.setFillRule(Qt::OddEvenFill);
        QVERIFY(!geometry.isEmpty());
        // Known 160x80 foreground in a 200x100 PNG mapped into 40x20 local millimeters.
        QVERIFY(qAbs(geometry.boundingRect().x() - 4) < .3);
        QVERIFY(qAbs(geometry.boundingRect().y() - 2) < .3);
        QVERIFY(qAbs(geometry.boundingRect().width() - 32) < .3);
        QVERIFY(qAbs(geometry.boundingRect().height() - 16) < .3);
        QCOMPARE(preview.value("fillRule").toString(), "evenodd");
        QVERIFY(geometry.contains(QPointF(5, 3))); QVERIFY(!geometry.contains(QPointF(20, 10)));
        QVERIFY(project.commitImageTrace()); QTRY_VERIFY(settled(project));
        QCOMPARE(project.sceneObjects().size(), 2); QCOMPARE(project.revision(), revision + 1);
        QCOMPARE(project.sceneLayers(), originalLayers);
        QCOMPARE(added.size(), 1);
        auto retained = object(project); auto traced = object(project, 1);
        auto expectedSource = source; expectedSource.insert("output", false);
        auto expectedBorder = expectedSource.value("border").toObject(); expectedBorder.insert("output", false);
        expectedSource.insert("border", expectedBorder);
        QCOMPARE(retained, expectedSource);
        QCOMPARE(traced.value("kind"), "path"); QCOMPARE(traced.value("transform"), source.value("transform"));
        QCOMPARE(traced.value("layerId"), source.value("layerId")); QVERIFY(traced.value("output").toBool());
        QCOMPARE(added.first().first().toString(), traced.value("id").toString());
        const auto link = traced.value("extensions").toObject().value("cavoImageTrace").toObject();
        QCOMPARE(link.value("sourceObjectId"), source.value("id"));
        QCOMPARE(link.value("sourceAssetHash"), source.value("assetHash"));
        QCOMPARE(link.value("widthMm"), 40); QCOMPARE(link.value("heightMm"), 20);
        project.undo(); QTRY_VERIFY(settled(project));
        QCOMPARE(project.sceneObjects().size(), 1); QCOMPARE(object(project), source);
        project.redo(); QTRY_VERIFY(settled(project));
        QCOMPARE(project.sceneObjects().size(), 2); QCOMPARE(object(project, 1), traced);
        // A traced path follows the existing precise transform/edit/history machinery.
        auto moved = traced; moved.insert("transform", QJsonArray{0., 1.1, -.8, 0., 70., 40.});
        auto laser = moved.value("laser").toObject(); laser.insert("mode", mode);
        if (mode == "engraveFill") laser.insert("lineIntervalMm", .3);
        moved.insert("laser", laser);
        QVERIFY(project.replaceObject(moved)); QTRY_VERIFY(settled(project));
        QCOMPARE(object(project, 1), moved);
        project.undo(); QTRY_VERIFY(settled(project)); QCOMPARE(object(project, 1), traced);
        project.redo(); QTRY_VERIFY(settled(project)); QCOMPARE(object(project, 1), moved);
        QVERIFY(project.saveProject()); QTRY_VERIFY(settled(project)); QVERIFY(!project.dirty());
        QVERIFY(QFile::remove(png));
        MakerSdkAdapter reopened(library);
        auto opened = reopened.openProject(project.projectRoot()); QVERIFY2(opened.ok, qPrintable(opened.message));
        const auto saved = reopened.snapshot();
        QCOMPARE(saved.payload.value("scene").toObject().value("objects").toArray(), (QJsonArray{retained, moved}));
        QCOMPARE(saved.payload.value("scene").toObject().value("layers").toArray(), originalLayers);
        const auto savedRevision = saved.payload.value("revision").toInteger();
        const auto jobPath = dir.filePath("vector.gcode");
        auto cam = reopened.startCam(savedRevision, {{"jobOutputPath", jobPath}}); QVERIFY2(cam.ok, qPrintable(cam.message));
        QTRY_VERIFY_WITH_TIMEOUT(([&] {
            if (cam.ok && cam.payload.value("state") != "succeeded") cam = reopened.pollCam();
            return !cam.ok || cam.payload.value("state") == "succeeded";
        })(), 15000);
        QVERIFY2(cam.ok, qPrintable(cam.message)); QCOMPARE(cam.payload.value("state"), "succeeded");
        const auto plan = cam.payload.value("plan").toObject();
        QCOMPARE(plan.value("sourceRevision").toInteger(), savedRevision);
        QCOMPARE(plan.value("physicalMachine"), false);
        const auto operations = plan.value("operations").toArray(); QVERIFY(!operations.isEmpty());
        for (const auto &value : operations) {
            const auto op = value.toObject();
            QCOMPARE(op.value("sourceObjectId"), moved.value("id")); QCOMPARE(op.value("mode"), mode);
        }
        QVERIFY(!cam.payload.value("preview").toObject().value("segments").toArray().isEmpty());
        QVERIFY(cam.payload.value("preview").toObject().value("rasterRows").toArray().isEmpty());
        QFile job(jobPath); QVERIFY(job.open(QIODevice::ReadOnly)); const auto gcode = job.readAll();
        QVERIFY(gcode.size() > 100); QVERIFY(gcode.contains("G1"));
        // Existing output state permits explicit mixed work rather than a second CAM model.
        QVERIFY(project.setObjectOutput(retained.value("id").toString(), true)); QTRY_VERIFY(settled(project));
        QVERIFY(object(project).value("output").toBool());
        project.undo(); QTRY_VERIFY(settled(project)); QVERIFY(!object(project).value("output").toBool());
    }
    void cancelAndStaleResults()
    {
        QTemporaryDir dir; const auto png = dir.filePath("source.png"); QVERIFY(image(png));
        ProjectSession project(std::make_unique<MakerSdkAdapter>(library));
        QVERIFY(project.createProject(dir.filePath("project"))); QTRY_VERIFY(settled(project));
        QVERIFY(project.importImage(png, "image/png", 40, 20)); QTRY_VERIFY(settled(project));
        const auto source = object(project); const auto id = source.value("id").toString();
        const auto revision = project.revision();
        QVERIFY(!project.traceImage(id, -1, 4)); QVERIFY(!project.traceImage(id, 128, 129));
        QVERIFY(project.traceImage(id)); project.cancelImageTrace(); QTRY_VERIFY(settled(project));
        QVERIFY(project.imageTracePreview().isEmpty()); QVERIFY(!project.commitImageTrace());
        QCOMPARE(project.revision(), revision); QCOMPARE(object(project), source);
        QVERIFY(project.traceImage(id)); QTRY_VERIFY(!project.busy()); QCOMPARE(project.imageTraceState(), "preview");
        QVERIFY(project.applyCommand("translateObjects", {{"ids", QJsonArray{id}}, {"dxMm", 2.}, {"dyMm", 0.}}));
        QTRY_VERIFY(settled(project)); QVERIFY(!project.commitImageTrace()); QCOMPARE(project.sceneObjects().size(), 1);
        // A revision change queued while SDK tracing runs must also reject a late result.
        QVERIFY(project.traceImage(id));
        QVERIFY(project.applyCommand("translateObjects", {{"ids", QJsonArray{id}}, {"dxMm", 1.}, {"dyMm", 0.}}));
        QTRY_VERIFY(settled(project)); QCOMPARE(project.imageTraceState(), "error");
        QVERIFY(project.imageTracePreview().isEmpty()); QCOMPARE(project.sceneObjects().size(), 1);
        QVERIFY(project.traceImage(id)); QTRY_VERIFY(!project.busy()); QCOMPARE(project.imageTraceState(), "preview");
        QVERIFY(project.createProject(dir.filePath("other"))); QTRY_VERIFY(settled(project));
        QVERIFY(!project.commitImageTrace()); QVERIFY(project.sceneObjects().isEmpty());
    }
    void emptyForegroundFailsWithoutMutation()
    {
        QTemporaryDir dir; const auto png = dir.filePath("white.png"); QVERIFY(image(png, true));
        ProjectSession project(std::make_unique<MakerSdkAdapter>(library));
        QVERIFY(project.createProject(dir.filePath("project"))); QTRY_VERIFY(settled(project));
        QVERIFY(project.importImage(png, "image/png", 40, 20)); QTRY_VERIFY(settled(project));
        const auto revision = project.revision(); const auto source = object(project);
        QVERIFY(project.traceImage(source.value("id").toString())); QTRY_VERIFY(!project.busy());
        QCOMPARE(project.imageTraceState(), "error"); QVERIFY(!project.imageTraceStatus().isEmpty());
        QVERIFY(project.imageTracePreview().isEmpty()); QCOMPARE(project.revision(), revision);
        QCOMPARE(object(project), source); QCOMPARE(project.sceneObjects().size(), 1);
    }
    void explicitMixedRasterAndVector()
    {
        QTemporaryDir dir; const auto png = dir.filePath("mixed.png"); QVERIFY(image(png));
        ProjectSession project(std::make_unique<MakerSdkAdapter>(library));
        QVERIFY(project.createProject(dir.filePath("project"))); QTRY_VERIFY(settled(project));
        QVERIFY(project.importImage(png, "image/png", 40, 20)); QTRY_VERIFY(settled(project));
        const auto id = object(project).value("id").toString();
        QVERIFY(project.traceImage(id)); QTRY_VERIFY(!project.busy());
        QVERIFY(project.commitImageTrace()); QTRY_VERIFY(settled(project));
        QVERIFY(!object(project).value("output").toBool());
        QVERIFY(project.setObjectOutput(id, true)); QTRY_VERIFY(settled(project));
        const auto revision = project.revision(); const auto vectorId = object(project, 1).value("id");
        QSignalSpy ready(&project, &ProjectSession::camGenerated);
        QVERIFY(project.generateCam({{"jobOutputPath", dir.filePath("mixed.gcode")}})); QTRY_VERIFY_WITH_TIMEOUT(settled(project), 15000);
        QCOMPARE(ready.size(), 1);
        const auto plan = ready.first()[8].toJsonObject(), preview = ready.first()[7].toJsonObject();
        const auto operations = plan.value("operations").toArray();
        QCOMPARE(plan.value("sourceRevision").toInteger(), qint64(revision));
        bool raster = false, vector = false;
        for (const auto &value : operations) {
            const auto op = value.toObject();
            raster |= op.value("sourceObjectId") == id && op.value("mode") == "raster";
            vector |= op.value("sourceObjectId") == vectorId && op.value("mode") == "engraveLine";
        }
        QVERIFY(raster && vector);
        QVERIFY(!preview.value("segments").toArray().isEmpty());
        QVERIFY(!preview.value("rasterRows").toArray().isEmpty());
    }
};

QTEST_GUILESS_MAIN(ImageTraceTests)
#include "image_trace_tests.moc"
