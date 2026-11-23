#include "app/canvas/ink_project_session.h"
#include "app/project/maker_sdk_adapter.h"
#include "app/project/project_session.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using cavo::canvas::InkDrawing;
using cavo::canvas::InkProjectSession;
using cavo::project::MakerSdkAdapter;
using cavo::project::PortResult;
using cavo::project::ProjectSession;

namespace {
const QString library = QStringLiteral(CAVO_TEST_MAKER_LIBRARY);
const QRectF bounds(-5, -2, 20, 10);

InkDrawing drawing(const QColor &color = Qt::black)
{
    InkDrawing ink;
    ink.beginStroke(1, {{-3, 3}, .3}, color, 1);
    ink.appendPoint(1, {{12, 3}, 1});
    ink.endStroke(1);
    return ink;
}

QByteArray source(const QColor &color = Qt::black)
{
    QString error;
    return drawing(color).encodeSource(bounds, 254, error);
}

QByteArray png(const QColor &color = Qt::black)
{
    QString error; QByteArray data; QBuffer buffer(&data); buffer.open(QIODevice::WriteOnly);
    drawing(color).render(bounds, 254, error).save(&buffer, "PNG");
    return data;
}

QJsonArray objects(MakerSdkAdapter &sdk)
{
    return sdk.snapshot().payload.value("scene").toObject().value("objects").toArray();
}

QJsonObject link(const QJsonObject &object)
{
    return object.value("extensions").toObject().value("cavoInkDrawing").toObject();
}

QJsonObject request(const QJsonObject &object = {}, double width = 20, double height = 10)
{
    return {{"id", object.value("id").toString()}, {"expectedSourceAssetHash", link(object).value("sourceAssetHash")},
        {"widthMm", width}, {"heightMm", height}, {"xMm", bounds.x()}, {"yMm", bounds.y()}};
}

bool settled(const ProjectSession &project)
{
    return !project.busy() && project.revision() && project.sceneRevision() == project.revision();
}

QJsonObject sessionObject(const ProjectSession &project)
{
    return project.sceneObjects().isEmpty() ? QJsonObject{} : QJsonObject::fromVariantMap(project.sceneObjects()[0].toMap());
}
} // namespace

class InkProjectTests : public QObject {
    Q_OBJECT
private slots:
    void pairedAssetHistory_data();
    void pairedAssetHistory();
    void editableInstanceSaveReopen();
    void replacementPreservesObject();
    void conflictsAndImportRollback();
    void failedStoreSynchronizesSession();
    void unknownSourcesRemainReadOnly_data();
    void unknownSourcesRemainReadOnly();
};

void InkProjectTests::pairedAssetHistory_data()
{
    QTest::addColumn<bool>("reuseSource"); QTest::addColumn<bool>("reusePng");
    QTest::newRow("two-new-assets") << false << false;
    QTest::newRow("source-no-op") << true << false;
    QTest::newRow("png-no-op") << false << true;
    QTest::newRow("both-assets-no-op") << true << true;
}

void InkProjectTests::pairedAssetHistory()
{
    QFETCH(bool, reuseSource); QFETCH(bool, reusePng);
    QTemporaryDir dir; MakerSdkAdapter sdk(library);
    auto result = sdk.createProject(dir.filePath("project")); QVERIFY2(result.ok, qPrintable(result.message));
    auto revision = result.payload.value("revision").toInteger();
    const auto initial = sdk.snapshot().payload.value("scene");
    result = sdk.storeInkDrawing(revision, request(), source(), png()); QVERIFY2(result.ok, qPrintable(result.message));
    QCOMPARE(result.payload.value("revision").toInteger(), revision + 3);
    revision = result.payload.value("revision").toInteger();
    const auto created = objects(sdk)[0].toObject();
    const auto beforeReplace = sdk.snapshot().payload.value("scene");
    const auto nextSource = reuseSource ? source() : source(Qt::blue);
    const auto nextPng = reusePng ? png() : png(Qt::blue);
    const auto edit = request(created, 21);
    result = sdk.storeInkDrawing(revision, edit, nextSource, nextPng); QVERIFY2(result.ok, qPrintable(result.message));
    QCOMPARE(result.payload.value("revision").toInteger(), revision + 1 + !reuseSource + !reusePng);
    revision = result.payload.value("revision").toInteger();
    const auto replaced = objects(sdk)[0].toObject();
    const auto afterReplace = sdk.snapshot().payload.value("scene");
    QCOMPARE(replaced.value("id"), created.value("id"));
    QByteArray data;
    QVERIFY(sdk.readInkSource(revision, created.value("id").toString(), data).ok); QCOMPARE(data, nextSource);
    result = sdk.storeInkDrawing(revision, request(replaced, 21), nextSource, nextPng);
    QVERIFY(result.ok); QCOMPARE(result.payload.value("revision").toInteger(), revision);
    QCOMPARE(result.payload.value("historyRecorded"), QJsonValue(false));
    result = sdk.applyCommands(revision, {{"action", "undoRefresh"}}); QVERIFY2(result.ok, qPrintable(result.message));
    revision = result.payload.value("revision").toInteger();
    QCOMPARE(sdk.snapshot().payload.value("scene"), beforeReplace);
    if (!reuseSource) QVERIFY(!sdk.readAsset(revision, link(replaced).value("sourceAssetHash").toString(), data).ok);
    if (!reusePng) QVERIFY(!sdk.readAsset(revision, replaced.value("assetHash").toString(), data).ok);
    result = sdk.applyCommands(revision, {{"action", "undoRefresh"}}); QVERIFY2(result.ok, qPrintable(result.message));
    revision = result.payload.value("revision").toInteger();
    QCOMPARE(sdk.snapshot().payload.value("scene"), initial);
    QVERIFY(!sdk.readAsset(revision, link(created).value("sourceAssetHash").toString(), data).ok);
    QVERIFY(!sdk.readAsset(revision, created.value("assetHash").toString(), data).ok);
    QVERIFY(!sdk.applyCommands(revision, {{"action", "undoRefresh"}}).ok);
    for (const auto &expected : {beforeReplace, afterReplace}) {
        result = sdk.applyCommands(revision, {{"action", "redoRefresh"}}); QVERIFY2(result.ok, qPrintable(result.message));
        revision = result.payload.value("revision").toInteger();
        QCOMPARE(sdk.snapshot().payload.value("scene"), expected);
    }
    QVERIFY(!sdk.applyCommands(revision, {{"action", "redoRefresh"}}).ok);
    QVERIFY(sdk.readInkSource(revision, created.value("id").toString(), data).ok); QCOMPARE(data, nextSource);
    // A duplicate drawing reuses both assets but still owns one object history item.
    result = sdk.storeInkDrawing(revision, request({}, 21), nextSource, nextPng); QVERIFY(result.ok);
    QCOMPARE(result.payload.value("revision").toInteger(), revision + 1);
    revision = result.payload.value("revision").toInteger(); QCOMPARE(objects(sdk).size(), 2);
    result = sdk.applyCommands(revision, {{"action", "undoRefresh"}}); QVERIFY(result.ok);
    QCOMPARE(sdk.snapshot().payload.value("scene"), afterReplace);
}

void InkProjectTests::editableInstanceSaveReopen()
{
    QTemporaryDir dir; const auto root = dir.filePath("project"); QString id; QByteArray firstSource;
    {
        ProjectSession project(std::make_unique<MakerSdkAdapter>(library)); InkProjectSession ink(&project);
        QVERIFY(project.createProject(root)); QTRY_VERIFY(settled(project));
        QVERIFY(ink.create(bounds, 254)); QVERIFY(ink.drawing()); *ink.drawing() = drawing();
        QSignalSpy stored(&project, &ProjectSession::inkStored);
        QVERIFY(ink.save()); QTRY_VERIFY(settled(project) && !ink.busy());
        QCOMPARE(stored.size(), 1); QVERIFY(stored[0][1].toBool());
        QVERIFY(ink.editable()); id = ink.objectId(); firstSource = ink.originalSource();
        QVERIFY(!id.isEmpty()); QCOMPARE(firstSource, source());
        QVERIFY(project.canUndo()); project.undo(); QTRY_VERIFY(settled(project));
        QVERIFY(project.sceneObjects().isEmpty()); QVERIFY(!project.canUndo()); QVERIFY(!ink.editable());
        project.redo(); QTRY_VERIFY(settled(project)); QCOMPARE(project.sceneObjects().size(), 1);
        // Existing resized images keep their physical image size when their source is edited.
        auto object = sessionObject(project); object.remove("assetSource");
        object.insert("widthMm", 40); object.insert("heightMm", 15);
        QVERIFY(project.replaceObject(object)); QTRY_VERIFY(settled(project));
        QVERIFY(project.saveProject()); QTRY_VERIFY(settled(project));
    }
    ProjectSession reopened(std::make_unique<MakerSdkAdapter>(library)); InkProjectSession ink(&reopened);
    QVERIFY(reopened.openProject(root)); QTRY_VERIFY(settled(reopened));
    QVERIFY(ink.open(id)); QTRY_VERIFY(!ink.busy()); QVERIFY2(ink.editable(), qPrintable(ink.error()));
    QCOMPARE(ink.originalSource(), firstSource); QCOMPARE(ink.boundsMm(), bounds); QCOMPARE(ink.dpi(), 254);
    const auto revision = reopened.revision();
    QVERIFY(ink.save()); QTRY_VERIFY(settled(reopened) && !ink.busy());
    QCOMPARE(reopened.revision(), revision); QVERIFY(!reopened.canUndo());
    QVERIFY(ink.drawing()->beginStroke(2, {{1, 5}, .7}, Qt::blue, 1)); QVERIFY(ink.drawing()->endStroke(2));
    QVERIFY(ink.drawing()->undo()); QCOMPARE(ink.drawing()->strokes().size(), 1);
    QVERIFY(ink.drawing()->redo());
    const auto before = sessionObject(reopened);
    QVERIFY(ink.save()); QTRY_VERIFY(settled(reopened) && !ink.busy());
    QVERIFY(ink.editable()); QCOMPARE(ink.objectId(), id); QVERIFY(ink.originalSource() != firstSource);
    const auto after = sessionObject(reopened);
    QCOMPARE(after.value("widthMm"), QJsonValue(40)); QCOMPARE(after.value("heightMm"), QJsonValue(15));
    reopened.undo(); QTRY_VERIFY(settled(reopened)); QCOMPARE(sessionObject(reopened), before);
    QVERIFY(!reopened.canUndo()); reopened.redo(); QTRY_VERIFY(settled(reopened)); QCOMPARE(sessionObject(reopened), after);
    QVERIFY(ink.open(id)); QTRY_VERIFY(!ink.busy()); QVERIFY(ink.editable());
    QCOMPARE(ink.drawing()->strokes().size(), 2);
    QVERIFY(reopened.renameProject("changed")); QTRY_VERIFY(settled(reopened)); QVERIFY(!ink.editable());
    QVERIFY(!ink.save()); QVERIFY(ink.open(id)); QTRY_VERIFY(!ink.busy()); QVERIFY(ink.editable());
}

void InkProjectTests::replacementPreservesObject()
{
    QTemporaryDir dir; MakerSdkAdapter sdk(library); auto result = sdk.createProject(dir.filePath("project")); QVERIFY(result.ok);
    result = sdk.storeInkDrawing(result.payload.value("revision").toInteger(), request(), source(), png()); QVERIFY(result.ok);
    auto revision = result.payload.value("revision").toInteger(); auto object = objects(sdk)[0].toObject();
    auto sibling = object; sibling.insert("id", "sibling"); sibling.insert("name", "Other image");
    object.insert("name", "Keep this name"); object.insert("output", false);
    object.insert("transform", QJsonArray{.8, .2, -.2, .8, 12, 8});
    auto extensions = object.value("extensions").toObject(); extensions.insert("other", QJsonObject{{"keep", 42}});
    object.insert("extensions", extensions);
    auto adjustments = object.value("adjustments").toObject(); adjustments.insert("brightness", .1); object.insert("adjustments", adjustments);
    result = sdk.applyCommands(revision, {{"edits", QJsonArray{
        QJsonObject{{"kind", "deleteObjects"}, {"ids", QJsonArray{object.value("id")}}},
        QJsonObject{{"kind", "addObject"}, {"object", sibling}}, QJsonObject{{"kind", "addObject"}, {"object", object}},
        QJsonObject{{"kind", "setObjectBorder"}, {"id", object.value("id")}, {"border", QJsonObject{
            {"style", QJsonObject{{"kind", "solid"}}}, {"paddingMm", 1}, {"output", false}, {"laser", QJsonValue::Null}}}}}}});
    QVERIFY2(result.ok, qPrintable(result.message)); revision = result.payload.value("revision").toInteger();
    const auto before = objects(sdk); object = before[1].toObject();
    result = sdk.storeInkDrawing(revision, request(object), source(Qt::blue), png(Qt::blue)); QVERIFY2(result.ok, qPrintable(result.message));
    revision = result.payload.value("revision").toInteger(); const auto after = objects(sdk);
    QCOMPARE(after[0], before[0]); auto updated = after[1].toObject();
    for (const auto *key : {"id", "layerId", "name", "transform", "output", "laser", "adjustments"})
        QCOMPARE(updated.value(key), object.value(key));
    auto previousBorder = object.value("border").toObject(), updatedBorder = updated.value("border").toObject();
    previousBorder.remove("sourceGeometryHash"); updatedBorder.remove("sourceGeometryHash");
    QCOMPARE(updatedBorder, previousBorder);
    QCOMPARE(updated.value("extensions").toObject().value("other"), extensions.value("other"));
    result = sdk.applyCommands(revision, {{"action", "undoRefresh"}}); QVERIFY(result.ok); QCOMPARE(objects(sdk), before);
    result = sdk.applyCommands(result.payload.value("revision").toInteger(), {{"action", "redoRefresh"}});
    QVERIFY(result.ok); QCOMPARE(objects(sdk), after);
}

void InkProjectTests::conflictsAndImportRollback()
{
    QTemporaryDir dir; MakerSdkAdapter sdk(library); auto result = sdk.createProject(dir.filePath("project")); QVERIFY(result.ok);
    auto revision = result.payload.value("revision").toInteger(); const auto initial = sdk.snapshot().payload.value("scene");
    // The second import reuses a source hash with a non-PNG MIME; AddObject must fail and roll back the first import.
    result = sdk.storeInkDrawing(revision, request(), source(), source()); QVERIFY(!result.ok);
    QVERIFY(result.payload.value("historyRecovery").toBool()); revision = result.payload.value("revision").toInteger();
    QCOMPARE(sdk.snapshot().payload.value("scene"), initial);
    QByteArray bytes; const auto hash = QString::fromLatin1(QCryptographicHash::hash(source(), QCryptographicHash::Sha256).toHex());
    QVERIFY(!sdk.readAsset(revision, hash, bytes).ok); QVERIFY(!sdk.applyCommands(revision, {{"action", "undoRefresh"}}).ok);
    result = sdk.storeInkDrawing(revision, request(), source(), png()); QVERIFY2(result.ok, qPrintable(result.message));
    revision = result.payload.value("revision").toInteger(); const auto before = sdk.snapshot().payload;
    auto edit = request(objects(sdk)[0].toObject()); edit.insert("expectedSourceAssetHash", QString(64, '0'));
    result = sdk.storeInkDrawing(revision, edit, source(Qt::blue), png(Qt::blue)); QVERIFY(!result.ok); QCOMPARE(result.code, QString("revision_conflict"));
    result = sdk.storeInkDrawing(revision - 1, request(objects(sdk)[0].toObject()), source(Qt::blue), png(Qt::blue)); QVERIFY(!result.ok);
    QCOMPARE(sdk.snapshot().payload, before);
    result = sdk.applyCommands(revision, {{"action", "undoRefresh"}}); QVERIFY(result.ok); QCOMPARE(sdk.snapshot().payload.value("scene"), initial);
}

void InkProjectTests::failedStoreSynchronizesSession()
{
    QTemporaryDir dir; ProjectSession project(std::make_unique<MakerSdkAdapter>(library));
    InkProjectSession ink(&project);
    QVERIFY(project.createProject(dir.filePath("project"))); QTRY_VERIFY(settled(project));
    const auto revision = project.revision(); QSignalSpy stored(&project, &ProjectSession::inkStored);
    QVERIFY(project.storeInkDrawing(revision, request(), source(), source()));
    QTRY_VERIFY(settled(project)); QCOMPARE(stored.size(), 1); QVERIFY(!stored[0][1].toBool());
    QCOMPARE(project.revision(), revision + 2);
    QVERIFY(project.sceneObjects().isEmpty()); QVERIFY(!project.canUndo()); QVERIFY(!project.canRedo());
    QVERIFY(ink.create(bounds, 254)); *ink.drawing() = drawing();
    QVERIFY(ink.save()); QTRY_VERIFY(settled(project) && !ink.busy());
    QVERIFY(ink.editable()); QCOMPARE(project.sceneObjects().size(), 1); QVERIFY(project.canUndo());
    project.undo(); QTRY_VERIFY(settled(project)); QVERIFY(project.sceneObjects().isEmpty()); QVERIFY(!project.canUndo());
}

void InkProjectTests::unknownSourcesRemainReadOnly_data()
{
    QTest::addColumn<QString>("unknown");
    QTest::newRow("codec-version") << QString("codec");
    QTest::newRow("link-version") << QString("link");
    QTest::newRow("source-mime-version") << QString("mime");
    QTest::newRow("renderer-version") << QString("renderer");
}

void InkProjectTests::unknownSourcesRemainReadOnly()
{
    QFETCH(QString, unknown); QTemporaryDir dir; const auto root = dir.filePath("project"); QString id; QJsonArray saved;
    {
        MakerSdkAdapter sdk(library); auto result = sdk.createProject(root); QVERIFY(result.ok);
        auto encoded = source();
        if (unknown == "codec") {
            auto object = QJsonDocument::fromJson(encoded).object(); object.insert("schemaVersion", 99);
            encoded = QJsonDocument(object).toJson(QJsonDocument::Compact);
        }
        auto placement = request(); placement.insert("xMm", 0); placement.insert("yMm", 0);
        result = sdk.storeInkDrawing(result.payload.value("revision").toInteger(), placement, encoded, png()); QVERIFY(result.ok);
        auto revision = result.payload.value("revision").toInteger(); auto object = objects(sdk)[0].toObject(); id = object.value("id").toString();
        if (unknown != "codec") {
            auto ext = object.value("extensions").toObject(); auto inkLink = link(object);
            if (unknown == "link") inkLink.insert("schemaVersion", 99);
            else if (unknown == "mime") inkLink.insert("sourceMime", "application/vnd.maker-desktop.ink+json;version=99");
            else inkLink.insert("renderer", QJsonObject{{"id", "maker-desktop-ink"}, {"version", "99"}});
            ext.insert("cavoInkDrawing", inkLink); object.insert("extensions", ext);
            if (unknown == "mime") {
                result = sdk.checkoutProject(revision); QVERIFY(result.ok);
                const auto token = result.payload.value("workspaceBaseToken").toString();
                for (const auto *name : {"manifest.json", "scene.json"}) {
                    QFile file(root + "/workspace/" + name); QVERIFY(file.open(QIODevice::ReadOnly));
                    auto document = QJsonDocument::fromJson(file.readAll()).object(); file.close();
                    if (QString::fromLatin1(name) == "scene.json") document.insert("objects", QJsonArray{object});
                    else {
                        auto assets = document.value("assets").toArray();
                        for (qsizetype i = 0; i < assets.size(); ++i) {
                            auto asset = assets[i].toObject();
                            if (asset.value("hash") == inkLink.value("sourceAssetHash")) {
                                asset.insert("mime", inkLink.value("sourceMime")); assets[i] = asset;
                            }
                        }
                        document.insert("assets", assets);
                    }
                    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
                    const auto bytes = QJsonDocument(document).toJson(); QCOMPARE(file.write(bytes), bytes.size());
                }
                result = sdk.refreshProject(revision, token);
            } else result = sdk.applyCommands(revision, {{"edits", QJsonArray{
                    QJsonObject{{"kind", "deleteObjects"}, {"ids", QJsonArray{id}}},
                    QJsonObject{{"kind", "addObject"}, {"object", object}}}}});
            QVERIFY2(result.ok, qPrintable(result.message)); revision = result.payload.value("revision").toInteger();
        }
        saved = objects(sdk); QVERIFY(sdk.saveProject(revision).ok);
        result = sdk.startCam(revision, {{"profileId", "cavo-virtual-c-v1"}, {"profileVersion", "1"},
            {"jobOutputPath", dir.filePath("preview.gcode")}}); QVERIFY2(result.ok, qPrintable(result.message));
        for (int i = 0; i < 5000; ++i) {
            result = sdk.pollCam();
            if (!result.ok || result.payload.value("state") != "running") break;
            QTest::qWait(1);
        }
        QVERIFY2(result.ok, qPrintable(result.message)); QCOMPARE(result.payload.value("state"), QJsonValue("succeeded"));
        QCOMPARE(result.payload.value("physicalMachine"), QJsonValue(false));
        QCOMPARE(result.payload.value("validation"), QJsonValue("virtual-runtime-only"));
        QVERIFY(!result.payload.value("preview").toObject().value("rasterRows").toArray().isEmpty());
    }
    ProjectSession project(std::make_unique<MakerSdkAdapter>(library)); InkProjectSession ink(&project);
    QVERIFY(project.openProject(root)); QTRY_VERIFY(settled(project));
    QVERIFY(ink.open(id)); QTRY_VERIFY(!ink.busy()); QVERIFY(!ink.editable()); QVERIFY(!ink.drawing());
    QVERIFY(!ink.error().isEmpty()); QVERIFY(!ink.save());
    auto object = sessionObject(project); object.remove("assetSource"); QCOMPARE(object, saved[0].toObject());
    QVERIFY(project.saveProject()); QTRY_VERIFY(settled(project));
    MakerSdkAdapter reread(library); QVERIFY(reread.openProject(root).ok); QCOMPARE(objects(reread), saved);
}

QTEST_MAIN(InkProjectTests)
#include "ink_project_tests.moc"
