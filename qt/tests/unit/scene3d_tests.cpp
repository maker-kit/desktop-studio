#include "app/project/geometry_asset.h"
#include "app/project/maker_sdk_adapter.h"
#include "app/project/project_session.h"
#include "app/project/surface_binding.h"
#include "app/scene3d/scene3d_session.h"
#include "app/scene3d/scene_camera.h"
#include "app/scene3d/scene_picking.h"
#include "app/scene3d/scene_geometry.h"
#include "app/canvas/artwork_render.h"

#include <QDataStream>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QCborArray>
#include <QCborMap>
#include <QCborValue>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QPainter>
#ifdef CAVO_TEST_METAL_SURFACE
#include <QGuiApplication>
QImage renderSurfacePixels(const cavo::scene3d::RenderScene &, const cavo::scene3d::SceneCamera &, const QSize &, QString &);
#endif
#include <limits>

using namespace cavo::project;
using cavo::scene3d::Scene3dSession;

namespace {

QByteArray triangleGlb(const QJsonObject &extra = {})
{
    QByteArray binary;
    QDataStream data(&binary, QIODevice::WriteOnly);
    data.setByteOrder(QDataStream::LittleEndian);
    data.setFloatingPointPrecision(QDataStream::SinglePrecision);
    for (const float value : {0.f, 0.f, 0.f, .01f, 0.f, 0.f, 0.f, .02f, .03f}) data << value;
    data << quint16(0) << quint16(1) << quint16(2) << quint16(0);
    QByteArray json = R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":44}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36,"target":34962},{"buffer":0,"byteOffset":36,"byteLength":6,"target":34963}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],"meshes":[{"name":"Triangle","primitives":[{"attributes":{"POSITION":0},"indices":1,"mode":4}]}],"nodes":[{"name":"Assembly","children":[1,2],"translation":[0.001,0.002,0.003]},{"name":"Mirrored","mesh":0,"scale":[-1,1,1]},{"name":"Second instance","mesh":0,"translation":[0.03,0,0]}],"scenes":[{"nodes":[0]}],"scene":0})";
    if (!extra.isEmpty()) {
        auto document = QJsonDocument::fromJson(json).object();
        for (auto it = extra.begin(); it != extra.end(); ++it) document.insert(it.key(), it.value());
        json = QJsonDocument(document).toJson(QJsonDocument::Compact);
    }
    while (json.size() % 4) json.append(' ');
    QByteArray result;
    QDataStream stream(&result, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("glTF", 4);
    stream << quint32(2) << quint32(28 + json.size() + binary.size());
    stream << quint32(json.size()) << quint32(0x4e4f534a);
    stream.writeRawData(json.constData(), json.size());
    stream << quint32(binary.size()) << quint32(0x004e4942);
    stream.writeRawData(binary.constData(), binary.size());
    return result;
}

QByteArray meshBytes(float coordinate = 1.f, quint32 index = 2)
{
    QByteArray result;
    QDataStream stream(&result, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
    stream.writeRawData("CAVOMSH1", 8);
    stream << quint64(3) << quint64(1);
    for (const float value : {0.f, 0.f, 0.f, coordinate, 0.f, 0.f, 0.f, 2.f, 3.f}) stream << value;
    stream << quint32(0) << quint32(1) << index;
    return result;
}

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QJsonObject snapshotScene(MakerSdkAdapter &adapter)
{
    return adapter.snapshot().payload.value("scene").toObject();
}

bool copyExample(const QString &name, const QString &target)
{
    const QString source = QStringLiteral(CAVO_TEST_EXAMPLES_ROOT) + '/' + name;
    QDirIterator files(source, QDir::Files, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const auto path = files.next();
        const auto destination = target + '/' + QDir(source).relativeFilePath(path);
        if (!QDir().mkpath(QFileInfo(destination).absolutePath()) || !QFile::copy(path, destination)) return false;
    }
    return true;
}

bool copyGlass(const QString &target) { return copyExample("glass-engraving", target); }

QJsonObject pointContext(const QJsonObject &scene)
{
    const auto definition = scene.value("space3d").toObject().value("definitions").toArray()[0].toObject();
    return {{"nodeId", "mountain-instance"}, {"assetHash", definition.value("assetHash")},
        {"materialBoundsMm", QJsonObject{{"min", QJsonArray{-30,-20,0}}, {"max", QJsonArray{30,20,80}}}}, {"marginMm", 1}};
}

PortResult finishPoints(MakerSdkAdapter &sdk, EngravePreviewPtr &preview)
{
    QElapsedTimer timer; timer.start();
    while (timer.elapsed() < 10000) {
        auto result = sdk.pollEngravePoints(preview);
        const auto state = result.payload.value("state").toString();
        if (!result.ok || (state != "running" && state != "queued")) return result;
        QTest::qWait(5);
    }
    return PortResult::failure("timeout", "Point task timed out");
}

} // namespace

class Scene3dTests final : public QObject {
    Q_OBJECT
private slots:
    void meshDecoderRejectsInvalidData();
    void frameOwnershipBlocksReuse();
    void selectionEdgesExcludeCoplanarTriangulation();
    void pickingResolvesNearestMirroredInstance();
    void cameraFitsBothViewportOrientations();
    void realImportHistoryAndPersistence();
    void geometryOnlyImportRequiresChoiceAndPreservesSource();
    void meshSamplingDraftPreviewHistoryAndReopen();
    void mixedTransactionHistoryAndBranching();
    void subtreeDeletionRestoresSharedDefinitionsAndRejectsArtwork();
    void refreshCheckpointMixesWithManualHistory();
    void deletionSessionRejectsStaleAndKeepsHistory();
    void pointSetupAndTransformMixWithCheckpoints();
    void assetObjectHistoryAcrossCheckpoints_data();
    void assetObjectHistoryAcrossCheckpoints();
    void failedAssetObjectCreationSynchronizesSession();
    void surfaceBindingHistoryAndPersistence();
    void furnitureRegenerationPreservesBindings();
    void furnitureViewsRemainSeparateFromProject();
    void boxViewsAndParameters_data();
    void boxViewsAndParameters();
    void furnitureAuditTracksEditsHistoryAndReopen();
    void routerPlanUsesFrozenAuditWithoutDeviceJob();
    void sessionSharesGeometryAndPreservesWorldOnReparent();
    void nodeMoveUsesAuthorHierarchyAndOneTransaction();
    void centerPointModelUsesMaterialAndPreservesTransform();
    void modelWidthScalesAroundCenterAndPreservesAsset();
    void modelRotationPreservesShapeAndCenter();
    void pointPlanExportKeepsSdkIdentityAndRejectsStaleDialog();
    void cameraPlanarDragFollowsViewAndZoom();
    void pointDecoderRejectsInvalidData();
    void realPointPlanAndRevisionIsolation();
    void pointSetupHistoryAndPersistence_data();
    void pointSetupHistoryAndPersistence();
    void persistentPointPlanRejectsMismatchedSetup();
    void pointSetupSessionTracksWorldBounds();
    void surfaceEditorPreservesPartAndStableBinding();
    void surfaceTextAndImageShareProjectAndBinding();
    void surfaceTextProjectionAndLegacyReopen_data();
    void surfaceTextProjectionAndLegacyReopen();
    void legacySurfaceFramesUpgradeTogetherAndLeaveCustomBinding();
    void surfaceCamFreezesBindingAndRejectsStale();
    void pointSessionCancellationAndInvalidation();
    void pointPickingFollowsPlaybackAndSlice();
};

void Scene3dTests::selectionEdgesExcludeCoplanarTriangulation()
{
    using namespace cavo::scene3d;
    MeshAsset quad;
    quad.positions = {{0,0,0},{10,0,0},{10,20,0},{0,0,0},{10,20,0},{0,20,0}};
    quad.indices = {0,1,2,3,4,5}; quad.minimum = {0,0,0}; quad.maximum = {10,20,0};
    const auto outline = cavo::scene3d::featureEdges(quad);
    QCOMPARE(outline->positions.size(), 4);
    QCOMPARE(outline->indices.size(), 8);
    QCOMPARE(cavo::scene3d::mainFaceNormal(quad), QVector3D(0,0,1));
    const auto box = cavo::scene3d::boundsBox({0,0,0},{10,20,1},false);
    const auto edges = cavo::scene3d::featureEdges(*box);
    QCOMPARE(edges->indices.size(), 24);
    QCOMPARE(cavo::scene3d::mainFaceNormal(*box), QVector3D(0,0,1));
    auto standing = *box;
    for (auto &position : standing.positions) { const auto x = position.x(); position.setX(position.z()); position.setZ(x); }
    QCOMPARE(cavo::scene3d::mainFaceNormal(standing), QVector3D(1,0,0));
    RenderScene scene;
    SceneNode overlay; overlay.id = "@selection:quad"; overlay.assetHash = "quad"; overlay.geometryKind = "selectionEdges";
    scene.nodes = {overlay}; scene.meshes.insert("quad", std::make_shared<MeshAsset>(quad));
    SceneCamera camera; camera.fit(quad.minimum,quad.maximum,{800,600}); camera.top();
    QVERIFY(cavo::scene3d::pickMesh(scene,camera,{800,600},{400,300}).isEmpty());
}

void Scene3dTests::mixedTransactionHistoryAndBranching()
{
    QTemporaryDir dir;
    const auto root = dir.filePath("mixed"), model = dir.filePath("triangle.glb");
    QVERIFY(copyExample("desk-chair", root));
    QVERIFY(writeFile(model, triangleGlb()));
    MakerSdkAdapter sdk(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    auto result = sdk.openProject(root); QVERIFY2(result.ok, qPrintable(result.message));
    auto revision = result.payload.value("revision").toInteger();
    QList<QJsonObject> states{sdk.snapshot().payload};
    auto remember = [&] {
        if (!result.ok) return false;
        revision = result.payload.value("revision").toInteger();
        states.append(sdk.snapshot().payload);
        return true;
    };
    auto apply = [&](const QJsonObject &edit) {
        result = sdk.applyCommands(revision, {{"edits", QJsonArray{edit}}});
        return remember();
    };
    const QJsonObject art{{"id", "manual-art"}, {"kind", "path"}, {"layerId", "layer-default"},
        {"name", "Artwork"}, {"d", "M0 0 L12 0 L12 10 L0 10 Z"}, {"transform", QJsonArray{1,0,0,1,0,0}}};
    QVERIFY2(apply({{"kind", "addObject"}, {"object", art}}), qPrintable(result.message));
    const auto oldNodeCount = snapshotScene(sdk).value("space3d").toObject().value("nodes").toArray().size();
    result = sdk.importGltf(revision, model); QVERIFY2(remember(), qPrintable(result.message));
    QVERIFY(result.payload.value("historyRecorded").toBool());
    QVERIFY(QFile::remove(model));
    const auto importedNodes = snapshotScene(sdk).value("space3d").toObject().value("nodes").toArray();
    auto transform = importedNodes[oldNodeCount + 1].toObject().value("localTransform").toArray();
    transform[12] = 35;
    QVERIFY2(apply({{"kind", "setProjectTitle"}, {"title", "Mixed history"}}), qPrintable(result.message));
    QVERIFY2(apply({{"kind", "set3dNodeTransform"}, {"id", importedNodes[oldNodeCount + 1].toObject().value("id")},
                    {"localTransform", transform}}), qPrintable(result.message));
    QVERIFY2(apply({{"kind", "setObjectBorder"}, {"id", "manual-art"}, {"border", QJsonObject{
        {"style", QJsonObject{{"kind", "solid"}}}, {"paddingMm", 2}, {"output", false}, {"laser", QJsonValue::Null}}}}), qPrintable(result.message));
    auto params = snapshotScene(sdk).value("space3d").toObject().value("definitions").toArray()[0].toObject()
        .value("extensions").toObject().value("generator").toObject().value("params").toObject();
    params.insert("tableLengthMm", 1250);
    result = sdk.generateFurniture(revision, params); QVERIFY2(remember(), qPrintable(result.message));
    QVERIFY2(apply({{"kind", "translateObjects"}, {"ids", QJsonArray{"manual-art"}}, {"dxMm", 4}, {"dyMm", 5}}), qPrintable(result.message));
    QVERIFY2(apply({{"kind", "delete3dNodeSubtree"}, {"id", importedNodes[oldNodeCount].toObject().value("id")}}), qPrintable(result.message));
    QVERIFY(result.payload.value("historyRecorded").toBool());
    // Save must preserve both host edits and the SDK checkpoint stack.
    QVERIFY(sdk.saveProject(revision).ok);
    for (qsizetype i = states.size() - 2; i >= 0; --i) {
        result = sdk.applyCommands(revision, {{"action", "undoRefresh"}});
        QVERIFY2(result.ok, qPrintable(QString("undo %1: %2").arg(i).arg(result.message)));
        revision = result.payload.value("revision").toInteger();
        const auto current = sdk.snapshot().payload;
        QCOMPARE(current.value("scene"), states[i].value("scene"));
        QCOMPARE(current.value("projectTitle"), states[i].value("projectTitle"));
    }
    QVERIFY(!sdk.applyCommands(revision, {{"action", "undoRefresh"}}).ok);
    for (qsizetype i = 1; i < states.size(); ++i) {
        result = sdk.applyCommands(revision, {{"action", "redoRefresh"}});
        QVERIFY2(result.ok, qPrintable(QString("redo %1: %2").arg(i).arg(result.message)));
        revision = result.payload.value("revision").toInteger();
        const auto current = sdk.snapshot().payload;
        QCOMPARE(current.value("scene"), states[i].value("scene"));
        QCOMPARE(current.value("projectTitle"), states[i].value("projectTitle"));
    }
    result = sdk.applyCommands(revision, {{"action", "undoRefresh"}});
    QVERIFY(result.ok); revision = result.payload.value("revision").toInteger();
    const auto beforeFailure = sdk.snapshot().payload;
    QVERIFY(!sdk.applyCommands(revision - 1, {{"action", "redoRefresh"}}).ok);
    QVERIFY(!sdk.applyCommands(revision, {{"action", "redoTransaction"}, {"expectedCheckpointId", "wrong"}}).ok);
    QVERIFY(!sdk.applyCommands(revision, {{"action", "undoRefresh"}, {"edits", QJsonArray{}}}).ok);
    QVERIFY(!sdk.applyCommands(revision, {{"edits", QJsonArray{QJsonObject{{"kind", "delete3dNodeSubtree"}, {"id", "missing"}}}}}).ok);
    QCOMPARE(sdk.snapshot().payload, beforeFailure);
    QVERIFY2(apply({{"kind", "setProjectTitle"}, {"title", "New branch"}}), qPrintable(result.message));
    QVERIFY(!sdk.applyCommands(revision, {{"action", "redoRefresh"}}).ok);
    QVERIFY(sdk.saveProject(revision).ok);
    QVERIFY(sdk.openProject(root).ok);
    revision = sdk.snapshot().payload.value("revision").toInteger();
    QVERIFY(!sdk.applyCommands(revision, {{"action", "undoRefresh"}}).ok);
}

void Scene3dTests::subtreeDeletionRestoresSharedDefinitionsAndRejectsArtwork()
{
    QTemporaryDir dir; const auto model = dir.filePath("triangle.glb");
    QVERIFY(writeFile(model, triangleGlb()));
    MakerSdkAdapter sdk(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    auto result = sdk.createProject(dir.filePath("project")); QVERIFY(result.ok);
    auto revision = result.payload.value("revision").toInteger();
    result = sdk.importGltf(revision, model); QVERIFY2(result.ok, qPrintable(result.message));
    revision = result.payload.value("revision").toInteger();
    const auto imported = snapshotScene(sdk), space = imported.value("space3d").toObject();
    const auto nodes = space.value("nodes").toArray();
    auto edit = [&](const QJsonObject &command) {
        result = sdk.applyCommands(revision, {{"edits", QJsonArray{command}}});
        if (result.ok) revision = result.payload.value("revision").toInteger();
        return result.ok;
    };
    QVERIFY2(edit({{"kind", "delete3dNodeSubtree"}, {"id", nodes[1].toObject().value("id")}}), qPrintable(result.message));
    const auto deleted = snapshotScene(sdk).value("space3d").toObject();
    QCOMPARE(deleted.value("definitions"), space.value("definitions"));
    QCOMPARE(deleted.value("nodes"), QJsonValue(QJsonArray{nodes[0], nodes[2]}));
    result = sdk.applyCommands(revision, {{"action", "undoRefresh"}}); QVERIFY(result.ok);
    revision = result.payload.value("revision").toInteger(); QCOMPARE(snapshotScene(sdk), imported);
    const QJsonObject art{{"id", "art"}, {"kind", "path"}, {"layerId", "layer-default"},
        {"name", "Artwork"}, {"d", "M0 0 L1 0 L1 1 Z"}, {"transform", QJsonArray{1,0,0,1,0,0}}};
    QVERIFY(edit({{"kind", "addObject"}, {"object", art}}));
    const QJsonObject binding{{"scope", "instance"}, {"nodeId", nodes[1].toObject().value("id")}, {"surface", "top"},
        {"planeToDefinition", QJsonArray{1,0,0,0,0,1,0,0,0,0,1,0,0,-30,20,1}},
        {"boundsMm", QJsonObject{{"min", QJsonArray{0,0}}, {"max", QJsonArray{10,30}}}},
        {"objectIds", QJsonArray{"art"}}, {"applyToAllInstances", false}};
    QVERIFY2(edit({{"kind", "setSurfaceBinding"}, {"id", "bound"}, {"binding", binding}}), qPrintable(result.message));
    const auto bound = sdk.snapshot().payload;
    QVERIFY(!edit({{"kind", "delete3dNodeSubtree"}, {"id", nodes[0].toObject().value("id")}}));
    QVERIFY(!edit({{"kind", "delete3dNodeSubtree"}, {"id", nodes[0].toObject().value("id")},
                   {"detachedObjects", "keepUnbound"}}));
    QCOMPARE(sdk.snapshot().payload, bound);
    // Failure must leave the ordinary binding edit at the visible history top.
    result = sdk.applyCommands(revision, {{"action", "undoRefresh"}}); QVERIFY2(result.ok, qPrintable(result.message));
    revision = result.payload.value("revision").toInteger();
    QVERIFY(snapshotScene(sdk).value("space3d").toObject().value("surfaceBindings").toArray().isEmpty());
    QVERIFY(edit({{"kind", "delete3dNodeSubtree"}, {"id", nodes[0].toObject().value("id")}}));
    QVERIFY(snapshotScene(sdk).value("space3d").toObject().value("definitions").toArray().isEmpty());
    result = sdk.applyCommands(revision, {{"action", "undoRefresh"}}); QVERIFY(result.ok);
    QCOMPARE(snapshotScene(sdk).value("space3d").toObject().value("nodes"), space.value("nodes"));
}

void Scene3dTests::refreshCheckpointMixesWithManualHistory()
{
    QTemporaryDir dir; const auto root = dir.filePath("project"), model = dir.filePath("triangle.glb");
    QVERIFY(writeFile(model, triangleGlb()));
    MakerSdkAdapter sdk(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    auto result = sdk.createProject(root); QVERIFY(result.ok);
    auto revision = result.payload.value("revision").toInteger();
    result = sdk.importGltf(revision, model); QVERIFY(result.ok); revision = result.payload.value("revision").toInteger();
    const auto imported = sdk.snapshot().payload;
    result = sdk.applyCommands(revision, {{"edits", QJsonArray{QJsonObject{{"kind", "setProjectTitle"}, {"title", "Before AI"}}}}});
    QVERIFY(result.ok); revision = result.payload.value("revision").toInteger();
    const auto renamed = sdk.snapshot().payload;
    result = sdk.checkoutProject(revision); QVERIFY(result.ok);
    const auto token = result.payload.value("workspaceBaseToken").toString();
    // Unchanged workspace contents do not create a checkpoint.
    result = sdk.refreshProject(revision, token); QVERIFY(result.ok);
    QVERIFY(!result.payload.value("changed").toBool()); QVERIFY(!result.payload.value("historyRecorded").toBool(true));
    QFile file(root + "/workspace/scene.json"); QVERIFY(file.open(QIODevice::ReadOnly));
    auto scene = QJsonDocument::fromJson(file.readAll()).object(); file.close();
    scene.insert("objects", QJsonArray{QJsonObject{{"id", "ai-art"}, {"kind", "path"}, {"layerId", "layer-default"},
        {"name", "AI artwork"}, {"d", "M0 0 L1 0 L1 1 Z"}, {"transform", QJsonArray{1,0,0,1,0,0}}}});
    QVERIFY(writeFile(file.fileName(), QJsonDocument(scene).toJson()));
    result = sdk.refreshProject(revision, token); QVERIFY2(result.ok, qPrintable(result.message));
    QVERIFY(result.payload.value("historyRecorded").toBool()); revision = result.payload.value("revision").toInteger();
    const auto refreshed = snapshotScene(sdk);
    result = sdk.applyCommands(revision, {{"edits", QJsonArray{QJsonObject{{"kind", "translateObjects"},
        {"ids", QJsonArray{"ai-art"}}, {"dxMm", 2}, {"dyMm", 3}}}}});
    QVERIFY(result.ok); revision = result.payload.value("revision").toInteger();
    const auto moved = snapshotScene(sdk);
    for (const auto &expected : QList<QJsonObject>{refreshed, renamed.value("scene").toObject(),
                                                 imported.value("scene").toObject()}) {
        result = sdk.applyCommands(revision, {{"action", "undoRefresh"}}); QVERIFY2(result.ok, qPrintable(result.message));
        revision = result.payload.value("revision").toInteger(); QCOMPARE(snapshotScene(sdk), expected);
    }
    result = sdk.checkoutProject(revision); QVERIFY(result.ok);
    result = sdk.refreshProject(revision, result.payload.value("workspaceBaseToken").toString());
    QVERIFY(result.ok); QVERIFY(!result.payload.value("changed").toBool());
    QVERIFY(!result.payload.value("historyRecorded").toBool(true));
    QCOMPARE(result.payload.value("revision").toInteger(), revision);
    // The ordinary title and native refresh redo entries survive the no-op.
    for (const auto &expected : QList<QJsonObject>{renamed.value("scene").toObject(), refreshed, moved}) {
        result = sdk.applyCommands(revision, {{"action", "redoRefresh"}}); QVERIFY2(result.ok, qPrintable(result.message));
        revision = result.payload.value("revision").toInteger(); QCOMPARE(snapshotScene(sdk), expected);
    }
}

void Scene3dTests::deletionSessionRejectsStaleAndKeepsHistory()
{
    QTemporaryDir dir; const auto model = dir.filePath("triangle.glb");
    QVERIFY(writeFile(model, triangleGlb()));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.createProject(dir.filePath("project"))); QTRY_VERIFY(!project.busy());
    QVERIFY(project.importGltf(model)); QTRY_VERIFY(!project.busy() && scene.nodes().size() == 3 && !scene.loading());
    const auto imported = project.space3d(); const auto id = scene.nodes()[0].toMap().value("id").toString();
    QVERIFY(project.renameProject("Temporary")); QTRY_VERIFY(!project.busy());
    project.undo(); QTRY_VERIFY(!project.busy()); QVERIFY(project.canRedo());
    QVERIFY(project.saveProject()); QTRY_VERIFY(!project.busy()); QVERIFY(!project.dirty());
    const auto savedRevision = project.revision();
    QVERIFY(project.importGltf(model)); QTRY_VERIFY(!project.busy());
    QCOMPARE(project.revision(), savedRevision); QVERIFY(!project.dirty());
    QVERIFY(project.canUndo() && project.canRedo());
    project.redo(); QTRY_VERIFY(!project.busy()); QCOMPARE(project.title(), QStringLiteral("Temporary"));
    project.undo(); QTRY_VERIFY(!project.busy());
    scene.selectNode(id); const auto revision = scene.revision();
    QVERIFY(!scene.deleteNodeSubtree(id, revision - 1)); QVERIFY(!scene.deleteNodeSubtree("missing", revision));
    QVERIFY(scene.deleteNodeSubtree(id, revision)); QVERIFY(!scene.deleteNodeSubtree(id, revision));
    QTRY_VERIFY(!project.busy() && scene.nodes().isEmpty()); QVERIFY(project.canUndo());
    project.undo(); QTRY_VERIFY(!project.busy() && scene.nodes().size() == 3 && !scene.loading());
    QCOMPARE(project.space3d(), imported); QVERIFY(project.canRedo());
    project.undo(); QTRY_VERIFY(!project.busy() && scene.nodes().isEmpty()); QVERIFY(!project.canUndo());
    project.redo(); QTRY_VERIFY(!project.busy() && scene.nodes().size() == 3 && !scene.loading());
    QCOMPARE(project.space3d(), imported);
    project.redo(); QTRY_VERIFY(!project.busy() && scene.nodes().isEmpty()); QVERIFY(!project.canRedo());
}

void Scene3dTests::pointSetupAndTransformMixWithCheckpoints()
{
    QTemporaryDir dir; const auto root = dir.filePath("glass"), model = dir.filePath("triangle.glb");
    QVERIFY(copyGlass(root)); QVERIFY(writeFile(model, triangleGlb()));
    MakerSdkAdapter sdk(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    auto result = sdk.openProject(root); QVERIFY(result.ok);
    auto revision = result.payload.value("revision").toInteger();
    const QJsonValue nodeId("mountain-instance");
    QJsonObject setup{{"nodeId", nodeId}, {"materialBoundsMm", QJsonObject{
        {"min", QJsonArray{-30,-20,0}}, {"max", QJsonArray{30,20,80}}}}, {"marginMm", 1}};
    auto apply = [&](const QJsonObject &edit) {
        result = sdk.applyCommands(revision, {{"edits", QJsonArray{edit}}});
        if (result.ok) revision = result.payload.value("revision").toInteger();
        return result.ok;
    };
    QList<QJsonObject> states{snapshotScene(sdk)};
    result = sdk.importGltf(revision, model); QVERIFY(result.ok); revision = result.payload.value("revision").toInteger();
    states.append(snapshotScene(sdk));
    const auto importedRoot = states.last().value("space3d").toObject().value("nodes").toArray()[1].toObject().value("id");
    setup.insert("marginMm", 2);
    QVERIFY2(apply({{"kind", "setPointEngravingSetup"}, {"id", "glass-volume-a"}, {"setup", setup}}), qPrintable(result.message));
    states.append(snapshotScene(sdk));
    auto transform = states.last().value("space3d").toObject().value("nodes").toArray()[0].toObject().value("localTransform").toArray();
    transform[12] = 3;
    QVERIFY(apply({{"kind", "set3dNodeTransform"}, {"id", nodeId}, {"localTransform", transform}})); states.append(snapshotScene(sdk));
    QVERIFY(apply({{"kind", "delete3dNodeSubtree"}, {"id", importedRoot}})); states.append(snapshotScene(sdk));
    for (qsizetype i = states.size() - 2; i >= 0; --i) {
        result = sdk.applyCommands(revision, {{"action", "undoRefresh"}}); QVERIFY2(result.ok, qPrintable(result.message));
        revision = result.payload.value("revision").toInteger(); QCOMPARE(snapshotScene(sdk), states[i]);
    }
    for (qsizetype i = 1; i < states.size(); ++i) {
        result = sdk.applyCommands(revision, {{"action", "redoRefresh"}}); QVERIFY2(result.ok, qPrintable(result.message));
        revision = result.payload.value("revision").toInteger(); QCOMPARE(snapshotScene(sdk), states[i]);
    }
}

void Scene3dTests::assetObjectHistoryAcrossCheckpoints_data()
{
    QTest::addColumn<bool>("text"); QTest::addColumn<bool>("surface");
    QTest::newRow("image") << false << false;
    QTest::newRow("font") << true << false;
    QTest::newRow("image-and-schema-upgrade") << false << true;
    QTest::newRow("font-and-schema-upgrade") << true << true;
}

void Scene3dTests::assetObjectHistoryAcrossCheckpoints()
{
    QFETCH(bool, text); QFETCH(bool, surface);
    const QString font = QStringLiteral("/System/Library/Fonts/Supplemental/Arial Unicode.ttf");
    if (text && !QFileInfo::exists(font)) QSKIP("Test font is unavailable");
    QTemporaryDir dir; const auto root = dir.filePath("table"), model = dir.filePath("triangle.glb");
    QVERIFY(copyExample("desk-chair", root)); QVERIFY(writeFile(model, triangleGlb()));
    QImage image(4,4,QImage::Format_RGB32); image.fill(Qt::green);
    const auto imagePath = dir.filePath("green.png"); QVERIFY(image.save(imagePath));
    MakerSdkAdapter sdk(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    auto result = sdk.openProject(root); QVERIFY(result.ok);
    auto revision = result.payload.value("revision").toInteger();
    QList<QJsonObject> states{sdk.snapshot().payload};
    auto remember = [&] {
        if (!result.ok) return false;
        revision = result.payload.value("revision").toInteger(); states.append(sdk.snapshot().payload); return true;
    };
    auto rename = [&](const QString &title) {
        result = sdk.applyCommands(revision, {{"edits", QJsonArray{QJsonObject{{"kind", "setProjectTitle"}, {"title", title}}}}});
        return remember();
    };
    result = sdk.importGltf(revision, model); QVERIFY2(remember(), qPrintable(result.message));
    QVERIFY(rename("Before asset"));
    QJsonObject context;
    if (surface) {
        QJsonObject top;
        for (const auto &value : snapshotScene(sdk).value("space3d").toObject().value("definitions").toArray())
            if (value.toObject().value("extensions").toObject().value("generator").toObject().value("role") == "top") top = value.toObject();
        context = {{"id", "artwork"}, {"binding", QJsonObject{{"scope", "definition"}, {"definitionId", top.value("id")},
            {"surface", "top"}, {"planeToDefinition", QJsonArray{1,0,0,0,0,1,0,0,0,0,1,0,0,0,18,1}},
            {"boundsMm", QJsonObject{{"min", QJsonArray{0,0}}, {"max", QJsonArray{1200,700}}}},
            {"objectIds", QJsonArray{}}, {"applyToAllInstances", true}}}};
    }
    const auto beforeAssetRevision = revision;
    result = text ? sdk.addText(revision, "History", font, "ArialUnicodeMS", context)
                  : sdk.importImage(revision, imagePath, "image/png", 10, 10, context);
    QVERIFY2(remember(), qPrintable(result.message));
    QCOMPARE(revision, beforeAssetRevision + 2);
    if (surface) QCOMPARE(result.payload.value("transactionKind"), QJsonValue("space3dSchemaUpgrade"));
    const auto firstObjectId = result.payload.value("sceneObjectId").toString();
    if (surface) {
        auto binding = snapshotScene(sdk).value("space3d").toObject().value("surfaceBindings").toArray()[0].toObject();
        binding.remove("id"); context.insert("binding", binding);
    }
    const auto beforeDuplicateRevision = revision;
    result = text ? sdk.addText(revision, "History", font, "ArialUnicodeMS", context)
                  : sdk.importImage(revision, imagePath, "image/png", 10, 10, context);
    QVERIFY2(remember(), qPrintable(result.message));
    QCOMPARE(revision, beforeDuplicateRevision + 1);
    result = sdk.applyCommands(revision, {{"edits", QJsonArray{QJsonObject{{"kind", "translateObjects"},
        {"ids", QJsonArray{firstObjectId}}, {"dxMm", 2}, {"dyMm", 3}}}}});
    QVERIFY2(remember(), qPrintable(result.message));
    QVERIFY(writeFile(model, triangleGlb().replace("Second instance", "Second Instance")));
    result = sdk.importGltf(revision, model); QVERIFY2(remember(), qPrintable(result.message));
    QVERIFY(rename("After asset")); QVERIFY(sdk.saveProject(revision).ok);
    for (qsizetype i = states.size() - 2; i >= 0; --i) {
        result = sdk.applyCommands(revision, {{"action", "undoRefresh"}});
        QVERIFY2(result.ok, qPrintable(QString("undo %1: %2").arg(i).arg(result.message)));
        revision = result.payload.value("revision").toInteger();
        const auto current = sdk.snapshot().payload;
        QCOMPARE(current.value("scene"), states[i].value("scene"));
        QCOMPARE(current.value("projectTitle"), states[i].value("projectTitle"));
        QCOMPARE(current.value("formatVersion"), states[i].value("formatVersion"));
    }
    QVERIFY(!sdk.applyCommands(revision, {{"action", "undoRefresh"}}).ok);
    QVERIFY(QFile::remove(model)); QVERIFY(QFile::remove(imagePath));
    for (qsizetype i = 1; i < states.size(); ++i) {
        result = sdk.applyCommands(revision, {{"action", "redoRefresh"}});
        QVERIFY2(result.ok, qPrintable(QString("redo %1: %2").arg(i).arg(result.message)));
        revision = result.payload.value("revision").toInteger();
        const auto current = sdk.snapshot().payload;
        QCOMPARE(current.value("scene"), states[i].value("scene"));
        QCOMPARE(current.value("projectTitle"), states[i].value("projectTitle"));
        QCOMPARE(current.value("formatVersion"), states[i].value("formatVersion"));
    }
    QVERIFY(!sdk.applyCommands(revision, {{"action", "redoRefresh"}}).ok);
}

void Scene3dTests::failedAssetObjectCreationSynchronizesSession()
{
    QTemporaryDir dir; const auto model = dir.filePath("triangle.glb"), imagePath = dir.filePath("image.png");
    QVERIFY(writeFile(model, triangleGlb()));
    QImage image(4,4,QImage::Format_RGB32); image.fill(Qt::cyan); QVERIFY(image.save(imagePath));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.createProject(dir.filePath("project"))); QTRY_VERIFY(!project.busy());
    QVERIFY(project.importGltf(model)); QTRY_VERIFY(!project.busy() && scene.nodes().size() == 3 && !scene.loading());
    const auto original = project.space3d();
    QVERIFY(project.renameProject("Temporary")); QTRY_VERIFY(!project.busy());
    project.undo(); QTRY_VERIFY(!project.busy()); QVERIFY(project.canRedo());
    const auto revision = project.revision();
    QSignalSpy failed(&project, &ProjectSession::commandFailed);
    const QJsonObject invalidSurface{{"id", "invalid"}, {"binding", QJsonObject{{"scope", "instance"},
        {"nodeId", "missing"}, {"surface", "top"}, {"planeToDefinition", QJsonArray{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1}},
        {"boundsMm", QJsonObject{{"min", QJsonArray{0,0}}, {"max", QJsonArray{100,100}}}},
        {"objectIds", QJsonArray{}}, {"applyToAllInstances", false}}}};
    QVERIFY(project.importImage(imagePath, "image/png", 10, 10, invalidSurface));
    QTRY_COMPARE(failed.count(), 1); QTRY_VERIFY(!project.busy() && scene.revision() == project.revision());
    QCOMPARE(project.space3d(), original); QVERIFY(project.sceneObjects().isEmpty());
    QCOMPARE(project.revision(), revision + 2); QVERIFY(project.canUndo()); QVERIFY(!project.canRedo());
    const auto beforeFontRevision = project.revision();
    const auto invalidFont = dir.filePath("invalid.ttf"); QVERIFY(writeFile(invalidFont, "invalid font bytes"));
    QVERIFY(project.addText("Failure", invalidFont, "InvalidFont"));
    QTRY_COMPARE(failed.count(), 2); QTRY_VERIFY(!project.busy() && scene.revision() == project.revision());
    QCOMPARE(project.revision(), beforeFontRevision + 2); QCOMPARE(project.space3d(), original);
    QVERIFY(project.sceneObjects().isEmpty() && project.canUndo() && !project.canRedo());
    project.undo(); QTRY_VERIFY(!project.busy() && scene.nodes().isEmpty()); QVERIFY(!project.canUndo());
    project.redo(); QTRY_VERIFY(!project.busy() && scene.nodes().size() == 3); QCOMPARE(project.space3d(), original);
    QVERIFY(project.importImage(imagePath, "image/png", 10, 10)); QTRY_VERIFY(!project.busy() && project.sceneObjects().size() == 1);
    project.undo(); QTRY_VERIFY(!project.busy() && project.sceneObjects().isEmpty());
    project.undo(); QTRY_VERIFY(!project.busy() && scene.nodes().isEmpty()); QVERIFY(!project.canUndo());
}

void Scene3dTests::pointDecoderRejectsInvalidData()
{
    QString error;
    for (const auto &data : {QByteArray("x,y,z\n0,0,0\n"), QByteArray("x_mm,y_mm,z_mm\n"),
         QByteArray("x_mm,y_mm,z_mm\n1,2,nan\n"), QByteArray("x_mm,y_mm,z_mm\n1,2,3,4\n"),
         QByteArray("x_mm,y_mm,z_mm\n1,2,1e39\n"), QByteArray("x_mm,y_mm,z_mm\n\xff,2,3\n")})
        QVERIFY(!PointAsset::decode(data, error));
    const auto points = PointAsset::decode("x_mm,y_mm,z_mm\r\n 1.1234567890123,2,3\n\n-1,4,5\n", error);
    QVERIFY2(points, qPrintable(error));
    QCOMPARE(points->positions.size(), 2);
    QCOMPARE(points->authorMaximum[0], 1.1234567890123);
    QCOMPARE(points->positions.first().y(), 2.f);
}

void Scene3dTests::surfaceEditorPreservesPartAndStableBinding()
{
    QTemporaryDir directory;
    const auto root = directory.filePath("table");
    QVERIFY(copyExample("desk-chair", root));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.openProject(root));
    QTRY_VERIFY(!project.busy() && scene.hasFurniture() && !scene.loading());
    QString top;
    for (const auto &node : scene.renderNodes()) if (node.furnitureRole == "top") top = node.id;
    QVERIFY(!top.isEmpty()); scene.selectNode(top);
    QVERIFY(scene.canEditSurface());
    scene.setViewMode("explode"); scene.setExplosion(.7);
    const auto nodes = project.space3d().value("nodes");
    const auto revision = project.revision();
    QVERIFY(scene.beginSurfaceEdit());
    QCOMPARE(project.revision(), revision); QCOMPARE(scene.surfaceBounds().value("max").toList(), QVariantList({1200.,700.}));
    const auto bindingId = scene.surfaceContext().value("id").toString();
    const QJsonObject object{{"id", "surface-mark"}, {"layerId", "layer-default"}, {"name", "Surface mark"},
        {"kind", "path"}, {"d", "M0 0 L20 0 L20 10 L0 10 Z"}, {"fillRule", "nonzero"},
        {"transform", QJsonArray{1,0,0,1,100,100}}, {"output", false}, {"laser", QJsonValue::Null}};
    QVERIFY(project.addObject(object, scene.surfaceContext()));
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision());
    QCOMPARE(project.revision(), revision + 1); QCOMPARE(scene.surfaceObjects().size(), 1);
    QCOMPARE(scene.surfaceContext().value("id").toString(), bindingId);
    QCOMPARE(project.space3d().value("surfaceBindings").toArray()[0].toObject().value("objectIds").toArray(), QJsonArray{"surface-mark"});
    QCOMPARE(scene.surfaceArtworks().size(), 1); QVERIFY(!scene.surfaceArtworks()[0].texture.isNull());
    const auto frame = scene.surfaceArtworks()[0].planeToDefinition;
    QCOMPARE(frame.map(QVector3D{100,100,0}), QVector3D(100,600,18));
    QVERIFY(project.applyCommand("translateObjects", {{"ids", QJsonArray{"surface-mark"}}, {"dxMm", 30}, {"dyMm", 20}}));
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision());
    QCOMPARE(scene.surfaceObjects()[0].toMap().value("transform").toList()[4].toDouble(), 130.);
    const auto movedRevision = project.revision();
    QSignalSpy failed(&project, &ProjectSession::commandFailed);
    QVERIFY(project.applyCommand("translateObjects", {{"ids", QJsonArray{"surface-mark"}}, {"dxMm", 2000}, {"dyMm", 0}}));
    QTRY_VERIFY(!project.busy()); QCOMPARE(failed.count(), 1); QCOMPARE(project.revision(), movedRevision);
    QVERIFY(project.deleteObject("surface-mark"));
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision());
    QVERIFY(scene.surfaceObjects().isEmpty()); QVERIFY(project.space3d().value("surfaceBindings").toArray().isEmpty());
    QCOMPARE(scene.surfaceContext().value("id").toString(), bindingId);
    project.undo(); QTRY_VERIFY(!project.busy() && scene.revision() == project.revision());
    QCOMPARE(scene.surfaceObjects().size(), 1); QCOMPARE(scene.surfaceContext().value("id").toString(), bindingId);
    QCOMPARE(project.space3d().value("nodes"), nodes);
    scene.endSurfaceEdit(); QVERIFY(!scene.surfaceEditing()); QCOMPARE(scene.selectedNodeId(), top);
    QCOMPARE(scene.viewMode(), QStringLiteral("explode")); QCOMPARE(scene.explosion(), .7);
    QVERIFY(project.saveProject()); QTRY_VERIFY(!project.busy());
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && scene.hasFurniture() && !scene.loading());
    scene.selectNode(top); QVERIFY(scene.beginSurfaceEdit());
    QCOMPARE(scene.surfaceContext().value("id").toString(), bindingId); QCOMPARE(scene.surfaceObjects().size(), 1);
    QCOMPARE(project.space3d().value("nodes"), nodes);
}

void Scene3dTests::surfaceTextAndImageShareProjectAndBinding()
{
    const QString font = QStringLiteral("/System/Library/Fonts/Supplemental/Arial Unicode.ttf");
    if (!QFileInfo::exists(font)) QSKIP("Test font is unavailable");
    QTemporaryDir directory;
    const auto root = directory.filePath("table");
    QVERIFY(copyExample("desk-chair", root));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && scene.hasFurniture() && !scene.loading());
    for (const auto &node : scene.renderNodes()) if (node.furnitureRole == "top") scene.selectNode(node.id);
    QVERIFY(scene.beginSurfaceEdit());
    const auto id = scene.surfaceContext().value("id");
    QVERIFY(project.addText("Surface", font, "ArialUnicodeMS", scene.surfaceContext()));
    QTRY_VERIFY_WITH_TIMEOUT(!project.busy() && scene.surfaceObjects().size() == 1, 10000);
    QCOMPARE(scene.surfaceObjects()[0].toMap().value("kind").toString(), QStringLiteral("text"));
    const auto textId = scene.surfaceObjects()[0].toMap().value("id").toString();
    QImage image(8,8,QImage::Format_RGBA8888); image.fill(Qt::red);
    const auto path = directory.filePath("red.png"); QVERIFY(image.save(path));
    QVERIFY(project.importImage(path, "image/png", 20,20,scene.surfaceContext()));
    QTRY_VERIFY_WITH_TIMEOUT(!project.busy() && scene.surfaceObjects().size() == 2, 10000);
    const auto objects = scene.surfaceObjects();
    QCOMPARE(scene.surfaceContext().value("id"), id);
    QCOMPARE(objects[1].toMap().value("kind").toString(), QStringLiteral("image"));
    QVERIFY(!scene.surfaceArtworks().isEmpty());
    bool red = false;
    const auto texture = scene.surfaceArtworks()[0].texture;
    for (int y = 0; y < texture.height() && !red; ++y)
        for (int x = 0; x < texture.width() && !red; ++x) { const auto pixel = texture.pixelColor(x,y); red = pixel.red() > 240 && pixel.green() < 10 && pixel.alpha() > 240; }
    QVERIFY(red);
    project.undo(); QTRY_VERIFY(!project.busy() && scene.surfaceObjects().size() == 1);
    QCOMPARE(scene.surfaceObjects()[0].toMap().value("id").toString(), textId);
    project.redo(); QTRY_VERIFY(!project.busy() && scene.surfaceObjects().size() == 2);
    QVERIFY(project.saveProject()); QTRY_VERIFY(!project.busy());
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && scene.hasFurniture() && !scene.loading());
    for (const auto &node : scene.renderNodes()) if (node.furnitureRole == "top") scene.selectNode(node.id);
    QVERIFY(scene.beginSurfaceEdit()); QCOMPARE(scene.surfaceObjects(), objects); QCOMPARE(scene.surfaceContext().value("id"), id);
}

void Scene3dTests::surfaceTextProjectionAndLegacyReopen_data()
{
    QTest::addColumn<QString>("role");
    QTest::addColumn<bool>("legacy");
    QTest::newRow("front") << QString("front") << false;
    QTest::newRow("lid") << QString("lid") << false;
    QTest::newRow("saved-front-nonzero-bounds-hole") << QString("front") << true;
    QTest::newRow("saved-lid-nonzero-bounds") << QString("lid") << true;
}

void Scene3dTests::surfaceTextProjectionAndLegacyReopen()
{
    QFETCH(QString, role); QFETCH(bool, legacy);
#ifndef CAVO_TEST_METAL_SURFACE
    QSKIP("Production Metal renderer is not configured");
#else
    using namespace cavo::scene3d;
    if (QGuiApplication::platformName() != "cocoa") QSKIP("Run with QT_QPA_PLATFORM=cocoa; no windows are created");
    QTemporaryDir directory;
    const auto root = directory.filePath("box"); QVERIFY(copyExample("lidded-storage-box", root));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && scene.hasFurniture() && !scene.loading());
    if (role == "front") {
        auto design = QJsonObject::fromVariantMap(scene.furnitureParams()); design.insert("kind", "fingerJointBox");
        design.insert("holeArrays", QJsonArray{QJsonObject{{"id","orientation-hole"},{"partRole","front"},
            {"rows",1},{"columns",1},{"holeDiameterMm",8},{"rowSpacingMm",12},{"columnSpacingMm",12},
            {"originXMm",40},{"originYMm",20},{"edgeMarginMm",5}}});
        QVERIFY(project.generateFurnitureDesign(project.revision(),design)); QTRY_VERIFY(!project.busy() && !scene.loading());
    }
    SceneNode part;
    for (const auto &node : scene.renderNodes()) if (node.furnitureRole == role) part = node;
    QVERIFY(!part.id.isEmpty()); scene.selectNode(part.id); QVERIFY(scene.beginSurfaceEdit());
    auto context = scene.surfaceContext(); auto binding = context.value("binding").toObject();
    const auto low = part.bounds.value("min").toArray(), high = part.bounds.value("max").toArray();
    if (legacy) {
        binding.insert("planeToDefinition",role == "front"
            ? QJsonArray{-1,0,0,0,0,1,0,0,0,0,-1,0,high[0],low[1],low[2],1}
            : QJsonArray{1,0,0,0,0,1,0,0,0,0,1,0,low[0],low[1],high[2],1});
        binding.insert("boundsMm",QJsonObject{{"min",QJsonArray{7,9}},
            {"max",QJsonArray{high[0].toDouble()-11,high[1].toDouble()-13}}});
        context.insert("binding",binding);
    }
    QVERIFY(project.addText("F7R", "/System/Library/Fonts/Supplemental/Arial Unicode.ttf", "ArialUnicodeMS", context));
    QTRY_VERIFY(!project.busy() && scene.surfaceObjects().size() == 1);
    const auto object = scene.surfaceObjects().first().toMap(); const auto id = object.value("id").toString();
    const auto t = object.value("transform").toList();
    QVERIFY(project.applyCommand("translateObjects",{{"ids",QJsonArray{id}},
        {"dxMm",25-t[4].toDouble()},{"dyMm",32-t[5].toDouble()}}));
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision());
    const auto objects = scene.surfaceObjects();
    const auto nodes = project.space3d().value("nodes"), definitions = project.space3d().value("definitions");
    QVERIFY(project.saveProject()); QTRY_VERIFY(!project.busy());
    QFile source(root+"/scene.json"); QVERIFY(source.open(QIODevice::ReadOnly)); const auto savedBytes = source.readAll(); source.close();
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && !scene.loading() && scene.revision() == project.revision());
    // SDK revisions belong to the opened session: reopen starts at 1; all
    // legacy bindings are upgraded together by exactly one additional commit.
    QCOMPARE(project.revision(),qulonglong(legacy ? 2 : 1)); QCOMPARE(project.dirty(),legacy);
    QVERIFY(source.open(QIODevice::ReadOnly)); QCOMPARE(source.readAll(),savedBytes); source.close();
    scene.selectNode(part.id); QVERIFY(scene.beginSurfaceEdit());
    QCOMPARE(scene.surfaceObjects(),objects); QCOMPARE(project.space3d().value("nodes"),nodes);
    QCOMPARE(project.space3d().value("definitions"),definitions);
    QCOMPARE(scene.surfaceContext().value("id"),context.value("id"));
    QCOMPARE(scene.surfaceContext().value("binding").toObject().value("boundsMm"),binding.value("boundsMm"));
    const auto frame = scene.surfaceContext().value("binding").toObject().value("planeToDefinition");
    if (role == "front") {
        const auto outline = cavo::canvas::parseCanonicalPath(scene.surfaceOutline());
        const QPointF hole(40,high[1].toDouble()-20);
        QVERIFY(!outline.contains(hole)); QVERIFY(outline.contains(hole+QPointF(7,0)));
    }
    const auto renderAndCheck = [&]() {
        const auto surface = scene.surfaceArtworks().first();
        // This is the actual 2D painter output, not a hand-drawn word/pixel fixture.
        QCOMPARE(surface.texture,cavo::canvas::artworkTexture(objects,surface.bounds));
        RenderScene render; render.nodes = {part}; render.meshes.insert(part.assetHash,scene.mesh(part.assetHash));
        SceneNode art; art.id="@test-artwork"; art.assetHash=surface.textureKey; art.geometryKind="surfaceArtwork";
        art.world=part.world*surface.planeToDefinition; render.nodes.append(art);
        render.meshes.insert(art.assetHash,surfaceArtworkMesh(surface.bounds)); render.textures.insert(art.assetHash,surface.texture);
        const QSize size(1200,800); SceneCamera camera; QVector3D minimum,maximum;
        QVERIFY(sceneBounds(render,minimum,maximum)); camera.fit(minimum,maximum,size);
        if (role == "front") camera.front(); else camera.top();
        QVERIFY(QVector3D::dotProduct(art.world.mapVector({0,0,1}),camera.eye()-camera.center())>0);
        const auto projection=camera.projection(size)*camera.view();
        const auto screen = [&](const QPointF &point) {
            // Independent physical reference: definition X goes right, its Y
            // goes up on the front/top view. Canvas Y must go down.
            const auto world=part.world.map(QVector3D(low[0].toDouble()+point.x(),high[1].toDouble()-point.y(),
                role == "front" ? low[2].toDouble() : high[2].toDouble()));
            const auto ndc=(projection*QVector4D(world,1)).toVector3DAffine();
            return QPointF((ndc.x()+1)*size.width()/2,(1-ndc.y())*size.height()/2);
        };
        const auto origin=screen(surface.bounds.topLeft()), end=screen(surface.bounds.bottomRight());
        QVERIFY(end.x()>origin.x()); QVERIFY(end.y()>origin.y());
        const QRectF target(origin,end); QString error;
        const auto actual=renderSurfacePixels(render,camera,size,error); QVERIFY2(!actual.isNull(),qPrintable(error));
        const auto overlap = [&](const QImage &texture) {
            QImage expected(size,QImage::Format_ARGB32_Premultiplied); expected.fill(Qt::transparent);
            QPainter p(&expected); p.setRenderHint(QPainter::SmoothPixmapTransform); p.drawImage(target,texture); p.end();
            int hits=0,total=0;
            for (int y=1;y<size.height()-1;++y) for (int x=1;x<size.width()-1;++x) {
                const auto pixel=actual.pixelColor(x,y);
                if (pixel.red()>145 || pixel.green()>180 || pixel.blue()>180) continue;
                ++total; bool hit=false;
                for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) hit |= qAlpha(expected.pixel(x+dx,y+dy))>20;
                hits += hit;
            }
            return total>40 ? double(hits)/total : 0.;
        };
        const auto correct=overlap(surface.texture), flippedX=overlap(surface.texture.flipped(Qt::Horizontal)),
            flippedY=overlap(surface.texture.flipped(Qt::Vertical));
        qInfo("%s pixels: correct=%.3f mirroredX=%.3f flippedY=%.3f",qPrintable(role),correct,flippedX,flippedY);
        QVERIFY(correct>.90); QVERIFY(flippedX<.25); QVERIFY(flippedY<.25);
        if (role == "front") {
            const auto hole=screen({40,high[1].toDouble()-20}).toPoint();
            QVERIFY(actual.pixelColor(hole).red()>245); // real mesh hole stays open
        }
    };
    scene.endSurfaceEdit(); QVERIFY(!scene.surfaceEditing());
    renderAndCheck(); QVERIFY(!QTest::currentTestFailed());
    QVERIFY(scene.beginSurfaceEdit());
    QVERIFY(project.applyCommand("translateObjects",{{"ids",QJsonArray{id}},{"dxMm",2},{"dyMm",1}}));
    QTRY_VERIFY(!project.busy() && scene.revision()==project.revision());
    project.undo(); QTRY_VERIFY(!project.busy() && scene.surfaceObjects()==objects);
    project.redo(); QTRY_VERIFY(!project.busy() && scene.surfaceObjects()!=objects);
    project.undo(); QTRY_VERIFY(!project.busy() && scene.surfaceObjects()==objects);
    QCOMPARE(scene.surfaceContext().value("binding").toObject().value("planeToDefinition"),frame);
    const auto stableRevision=project.revision(); QTest::qWait(50); QCOMPARE(project.revision(),stableRevision);
    QVERIFY(project.saveProject()); QTRY_VERIFY(!project.busy());
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && !scene.loading() && scene.revision()==project.revision());
    QCOMPARE(project.revision(),qulonglong(1)); QVERIFY(!project.dirty());
    scene.selectNode(part.id); QVERIFY(scene.beginSurfaceEdit()); QCOMPARE(scene.surfaceObjects(),objects);
    scene.endSurfaceEdit();
    renderAndCheck(); QVERIFY(!QTest::currentTestFailed());
    shutdownSceneRendering();
#endif
}

void Scene3dTests::legacySurfaceFramesUpgradeTogetherAndLeaveCustomBinding()
{
    QTemporaryDir directory; const auto root=directory.filePath("box"); QVERIFY(copyExample("lidded-storage-box",root));
    MakerSdkAdapter sdk(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)); QVERIFY(sdk.openProject(root).ok);
    auto scene=snapshotScene(sdk); const auto space=scene.value("space3d").toObject();
    QHash<QString,QJsonObject> definitions;
    for (const auto &value : space.value("definitions").toArray()) definitions.insert(value.toObject().value("id").toString(),value.toObject());
    QJsonArray edits;
    for (const auto &value : space.value("nodes").toArray()) {
        const auto node=value.toObject(), definition=definitions.value(node.value("definitionId").toString());
        const auto role=definition.value("extensions").toObject().value("generator").toObject().value("role").toString();
        if (role!="front" && role!="lid") continue;
        const auto low=definition.value("boundsMm").toObject().value("min").toArray();
        const auto high=definition.value("boundsMm").toObject().value("max").toArray();
        const bool front=role=="front";
        const QJsonArray legacy=front ? QJsonArray{-1,0,0,0,0,1,0,0,0,0,-1,0,high[0],low[1],low[2],1}
            : QJsonArray{1,0,0,0,0,1,0,0,0,0,1,0,low[0],low[1],high[2],1};
        const QJsonObject binding{{"scope","instance"},{"nodeId",node.value("id")},{"surface",front ? "bottom" : "top"},
            {"planeToDefinition",legacy},{"boundsMm",QJsonObject{{"min",QJsonArray{7,9}},{"max",QJsonArray{80,60}}}},
            {"objectIds",QJsonArray{role}},{"applyToAllInstances",false}};
        edits.append(QJsonObject{{"kind","addObject"},{"object",QJsonObject{{"id",role},{"layerId","layer-default"},{"name",role},
            {"kind","path"},{"d","M20 20 L25 20 L20 23 Z"},{"fillRule","nonzero"},
            {"transform",QJsonArray{1,0,0,1,0,0}},{"output",false},{"laser",QJsonValue::Null}}}});
        edits.append(QJsonObject{{"kind","setSurfaceBinding"},{"id",role},{"binding",binding}});
        if (front) {
            auto custom=binding; custom.insert("planeToDefinition",QJsonArray{1,0,0,0,0,1,0,0,0,0,-1,0,10,10,0,1});
            custom.insert("objectIds",QJsonArray{"custom"});
            auto object=edits[edits.size()-2].toObject().value("object").toObject(); object.insert("id","custom");
            edits.append(QJsonObject{{"kind","addObject"},{"object",object}});
            edits.append(QJsonObject{{"kind","setSurfaceBinding"},{"id","custom"},{"binding",custom}});
        }
    }
    auto result=sdk.applyCommands(sdk.snapshot().payload.value("revision").toInteger(),{{"edits",edits}});
    QVERIFY2(result.ok,qPrintable(result.message));
    const auto revision=result.payload.value("revision").toInteger(); QVERIFY(sdk.saveProject(revision).ok);
    const auto before=snapshotScene(sdk);
    result=sdk.openProject(root); QVERIFY2(result.ok,qPrintable(result.message));
    QCOMPARE(result.payload.value("surfaceFrameUpgradeCount").toInt(),2);
    QCOMPARE(result.payload.value("revision").toInteger(),qint64(2));
    const auto after=snapshotScene(sdk); QCOMPARE(after.value("objects"),before.value("objects"));
    const auto oldBindings=before.value("space3d").toObject().value("surfaceBindings").toArray();
    const auto bindings=after.value("space3d").toObject().value("surfaceBindings").toArray();
    QCOMPARE(bindings.size(),oldBindings.size());
    for (int i=0;i<bindings.size();++i) {
        auto updated=bindings[i].toObject(), original=oldBindings[i].toObject();
        if (updated.value("id")=="custom") QCOMPARE(updated,original);
        else { QVERIFY(updated.take("planeToDefinition")!=original.take("planeToDefinition")); QCOMPARE(updated,original); }
    }
    // The same official SDK batch used by the upgrade is atomic on failure.
    auto first=bindings.first().toObject(); const auto firstId=first.take("id");
    auto invalid=first; invalid.insert("nodeId","missing-node");
    result=sdk.applyCommands(2,{{"edits",QJsonArray{
        QJsonObject{{"kind","setSurfaceBinding"},{"id",firstId},{"binding",first}},
        QJsonObject{{"kind","setSurfaceBinding"},{"id","invalid"},{"binding",invalid}}}}});
    QVERIFY(!result.ok); QVERIFY(!result.message.isEmpty()); QCOMPARE(snapshotScene(sdk),after);
    QCOMPARE(sdk.snapshot().payload.value("revision").toInteger(),qint64(2));
}

void Scene3dTests::routerPlanUsesFrozenAuditWithoutDeviceJob()
{
    QTemporaryDir dir; const auto root = dir.filePath("table");
    QVERIFY(copyExample("desk-chair", root));
    MakerSdkAdapter sdk(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    auto result = sdk.openProject(root); QVERIFY2(result.ok, qPrintable(result.message));
    auto revision = result.payload.value("revision").toInteger();
    QJsonObject params{{"toolDiameterMm",6}, {"stockThicknessMm",18}, {"stepDownMm",3},
        {"stockAllowanceMm",0}, {"insideCornerRelief","dogbone"},
        {"tabs",QJsonObject{{"widthMm",8}, {"heightMm",5}, {"countPerOuterContour",4}}}};
    QJsonObject context{{"furnitureLayoutId","furniture-single-sheet-table"}, {"router",params}};
    const auto before = sdk.snapshot().payload;
    auto poll = [&] {
        for (int i = 0; i < 1000; ++i) {
            auto next = sdk.pollCam(); const auto state = next.payload.value("state").toString();
            if (!next.ok || (state != "running" && state != "queued")) return next;
            QTest::qWait(5);
        }
        return PortResult::failure("timeout", "Router did not finish");
    };
    auto invalid = context; invalid.insert("surfaceBindingId","conflicting-surface");
    QVERIFY(!sdk.startCam(revision,invalid).ok);
    invalid = context; invalid.insert("jobOutputPath",dir.filePath("forbidden.gcode"));
    QVERIFY(!sdk.startCam(revision,invalid).ok);
    QVERIFY2(sdk.startCam(revision,context).ok, "start virtual router");
    result = poll(); QVERIFY2(result.ok, qPrintable(result.message));
    QCOMPARE(result.payload.value("state").toString(), QString("succeeded"));
    QVERIFY(!result.payload.contains("jobPath")); QVERIFY(!QFile::exists(dir.filePath("forbidden.gcode")));
    const auto plan = result.payload.value("plan").toObject();
    QCOMPARE(plan.value("schemaVersion").toInt(),3); QCOMPARE(plan.value("process").toString(),QString("router2.5d"));
    QCOMPARE(plan.value("validation").toString(),QString("virtual-geometry-only"));
    QCOMPARE(plan.value("physicalMachine"),QJsonValue(false));
    QCOMPARE(sdk.snapshot().payload,before);
    const auto passes = result.payload.value("preview").toObject().value("routerPasses").toArray();
    QVERIFY(!passes.isEmpty()); bool limited15=false,limited18=false;
    for (const auto &value : passes) {
        const auto pass = value.toObject();
        if (pass.value("kind") != "router-profile-outside") continue;
        if (pass.value("depthMm").toDouble() > 13) {
            QCOMPARE(pass.value("tabLimited"),QJsonValue(true)); QCOMPARE(pass.value("tabTopDepthMm").toDouble(),13.);
            limited15 |= pass.value("depthMm").toDouble() == 15;
            limited18 |= pass.value("depthMm").toDouble() == 18;
        }
    }
    QVERIFY(limited15 && limited18);
    QVERIFY(sdk.startCam(revision,context).ok);
    const auto auditBefore = before.value("scene").toObject().value("layers");
    result = sdk.applyCommands(revision, {{"edits",QJsonArray{QJsonObject{{"kind","translateObjects"},
        {"ids",QJsonArray{"furniture-single-sheet-table-layout-top"}}, {"dxMm",-50}, {"dyMm",0}}}}});
    QVERIFY2(result.ok,qPrintable(result.message)); revision = result.payload.value("revision").toInteger();
    result = poll(); QVERIFY(!result.ok || result.payload.value("state") != "succeeded");
    result = sdk.applyCommands(revision,{{"action","undoRefresh"}}); QVERIFY(result.ok);
    revision = result.payload.value("revision").toInteger();
    QCOMPARE(snapshotScene(sdk).value("layers"),auditBefore);
    QVERIFY(sdk.startCam(revision,context).ok); QVERIFY(sdk.cancelCam().ok);
    result = poll(); QVERIFY(!result.ok || result.payload.value("state") != "succeeded");
    params.insert("stockThicknessMm",19); context.insert("router",params);
    result = sdk.startCam(revision,context);
    if (result.ok) result = poll();
    QVERIFY(!result.ok || result.payload.value("state") != "succeeded");
    QCOMPARE(sdk.snapshot().payload.value("revision").toInteger(), revision);
}

void Scene3dTests::surfaceCamFreezesBindingAndRejectsStale()
{
    QTemporaryDir directory;
    const auto root = directory.filePath("table");
    QVERIFY(copyExample("desk-chair", root));
    MakerSdkAdapter sdk(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    auto result = sdk.openProject(root); QVERIFY2(result.ok, qPrintable(result.message));
    quint64 revision = result.payload.value("revision").toInteger();
    const auto space = snapshotScene(sdk).value("space3d").toObject();
    QJsonObject top;
    for (const auto &value : space.value("definitions").toArray())
        if (value.toObject().value("extensions").toObject().value("generator").toObject().value("role") == "top") top = value.toObject();
    QVERIFY(!top.isEmpty());
    const auto low = top.value("boundsMm").toObject().value("min").toArray();
    const auto high = top.value("boundsMm").toObject().value("max").toArray();
    const QJsonObject object{{"id", "surface-mark"}, {"layerId", "layer-default"}, {"name", "Surface mark"},
        {"kind", "path"}, {"d", "M0 0 L30 0 L30 20 L0 20 Z"}, {"fillRule", "nonzero"}, {"transform", QJsonArray{1,0,0,1,100,80}},
        {"output", true}, {"laser", QJsonObject{{"mode", "engraveLine"}, {"powerPercent", 20},
            {"feedMmMin", 800}, {"repeat", 1}, {"airAssist", false}}}};
    const QJsonObject binding{{"scope", "definition"}, {"definitionId", top.value("id")}, {"surface", "top"},
        {"planeToDefinition", QJsonArray{1,0,0,0,0,1,0,0,0,0,1,0,low[0],low[1],high[2],1}},
        {"boundsMm", QJsonObject{{"min", QJsonArray{0,0}}, {"max", QJsonArray{1200,700}}}},
        {"objectIds", QJsonArray{}}, {"applyToAllInstances", true}};
    result = sdk.applyCommands(revision, {{"edits", objectCreationEdits(object, {{"id", "surface-plan"}, {"binding", binding}})}});
    QVERIFY2(result.ok, qPrintable(result.message)); revision = result.payload.value("revision").toInteger();
    const auto frozen = snapshotScene(sdk).value("space3d").toObject().value("surfaceBindings").toArray()[0].toObject();
    QJsonObject context{{"surfaceBindingId", "surface-plan"}, {"jobOutputPath", directory.filePath("surface.gcode")}};
    const auto poll = [&] {
        PortResult next;
        for (int i = 0; i < 1000; ++i) {
            next = sdk.pollCam();
            const auto state = next.payload.value("state").toString();
            if (!next.ok || (state != "running" && state != "queued")) return next;
            QTest::qWait(5);
        }
        return PortResult::failure("timeout", "CAM did not finish");
    };
    auto forged = context; forged.insert("objectIds", QJsonArray{"surface-mark"});
    QVERIFY(!sdk.startCam(revision, forged).ok);
    auto missing = context; missing.insert("surfaceBindingId", "missing");
    QVERIFY(!sdk.startCam(revision, missing).ok);
    QVERIFY(!sdk.startCam(revision - 1, context).ok);
    QVERIFY(sdk.startCam(revision, context).ok);
    result = poll(); QVERIFY2(result.ok, qPrintable(result.message));
    const auto plan = result.payload.value("plan").toObject();
    QCOMPARE(plan.value("schemaVersion"), 2); QCOMPARE(plan.value("surfaceBinding").toObject(), frozen);
    QCOMPARE(plan.value("coordinateSpace"), "surface-local"); QCOMPARE(plan.value("sourceRevision").toInteger(), qint64(revision));
    QCOMPARE(plan.value("operations").toArray().size(), 1); // The five cutting layout objects are outside this binding.
    QCOMPARE(plan.value("operations").toArray()[0].toObject().value("mode"), "engraveLine");
    QCOMPARE(result.payload.value("preview").toObject().value("header").toObject().value("bounds"), plan.value("bounds"));
    QVERIFY(!result.payload.value("preview").toObject().value("segments").toArray().isEmpty());
    QCOMPARE(plan.value("physicalMachine"), false); QCOMPARE(plan.value("validation"), "virtual-runtime-only");
    QVERIFY(QFileInfo::exists(directory.filePath("surface.gcode")));
    QVERIFY(surfacePlacementMatches(plan, snapshotScene(sdk)));
    const auto metadata = result.payload.value("jobMetadata").toObject();
    QVERIFY(metadata.value("sdkDigestVerified").toBool());
    QFile job(directory.filePath("surface.gcode")); QVERIFY(job.open(QIODevice::ReadOnly)); const auto jobBytes = job.readAll(); job.close();
    QCOMPARE(metadata.value("jobBytes").toInteger(), jobBytes.size());
    QCOMPARE(metadata.value("jobSha256").toString(), QString::fromLatin1(QCryptographicHash::hash(jobBytes,QCryptographicHash::Sha256).toHex()));
    QCOMPARE(metadata.value("jobProfile"), plan.value("machineProfile"));
    QCOMPARE(metadata.value("jobCoordinateSpace"), "surface-local"); QCOMPARE(metadata.value("jobUnit"), "mm");
    auto wrongPlacement = plan.value("surfacePlacement").toObject(); wrongPlacement.insert("targetDefinitionId", "other-plate");
    auto wrongPlan = plan; wrongPlan.insert("surfacePlacement", wrongPlacement);
    QVERIFY(!surfacePlacementMatches(wrongPlan,snapshotScene(sdk)));
    wrongPlacement = plan.value("surfacePlacement").toObject();
    auto instances = wrongPlacement.value("instances").toArray(); auto instance = instances[0].toObject();
    auto world = instance.value("definitionToWorld").toArray(); world[12] = world[12].toDouble()+1;
    instance.insert("definitionToWorld",world); instances[0] = instance; wrongPlacement.insert("instances",instances);
    wrongPlan.insert("surfacePlacement",wrongPlacement); QVERIFY(!surfacePlacementMatches(wrongPlan,snapshotScene(sdk)));

    context.insert("jobOutputPath", directory.filePath("cancelled.gcode"));
    QVERIFY(sdk.startCam(revision, context).ok);
    QTest::qWait(80);
    QVERIFY(sdk.cancelCam().ok);
    result = poll(); QVERIFY(!result.ok); QCOMPARE(result.code, QStringLiteral("cancelled"));
    QVERIFY(!QFileInfo::exists(directory.filePath("cancelled.gcode")));

    context.insert("jobOutputPath", directory.filePath("stale.gcode"));
    QVERIFY(sdk.startCam(revision, context).ok);
    result = sdk.applyCommands(revision, {{"edits", QJsonArray{QJsonObject{{"kind", "translateObjects"},
        {"ids", QJsonArray{"surface-mark"}}, {"dxMm", 5}, {"dyMm", 0}}}}});
    QVERIFY2(result.ok, qPrintable(result.message));
    result = poll(); QVERIFY(!result.ok); QCOMPARE(result.code, QStringLiteral("stale"));
    QVERIFY(!QFileInfo::exists(directory.filePath("stale.gcode")));

    revision = sdk.snapshot().payload.value("revision").toInteger();
    auto cutting = object; cutting.insert("laser", QJsonObject{{"mode", "cut"}, {"powerPercent", 20},
        {"feedMmMin", 800}, {"repeat", 1}, {"airAssist", false}});
    result = sdk.applyCommands(revision, {{"edits", QJsonArray{
        QJsonObject{{"kind", "deleteObjects"}, {"ids", QJsonArray{"surface-mark"}}},
        QJsonObject{{"kind", "addObject"}, {"object", cutting}}}}});
    QVERIFY2(result.ok, qPrintable(result.message)); revision = result.payload.value("revision").toInteger();
    QVERIFY(sdk.startCam(revision, context).ok);
    result = poll();
    QVERIFY(!result.ok || result.payload.value("state") == "failed");
    QVERIFY(!QFileInfo::exists(directory.filePath("stale.gcode")));
}

void Scene3dTests::realPointPlanAndRevisionIsolation()
{
    QTemporaryDir directory;
    const auto root = directory.filePath("glass");
    QVERIFY(copyGlass(root));
    MakerSdkAdapter sdk(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    const auto opened = sdk.openProject(root);
    QVERIFY2(opened.ok, qPrintable(opened.message));
    const auto revision = opened.payload.value("revision").toInteger();
    const auto scene = snapshotScene(sdk);
    auto context = pointContext(scene);
    QVERIFY(sdk.startEngravePoints(revision, context).ok);
    EngravePreviewPtr preview;
    auto polled = finishPoints(sdk, preview);
    QVERIFY2(polled.ok && preview, qPrintable(polled.message));
    QCOMPARE(preview->points->positions.size(), 420);
    QCOMPARE(preview->plan.value("sourceRevision").toInteger(), revision);
    QCOMPARE(preview->plan.value("physicalMachine"), QJsonValue(false));
    QCOMPARE(preview->plan.value("validation").toString(), QStringLiteral("virtual-runtime-only"));
    QCOMPARE(snapshotScene(sdk), scene);
    QCOMPARE(sdk.snapshot().payload.value("revision").toInteger(), revision);
    QByteArray csv;
    QVERIFY(sdk.readAsset(revision, context.value("assetHash").toString(), csv).ok);
    QString error;
    const auto source = PointAsset::decode(csv, error);
    QVERIFY(source);
    QCOMPARE(preview->points->positions, source->positions);

    auto request = context; request.insert("sourceRevision", revision);
    auto forgedPlan = preview->plan; forgedPlan.insert("assetHash", "wrong-source");
    QVERIFY(!EngravePreview::decode("broken-cbor", forgedPlan, request, error));
    QCborMap header = QCborValue::fromJsonValue(QJsonObject{{"schemaVersion",1},
        {"planHash",preview->plan.value("planHash")},{"sourceRevision",revision},
        {"unit","mm"},{"coordinateSystem","right-handed-z-up"},
        {"boundsMm",preview->plan.value("pointBoundsMm")},{"pointCount",420}}).toMap();
    QCborMap wrongBatch{{QStringLiteral("batchIndex"), 0}, {QStringLiteral("points"), QCborArray{
        QCborMap{{QStringLiteral("sourceIndex"), 1}, {QStringLiteral("positionMm"), QCborArray{0,0,5}}}}}};
    QVERIFY(!EngravePreview::decode(QCborValue(header).toCbor() + QCborValue(wrongBatch).toCbor(), preview->plan, request, error));
    QVERIFY(sdk.startEngravePoints(revision, context).ok);
    auto matrix = scene.value("space3d").toObject().value("nodes").toArray()[0].toObject().value("localTransform").toArray();
    matrix[12] = 1;
    const auto changed = sdk.applyCommands(revision, {{"edits",QJsonArray{QJsonObject{{"kind","set3dNodeTransform"},{"id","mountain-instance"},{"localTransform",matrix}}}}});
    QVERIFY2(changed.ok, qPrintable(changed.message));
    polled = finishPoints(sdk, preview);
    QVERIFY(!polled.ok); QVERIFY(!preview);
    QCOMPARE(polled.code, QStringLiteral("stale"));
    QVERIFY(sdk.saveProject(changed.payload.value("revision").toInteger()).ok);
    QVERIFY(sdk.openProject(root).ok);
    QCOMPARE(snapshotScene(sdk).value("space3d").toObject().value("nodes").toArray()[0].toObject().value("localTransform").toArray(), matrix);
}

void Scene3dTests::pointSessionCancellationAndInvalidation()
{
    QTemporaryDir directory;
    QVERIFY(copyGlass(directory.filePath("glass")));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.openProject(directory.filePath("glass")));
    QTRY_VERIFY(!project.busy() && scene.hasPoints() && !scene.loading());
    QVERIFY2(scene.error().isEmpty(), qPrintable(scene.error()));
    const auto node = scene.renderNodes()[0];
    QVERIFY(scene.points(node.assetHash));
    const auto revision = project.revision();
    QVERIFY(scene.generatePointPreview());
    scene.returnToPointEditing();
    QTRY_VERIFY(!project.busy());
    QVERIFY(!scene.pointPreview()); QCOMPARE(scene.previewState(), QStringLiteral("editing"));
    QVERIFY(scene.generatePointPreview());
    QTRY_COMPARE_WITH_TIMEOUT(scene.previewState(), QStringLiteral("ready"), 10000);
    QVERIFY2(scene.pointPreview(), qPrintable(scene.error()));
    QVERIFY(!scene.setMaterialSize(100,100,100));
    scene.selectNode(node.id);
    QVERIFY(!scene.setNodePosition(node.id, revision, 1,2,3));
    scene.setPointProgress(.25); QCOMPARE(scene.pointProgress(), .25);
    scene.setSliceEnabled(true); scene.setSliceHeight(17); QCOMPARE(scene.sliceHeight(), 17.);
    QCOMPARE(project.revision(), revision);
    auto matrix = scene.selectedTransform(); matrix[12] = 1;
    QVERIFY(project.applyCommand("set3dNodeTransform", {{"id",node.id},{"localTransform",QJsonArray::fromVariantList(matrix)}}));
    QTRY_VERIFY(!project.busy() && project.revision() > revision);
    QVERIFY(!scene.pointPreview()); QVERIFY(!scene.previewLocked());
    QVERIFY(scene.generatePointPreview());
    QTRY_COMPARE_WITH_TIMEOUT(scene.previewState(), QStringLiteral("ready"), 10000);
    scene.returnToPointEditing();
    QVERIFY(scene.setMaterialSize(10,10,10));
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision());
    QVERIFY(scene.generatePointPreview());
    QTRY_COMPARE_WITH_TIMEOUT(scene.previewState(), QStringLiteral("error"), 10000);
    QVERIFY(!scene.pointPreview()); QVERIFY(!scene.error().isEmpty());
}

void Scene3dTests::pointSetupHistoryAndPersistence_data()
{
    QTest::addColumn<int>("legacySchema");
    QTest::newRow("schema1-to-3") << 1;
    QTest::newRow("schema2-to-3") << 2;
}

void Scene3dTests::pointSetupSessionTracksWorldBounds()
{
    QTemporaryDir directory;
    const auto root = directory.filePath("glass");
    QVERIFY(copyGlass(root));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.openProject(root));
    QTRY_VERIFY(!project.busy() && scene.hasPoints() && !scene.loading());
    QVERIFY(scene.canPersistPointSetup()); QVERIFY(scene.pointSetupPersistent());
    const QJsonObject bounds{{"min", QJsonArray{-29,-19,-10}}, {"max", QJsonArray{31,21,70}}};
    QVERIFY(project.applyCommand("setPointEngravingSetup", {{"id", "glass-volume-a"}, {"setup", QJsonObject{
        {"nodeId", "mountain-instance"}, {"materialBoundsMm", bounds}, {"marginMm", 2}}}}));
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision());
    QCOMPARE(scene.materialBounds(), bounds.toVariantMap());
    QCOMPARE(scene.materialSize(), QVariantList({60.,40.,80.}));
    scene.setSliceHeight(-100); QCOMPARE(scene.sliceHeight(), -10.);
    scene.setSliceHeight(100); QCOMPARE(scene.sliceHeight(), 70.);
    QVERIFY(scene.setMaterialSize(75,40,80));
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision());
    const QJsonObject resized{{"min", QJsonArray{-36.5,-19,-10}}, {"max", QJsonArray{38.5,21,70}}};
    QCOMPARE(scene.materialBounds(), resized.toVariantMap());
    QVERIFY(project.saveProject()); QTRY_VERIFY(!project.busy());
    QVERIFY(project.openProject(root));
    QTRY_VERIFY(!project.busy() && scene.hasPoints() && !scene.loading());
    QCOMPARE(scene.materialBounds(), resized.toVariantMap()); QCOMPARE(scene.margin(), 2.);
    QVERIFY(project.applyCommand("setPointEngravingSetup", {{"id", "glass-volume-a"}, {"setup", QJsonValue::Null}}));
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision());
    QVERIFY(!scene.pointSetupPersistent());
    const auto revision = project.revision();
    QVERIFY(scene.generatePointPreview());
    QTRY_COMPARE_WITH_TIMEOUT(scene.previewState(), QStringLiteral("ready"), 10000);
    QVERIFY(scene.pointSetupPersistent()); QCOMPARE(project.revision(), revision + 1);
    QCOMPARE(scene.pointPlan().value("sourceRevision").toULongLong(), project.revision());
    QCOMPARE(scene.pointPlan().value("schemaVersion").toInt(), 2);
    QVERIFY(!scene.pointPlan().value("setupId").toString().isEmpty());
}

void Scene3dTests::pointSetupHistoryAndPersistence()
{
    QFETCH(int, legacySchema);
    QTemporaryDir directory;
    const auto root = directory.filePath("glass");
    QVERIFY(copyGlass(root));
    // Derive an old-reader fixture before opening it; all edits below go through the SDK.
    for (const auto *name : {"manifest.json", "scene.json"}) {
        QFile file(root + '/' + name);
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto document = QJsonDocument::fromJson(file.readAll()).object(); file.close();
        if (QString::fromLatin1(name) == "manifest.json") document.insert("formatVersion", legacySchema == 1 ? 3 : 4);
        else {
            auto space = document.value("space3d").toObject();
            space.insert("schemaVersion", legacySchema); space.remove("pointEngravingSetups");
            if (legacySchema == 1) space.remove("surfaceBindings");
            document.insert("space3d", space);
        }
        QVERIFY(writeFile(file.fileName(), QJsonDocument(document).toJson()));
    }
    MakerSdkAdapter sdk(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    auto result = sdk.openProject(root);
    QVERIFY2(result.ok, qPrintable(result.message));
    auto revision = result.payload.value("revision").toInteger();
    const auto apply = [&](const QJsonObject &batch) {
        result = sdk.applyCommands(revision, batch);
        if (result.ok) revision = result.payload.value("revision").toInteger();
        return result.ok;
    };
    auto matrix = snapshotScene(sdk).value("space3d").toObject().value("nodes").toArray()[0].toObject().value("localTransform").toArray();
    matrix[12] = 1;
    QVERIFY2(apply({{"edits", QJsonArray{QJsonObject{{"kind", "set3dNodeTransform"}, {"id", "mountain-instance"}, {"localTransform", matrix}}}}}), qPrintable(result.message));
    const auto beforeSetup = snapshotScene(sdk);
    QJsonObject setup{{"nodeId", "mountain-instance"},
        {"materialBoundsMm", QJsonObject{{"min", QJsonArray{-40,-30,-10}}, {"max", QJsonArray{40,30,90}}}}, {"marginMm", 2}};
    QVERIFY2(apply({{"edits", QJsonArray{QJsonObject{{"kind", "setPointEngravingSetup"}, {"id", "volume"}, {"setup", setup}}}}}), qPrintable(result.message));
    const auto configured = snapshotScene(sdk);
    QCOMPARE(configured.value("space3d").toObject().value("schemaVersion").toInt(), 3);
    QVERIFY2(apply({{"action", "undoRefresh"}}), qPrintable(result.message));
    QVERIFY(snapshotScene(sdk).value("space3d").toObject().value("pointEngravingSetups").toArray().isEmpty());
    QCOMPARE(snapshotScene(sdk), beforeSetup);
    QCOMPARE(snapshotScene(sdk).value("space3d").toObject().value("nodes"), beforeSetup.value("space3d").toObject().value("nodes"));
    QVERIFY2(apply({{"action", "undoRefresh"}}), qPrintable(result.message));
    QVERIFY2(apply({{"action", "redoRefresh"}}), qPrintable(result.message));
    QVERIFY2(apply({{"action", "redoRefresh"}}), qPrintable(result.message));
    QCOMPARE(snapshotScene(sdk), configured);
    setup.insert("marginMm", 3); matrix[13] = 2;
    QVERIFY2(apply({{"edits", QJsonArray{
        QJsonObject{{"kind", "setPointEngravingSetup"}, {"id", "volume"}, {"setup", setup}},
        QJsonObject{{"kind", "set3dNodeTransform"}, {"id", "mountain-instance"}, {"localTransform", matrix}}}}}), qPrintable(result.message));
    const auto changed = snapshotScene(sdk);
    QVERIFY2(apply({{"action", "undoRefresh"}}), qPrintable(result.message));
    QCOMPARE(snapshotScene(sdk), configured);
    QVERIFY2(apply({{"action", "redoRefresh"}}), qPrintable(result.message));
    QCOMPARE(snapshotScene(sdk), changed);
    QVERIFY(sdk.saveProject(revision).ok);
    result = sdk.openProject(root);
    QVERIFY2(result.ok, qPrintable(result.message));
    QCOMPARE(snapshotScene(sdk), changed);
    QCOMPARE(sdk.snapshot().payload.value("formatVersion").toInt(), 4);
    revision = result.payload.value("revision").toInteger();
    QVERIFY(sdk.startEngravePoints(revision, {{"setupId", "volume"}}).ok);
    EngravePreviewPtr preview;
    result = finishPoints(sdk, preview);
    QVERIFY2(result.ok && preview, qPrintable(result.message));
    QCOMPARE(preview->plan.value("schemaVersion").toInt(), 2);
    QCOMPARE(preview->plan.value("setupId").toString(), QStringLiteral("volume"));
    QCOMPARE(preview->plan.value("marginMm").toInt(), 3);
    QCOMPARE(preview->plan.value("materialBoundsMm"), setup.value("materialBoundsMm"));
    QVERIFY(!sdk.startEngravePoints(revision - 1, {{"setupId", "volume"}}).ok);
    QVERIFY(!sdk.startEngravePoints(revision, {{"setupId", "volume"}, {"marginMm", 1}}).ok);
    QVERIFY(!sdk.startEngravePoints(revision, {{"setupId", "missing"}}).ok);
}

void Scene3dTests::persistentPointPlanRejectsMismatchedSetup()
{
    const QJsonObject bounds{{"min", QJsonArray{0,0,0}}, {"max", QJsonArray{10,10,10}}};
    const QString hash = "sha256:" + QString(64, 'a');
    const QJsonObject request{{"sourceRevision", 7}, {"setupId", "volume"}, {"marginMm", 1},
        {"nodeId", "point-node"}, {"assetHash", "point-asset"}, {"materialBoundsMm", bounds}};
    const QJsonObject pointBounds{{"min", QJsonArray{2,3,4}}, {"max", QJsonArray{2,3,4}}};
    const QJsonObject plan{{"schemaVersion", 2}, {"planHash", hash}, {"sourceRevision", 7},
        {"setupId", "volume"}, {"marginMm", 1}, {"sourceNodeId", "point-node"}, {"assetHash", "point-asset"},
        {"materialBoundsMm", bounds}, {"usableBoundsMm", QJsonObject{{"min", QJsonArray{1,1,1}}, {"max", QJsonArray{9,9,9}}}},
        {"pointBoundsMm", pointBounds}, {"pointCount", 1}, {"physicalMachine", false},
        {"validation", "virtual-runtime-only"}, {"unit", "mm"}, {"coordinateSystem", "right-handed-z-up"}, {"ordering", "source"}};
    const auto header = QCborValue::fromJsonValue(QJsonObject{{"schemaVersion", 1}, {"planHash", hash},
        {"sourceRevision", 7}, {"pointCount", 1}, {"unit", "mm"}, {"coordinateSystem", "right-handed-z-up"}, {"boundsMm", pointBounds}});
    const auto batch = QCborValue::fromJsonValue(QJsonObject{{"batchIndex", 0}, {"points", QJsonArray{
        QJsonObject{{"sourceIndex", 0}, {"positionMm", QJsonArray{2,3,4}}}}}});
    const auto sequence = header.toCbor() + batch.toCbor();
    QString error;
    QVERIFY2(EngravePreview::decode(sequence, plan, request, error), qPrintable(error));
    for (const auto &pair : QList<QPair<QString,QJsonValue>>{{"setupId", "other"}, {"marginMm", 2}, {"schemaVersion", 1},
            {"sourceRevision", 6}, {"materialBoundsMm", QJsonObject{}}}) {
        auto forged = plan; forged.insert(pair.first, pair.second);
        QVERIFY(!EngravePreview::decode(sequence, forged, request, error));
    }
    auto legacyRequest = request; legacyRequest.remove("setupId");
    QVERIFY(!EngravePreview::decode(sequence, plan, legacyRequest, error));
    auto legacyPlan = plan; legacyPlan.insert("schemaVersion", 1); legacyPlan.remove("setupId"); legacyPlan.remove("marginMm");
    QVERIFY(EngravePreview::decode(sequence, legacyPlan, legacyRequest, error));
    legacyPlan.insert("marginMm", 1);
    QVERIFY(!EngravePreview::decode(sequence, legacyPlan, legacyRequest, error));
}

void Scene3dTests::pointPickingFollowsPlaybackAndSlice()
{
    using namespace cavo::scene3d;
    auto asset = std::make_shared<PointAsset>();
    asset->positions = {{0,0,10},{0,0,20}}; asset->minimum = {0,0,10}; asset->maximum = {0,0,20};
    RenderScene scene; SceneNode node; node.id = "points"; node.assetHash = "shared";
    scene.nodes = {node}; scene.points.insert("shared", asset); scene.pointPreview = true;
    SceneCamera camera; camera.fit({-1,-1,0},{1,1,20},{800,600}); camera.top();
    scene.progress = 0;
    QVERIFY(pickMesh(scene,camera,{800,600},{400,300}).isEmpty());
    scene.progress = 1; scene.sliceEnabled = true; scene.sliceHeight = 5;
    QVERIFY(pickMesh(scene,camera,{800,600},{400,300}).isEmpty());
    scene.sliceHeight = 15;
    QCOMPARE(pickMesh(scene,camera,{800,600},{400,300}),node.id);
}

void Scene3dTests::frameOwnershipBlocksReuse()
{
    cavo::scene3d::SceneFrame frame;
    QVERIFY(frame.reusable(nullptr));
    frame.submitted = true;
    QVERIFY(!frame.reusable(nullptr));
    frame.ready = true;
    QVERIFY(!frame.reusable(&frame));
    frame.sceneGraphUsers = 1;
    QVERIFY(!frame.reusable(nullptr));
    frame.sceneGraphUsers = 0; frame.gpuReaders = 1;
    QVERIFY(!frame.reusable(nullptr));
    frame.gpuReaders = 0;
    QVERIFY(frame.reusable(nullptr));
}

void Scene3dTests::pickingResolvesNearestMirroredInstance()
{
    using namespace cavo::scene3d;
    auto mesh = std::make_shared<MeshAsset>();
    mesh->positions = {{-20,-20,0}, {20,-20,0}, {0,20,0}};
    mesh->indices = {0,1,2}; mesh->minimum = {-20,-20,0}; mesh->maximum = {20,20,0};
    RenderScene scene;
    scene.meshes.insert("shared", mesh);
    SceneNode back; back.id = "back"; back.assetHash = "shared";
    SceneNode front = back; front.id = "mirrored-front";
    front.world.translate(0,0,10); front.world.scale(-2,1,1);
    scene.nodes = {front, back};
    SceneCamera camera;
    camera.fit({-40,-20,0},{40,20,10},{800,600}); camera.top();
    QCOMPARE(pickMesh(scene, camera, {800,600}, {400,300}), front.id);
    scene.nodes = {back, front};
    QCOMPARE(pickMesh(scene, camera, {800,600}, {400,300}), front.id);
    QVERIFY(pickMesh(scene, camera, {800,600}, {-1,300}).isEmpty());
    QVERIFY(pickMesh(scene, camera, {}, {400,300}).isEmpty());
    QVector3D low, high;
    QVERIFY(sceneBounds(scene, low, high));
    QCOMPARE(low, QVector3D(-40,-20,0)); QCOMPARE(high, QVector3D(40,20,10));
}

void Scene3dTests::cameraFitsBothViewportOrientations()
{
    for (const QSize size : {QSize(1200, 700), QSize(400, 900)}) {
        cavo::scene3d::SceneCamera camera;
        camera.fit(QVector3D(-600, -350, 0), QVector3D(600, 350, 740), size);
        const auto project = camera.projection(size) * camera.view();
        QCOMPARE(camera.projection(size)(3, 3), 1.f);
        QCOMPARE(camera.projection(size)(3, 2), 0.f);
        for (const float x : {-600.f, 600.f})
            for (const float y : {-350.f, 350.f})
                for (const float z : {0.f, 740.f}) {
                    const auto clip = project * QVector4D(x, y, z, 1);
                    QVERIFY(qAbs(clip.x() / clip.w()) <= 1);
                    QVERIFY(qAbs(clip.y() / clip.w()) <= 1);
                    QVERIFY(qAbs(clip.z() / clip.w()) <= 1);
                }
        camera.top();
        QVERIFY(qAbs(camera.view().determinant() - 1.f) < .001f);
        const auto beforeZoom = camera.distance();
        camera.zoom(2);
        QVERIFY(camera.distance() < beforeZoom);
        QVERIFY(qAbs(beforeZoom / camera.distance() - 1.05f * 1.05f) < .0001f);
        camera.orbit(400, 200);
        QVERIFY(qAbs(camera.view().determinant() - 1.f) < .001f);
        camera.front();
        QVERIFY(qAbs(camera.eye().z() - camera.center().z()) < .001);
    }
}

void Scene3dTests::meshDecoderRejectsInvalidData()
{
    QString error;
    const auto valid = meshBytes();
    const auto mesh = MeshAsset::decode(valid, error);
    QVERIFY2(mesh, qPrintable(error));
    QCOMPARE(mesh->positions.size(), 3);
    QCOMPARE(mesh->indices, QVector<quint32>({0, 1, 2}));
    QCOMPARE(mesh->maximum, QVector3D(1, 2, 3));
    QVERIFY(!MeshAsset::decode(valid.first(valid.size() - 1), error));
    QVERIFY(!MeshAsset::decode(valid + 'x', error));
    QVERIFY(!MeshAsset::decode(meshBytes(1, 3), error));
    QVERIFY(!MeshAsset::decode(meshBytes(std::numeric_limits<float>::quiet_NaN()), error));
    auto overflow = valid;
    overflow.replace(8, 8, QByteArray(8, '\xff'));
    QVERIFY(!MeshAsset::decode(overflow, error));
    QVERIFY(!error.isEmpty());
}

void Scene3dTests::furnitureRegenerationPreservesBindings()
{
    QTemporaryDir directory;
    const auto root = directory.filePath("table");
    QVERIFY(copyExample("desk-chair", root));
    MakerSdkAdapter sdk(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    auto result = sdk.openProject(root);
    QVERIFY2(result.ok, qPrintable(result.message));
    qint64 revision = result.payload.value("revision").toInteger();
    const auto original = snapshotScene(sdk);
    QJsonObject top;
    for (const auto &value : original.value("space3d").toObject().value("definitions").toArray())
        if (value.toObject().value("extensions").toObject().value("generator").toObject().value("role") == "top") top = value.toObject();
    QVERIFY(!top.isEmpty());
    auto params = top.value("extensions").toObject().value("generator").toObject().value("params").toObject();
    QCOMPARE(params.value("tableLengthMm").toDouble(), 1200.0);
    const QJsonObject art{{"id", "table-title"}, {"kind", "path"}, {"layerId", "layer-default"},
        {"name", "Decoration"}, {"d", "M0 0 L12 0 L12 10 L0 10 Z"}, {"transform", QJsonArray{1,0,0,1,0,0}}};
    const QJsonObject binding{{"scope", "definition"}, {"definitionId", top.value("id")}, {"surface", "top"},
        {"planeToDefinition", QJsonArray{1,0,0,0,0,-1,0,0,0,0,1,0,0,700,18,1}},
        {"boundsMm", QJsonObject{{"min", QJsonArray{0,0}}, {"max", QJsonArray{1200,700}}}},
        {"objectIds", QJsonArray{"table-title"}}, {"applyToAllInstances", true}};
    result = sdk.applyCommands(revision, {{"edits", QJsonArray{QJsonObject{{"kind", "addObject"}, {"object", art}},
        QJsonObject{{"kind", "setSurfaceBinding"}, {"id", "table-decoration"}, {"binding", binding}}}}});
    QVERIFY2(result.ok, qPrintable(result.message)); revision = result.payload.value("revision").toInteger();
    const auto originalBindings = snapshotScene(sdk).value("space3d").toObject().value("surfaceBindings");
    const auto beforeRegeneration = snapshotScene(sdk);
    params.insert("tableLengthMm", 1250);
    result = sdk.generateFurniture(revision, params);
    QVERIFY2(result.ok, qPrintable(result.message));
    QCOMPARE(result.payload.value("partCount").toInt(), 5);
    QCOMPARE(result.payload.value("producible"), QJsonValue(false));
    QVERIFY(result.payload.value("historyRecorded").toBool());
    revision = result.payload.value("revision").toInteger();
    const auto regenerated = snapshotScene(sdk);
    QCOMPARE(regenerated.value("objects").toArray().size(), 6);
    QCOMPARE(regenerated.value("space3d").toObject().value("surfaceBindings"), originalBindings);
    QVERIFY(!sdk.generateFurniture(revision - 1, params).ok);
    params.insert("tableLengthMm", 1100);
    QVERIFY(!sdk.generateFurniture(revision, params).ok);
    QCOMPARE(snapshotScene(sdk), regenerated);
    QCOMPARE(sdk.snapshot().payload.value("revision").toInteger(), revision);
    QVERIFY(sdk.saveProject(revision).ok);
    result = sdk.applyCommands(revision, {{"action", "undoRefresh"}});
    QVERIFY2(result.ok, qPrintable(result.message)); revision = result.payload.value("revision").toInteger();
    QCOMPARE(snapshotScene(sdk), beforeRegeneration);
    result = sdk.applyCommands(revision, {{"action", "redoRefresh"}});
    QVERIFY2(result.ok, qPrintable(result.message)); revision = result.payload.value("revision").toInteger();
    QCOMPARE(snapshotScene(sdk), regenerated);
    QVERIFY(sdk.saveProject(revision).ok);
    QVERIFY(sdk.openProject(root).ok);
    QCOMPARE(snapshotScene(sdk), regenerated);
}

void Scene3dTests::furnitureViewsRemainSeparateFromProject()
{
    QTemporaryDir directory;
    const auto root = directory.filePath("table");
    QVERIFY(copyExample("desk-chair", root));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.openProject(root));
    QTRY_COMPARE(scene.nodes().size(), 6);
    QTRY_VERIFY(!scene.loading());
    QVERIFY(scene.hasFurniture());
    const auto revision = project.revision();
    const auto original = project.space3d();
    const auto whole = scene.renderNodes();
    scene.setViewMode("explode"); scene.setExplosion(1);
    const auto exploded = scene.renderNodes();
    QCOMPARE(exploded.size(), whole.size());
    int changed = 0;
    for (int i = 0; i < whole.size(); ++i) if (whole[i].world != exploded[i].world) ++changed;
    QCOMPARE(changed, 5);
    QCOMPARE(project.space3d(), original); QCOMPARE(project.revision(), revision);
    scene.setViewMode("assembly");
    QCOMPARE(scene.renderNodes().size(), 3);
    scene.setAssemblyStep(1); QCOMPARE(scene.renderNodes().size(), 5);
    scene.setAssemblyStep(2); QCOMPARE(scene.renderNodes().size(), 6);
    scene.setViewMode("layout");
    const auto layoutId = project.sceneObjects().first().toMap().value("id").toString();
    scene.selectLayoutObject(layoutId);
    QCOMPARE(scene.selectedLayoutObjectId(), layoutId);
    QVERIFY(!scene.selectedNodeId().isEmpty());
    QVERIFY(!scene.setFurnitureParameter("tableLengthMm", 1250, revision - 1));
    QVERIFY(scene.setFurnitureParameter("tableLengthMm", 1250, revision));
    QTRY_COMPARE(scene.furnitureParams().value("tableLengthMm").toDouble(), 1250.0);
    QTRY_VERIFY(!project.busy() && !scene.loading());
    QCOMPARE(scene.nodes().size(), 6); QCOMPARE(project.sceneObjects().size(), 5);
    QCOMPARE(scene.selectedLayoutObjectId(), layoutId);
    QVERIFY(project.canUndo());
    const auto regenerated = project.space3d();
    const auto regeneratedRevision = project.revision();
    QSignalSpy failed(&project, &ProjectSession::commandFailed);
    QVERIFY(scene.setFurnitureParameter("tableLengthMm", 100, regeneratedRevision));
    QTRY_COMPARE(failed.count(), 1); QTRY_VERIFY(!project.busy());
    QCOMPARE(project.space3d(), regenerated); QCOMPARE(project.revision(), regeneratedRevision);
    QCOMPARE(scene.furnitureParams().value("tableLengthMm").toDouble(), 1250.0);
    const auto regularDiagnostics = project.furnitureDiagnostics().size();
    QVERIFY(regularDiagnostics > 0);
    QVERIFY(scene.setFurnitureParameter("tableLengthMm", 3000, project.revision()));
    QTRY_COMPARE(scene.furnitureParams().value("tableLengthMm").toDouble(), 3000.0);
    QTRY_VERIFY(!project.busy());
    QVERIFY(project.furnitureDiagnostics().size() > regularDiagnostics);
    QVERIFY(scene.setFurnitureParameter("tableLengthMm", 1250, project.revision()));
    QTRY_COMPARE(scene.furnitureParams().value("tableLengthMm").toDouble(), 1250.0);
    QTRY_VERIFY(!project.busy());
    QVERIFY(project.saveProject()); QTRY_VERIFY(!project.busy());
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && scene.revision() > 0);
    QCOMPARE(scene.furnitureParams().value("tableLengthMm").toDouble(), 1250.0);
    QCOMPARE(scene.viewMode(), "whole");
}

void Scene3dTests::boxViewsAndParameters_data()
{
    QTest::addColumn<bool>("lid");
    QTest::addColumn<bool>("dividers");
    QTest::newRow("open-box") << false << false;
    QTest::newRow("removable-lid") << true << false;
    QTest::newRow("divider-box") << false << true;
    QTest::newRow("divider-box-lid") << true << true;
}

void Scene3dTests::boxViewsAndParameters()
{
    QFETCH(bool, lid);
    QFETCH(bool, dividers);
    QTemporaryDir directory;
    const auto root = directory.filePath("box");
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.createNewProject(directory.path(), "box")); QTRY_VERIFY(!project.busy() && !scene.loading());
    QFile fixture(QStringLiteral(CAVO_TEST_MAKER_SDK_ROOT) + "/contracts/fixtures/control-v1/"
        + (dividers ? "generate-divider-box.json" : "generate-finger-joint-box.json"));
    QVERIFY(fixture.open(QIODevice::ReadOnly));
    auto design = QJsonDocument::fromJson(fixture.readAll()).object().value("design").toObject();
    if (lid) design.insert("lid", QJsonObject{{"kind", "removable"}, {"clearanceMm", .2}});
    QVERIFY(project.generateFurnitureDesign(project.revision(), design));
    QTRY_VERIFY2(!project.busy() && scene.furnitureKind() == "finger-joint-box" && !scene.loading(), qPrintable(project.statusMessage() + " / " + scene.furnitureKind() + " / " + scene.error()));
    const int parts = 5 + int(lid) + (dividers ? 2 : 0);
    QCOMPARE(scene.nodes().size(), parts + 1); QCOMPARE(project.sceneObjects().size(), parts);
    QCOMPARE(scene.furnitureLayoutAudit().value("parts").toList().size(), parts);
    QCOMPARE(scene.assemblySteps().size(), 3 + int(lid) + int(dividers));
    const auto whole = scene.renderNodes();
    QSet<QString> roles;
    for (const auto &node : whole) if (!node.furnitureRole.isEmpty()) roles.insert(node.furnitureRole);
    QSet<QString> expectedRoles{"bottom", "front", "back", "left", "right"};
    if (lid) expectedRoles.insert("lid");
    if (dividers) { expectedRoles.insert("divider-x-mid"); expectedRoles.insert("divider-y-mid"); }
    QCOMPARE(roles, expectedRoles);
    const auto original = project.space3d(); const auto revision = project.revision();
    scene.setViewMode("explode"); scene.setExplosion(1);
    const auto exploded = scene.renderNodes(); int moved = 0;
    for (int i = 0; i < whole.size(); ++i) if (whole[i].world != exploded[i].world) ++moved;
    QCOMPARE(moved, parts);
    scene.setViewMode("assembly"); scene.setAssemblyStep(0); QCOMPARE(scene.renderNodes().size(), 2);
    scene.setAssemblyStep(1); QCOMPARE(scene.renderNodes().size(), 4);
    scene.setAssemblyStep(2); QCOMPARE(scene.renderNodes().size(), 6);
    if (dividers) { scene.setAssemblyStep(3); QCOMPARE(scene.renderNodes().size(), 8); }
    scene.setAssemblyStep(100); QCOMPARE(scene.assemblyStep(), 2 + int(lid) + int(dividers)); QCOMPARE(scene.renderNodes().size(), parts + 1);
    QCOMPARE(project.space3d(), original); QCOMPARE(project.revision(), revision);
    scene.setViewMode("layout");
    const auto layoutId = project.sceneObjects().first().toMap().value("id").toString();
    scene.selectLayoutObject(layoutId); QCOMPARE(scene.selectedLayoutObjectId(), layoutId);
    QVERIFY(!scene.setFurnitureParameter("widthMm", 320, revision - 1));
    QVERIFY(!scene.setFurnitureParameter("id", 320, revision));
    QVERIFY(scene.setFurnitureParameter("widthMm", 320, revision));
    QTRY_VERIFY(!project.busy() && !scene.loading() && scene.revision() == project.revision());
    QCOMPARE(scene.furnitureParams().value("widthMm").toDouble(), 320.0);
    QCOMPARE(scene.furnitureParams().value("dividers").toList().size(), dividers ? 2 : 0);
    QCOMPARE(scene.selectedLayoutObjectId(), layoutId); QCOMPARE(scene.nodes().size(), parts + 1);
    QVERIFY(project.space3d() != original); const auto regenerated = project.space3d();
    QVERIFY(project.canUndo()); project.undo(); QTRY_VERIFY(!project.busy() && scene.revision() == project.revision());
    QCOMPARE(project.space3d(), original);
    QVERIFY(project.canRedo()); project.redo(); QTRY_VERIFY(!project.busy() && scene.revision() == project.revision());
    QCOMPARE(project.space3d(), regenerated);
    QVERIFY(scene.setFurnitureParameter("fitClearanceMm", 0, project.revision()));
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision());
    QCOMPARE(scene.furnitureParams().value("fitClearanceMm").toDouble(), 0.0);
    QVERIFY(project.saveProject()); QTRY_VERIFY(!project.busy());
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && !scene.loading());
    QCOMPARE(scene.furnitureKind(), "finger-joint-box"); QCOMPARE(scene.viewMode(), "whole");
    QCOMPARE(scene.furnitureParams().value("widthMm").toDouble(), 320.0);
    QCOMPARE(scene.furnitureParams().value("lid").toMap().value("kind").toString(), lid ? "removable" : "none");
    QCOMPARE(scene.furnitureParams().value("dividers").toList().size(), dividers ? 2 : 0);
}

void Scene3dTests::furnitureAuditTracksEditsHistoryAndReopen()
{
    QTemporaryDir directory;
    const auto root = directory.filePath("table");
    QVERIFY(copyExample("desk-chair", root));
    QFile fixture(root + "/scene.json");
    QVERIFY(fixture.open(QIODevice::ReadOnly));
    auto legacy = QJsonDocument::fromJson(fixture.readAll()).object(); fixture.close();
    auto layers = legacy.value("layers").toArray();
    for (int i = 0; i < layers.size(); ++i) {
        auto layer = layers[i].toObject(); layer.remove("cavoFurnitureLayout"); layers[i] = layer;
    }
    legacy.insert("layers", layers);
    QVERIFY(writeFile(fixture.fileName(), QJsonDocument(legacy).toJson()));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.openProject(root));
    QTRY_VERIFY(!project.busy() && scene.hasFurniture() && scene.revision() == project.revision());
    QVERIFY(scene.furnitureLayoutAudit().isEmpty());
    QVERIFY(project.generateFurniture(project.revision(), QJsonObject::fromVariantMap(scene.furnitureParams())));
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision() && !scene.furnitureLayoutAudit().isEmpty());
    const auto audit = scene.furnitureLayoutAudit();
    const auto assembly = project.space3d();
    QCOMPARE(audit.value("schemaVersion").toInt(), 1);
    QCOMPARE(audit.value("parts").toList().size(), 5);
    QCOMPARE(audit.value("minimumObservedGapMm").toDouble(), 20.0);
    const auto part = audit.value("parts").toList().first().toMap();
    const auto id = part.value("layoutObjectId").toString();
    const auto hasCode = [&scene](const QString &code) {
        for (const auto &value : scene.furnitureLayoutAudit().value("diagnostics").toList())
            if (value.toMap().value("code") == code && value.toMap().value("severity") == "error") return true;
        return false;
    };
    QVERIFY(project.applyCommand("translateObjects", {{"ids", QJsonArray{id}}, {"dxMm", -50}, {"dyMm", 0}}));
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision() && hasCode("layout-sheet-overflow"));
    const auto moved = scene.furnitureLayoutAudit();
    const auto movedPart = moved.value("parts").toList().first().toMap();
    QCOMPARE(movedPart.value("boundsMm").toMap().value("min").toList().first().toDouble(), -30.0);
    QCOMPARE(movedPart.value("objectTransform").toList()[4].toDouble(), -50.0);
    QVERIFY(movedPart.value("contourHash") != part.value("contourHash"));
    QCOMPARE(project.space3d(), assembly);
    project.undo();
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision() && scene.furnitureLayoutAudit() == audit);
    project.redo();
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision() && scene.furnitureLayoutAudit() == moved);
    QVERIFY(project.saveProject()); QTRY_VERIFY(!project.busy());
    QVERIFY(project.openProject(root));
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision() && scene.furnitureLayoutAudit() == moved);
    QCOMPARE(project.space3d(), assembly);
    QVERIFY(project.applyCommand("translateObjects", {{"ids", QJsonArray{id}}, {"dxMm", 50}, {"dyMm", 0}}));
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision() && scene.furnitureLayoutAudit() == audit);
    const auto other = audit.value("parts").toList()[1].toMap();
    const auto source = part.value("boundsMm").toMap().value("min").toList();
    const auto target = other.value("boundsMm").toMap().value("min").toList();
    QVERIFY(project.applyCommand("translateObjects", {{"ids", QJsonArray{id}},
        {"dxMm", target[0].toDouble() - source[0].toDouble()}, {"dyMm", target[1].toDouble() - source[1].toDouble()}}));
    QTRY_VERIFY(!project.busy() && scene.revision() == project.revision() && hasCode("layout-part-overlap"));
    QCOMPARE(project.space3d(), assembly);
}

void Scene3dTests::surfaceBindingHistoryAndPersistence()
{
    QTemporaryDir directory;
    const auto root = directory.filePath("surface");
    const auto model = directory.filePath("triangle.glb");
    QVERIFY(writeFile(model, triangleGlb()));
    MakerSdkAdapter sdk(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    auto result = sdk.createProject(root);
    QVERIFY2(result.ok, qPrintable(result.message));
    result = sdk.importGltf(result.payload.value("revision").toInteger(), model);
    QVERIFY2(result.ok, qPrintable(result.message));
    qint64 revision = result.payload.value("revision").toInteger();
    auto apply = [&](const QJsonObject &batch) {
        result = sdk.applyCommands(revision, batch);
        if (result.ok) revision = result.payload.value("revision").toInteger();
        return result.ok;
    };
    const auto space = snapshotScene(sdk).value("space3d").toObject();
    const auto definition = space.value("definitions").toArray()[0].toObject().value("id");
    const auto instance = space.value("nodes").toArray()[1].toObject().value("id");
    QJsonObject art{{"id", "surface-art"}, {"kind", "path"}, {"layerId", "layer-default"},
        {"name", "Surface art"}, {"d", "M0 0 L6 0 L6 8 L0 8 Z"}, {"transform", QJsonArray{1,0,0,1,0,0}}};
    auto label = art; label.insert("id", "surface-label");
    QVERIFY2(apply({{"edits", QJsonArray{QJsonObject{{"kind", "addObject"}, {"object", art}},
        QJsonObject{{"kind", "addObject"}, {"object", label}}}}}), qPrintable(result.message));
    const auto originalObjects = snapshotScene(sdk).value("objects");
    const QJsonArray plane{1,0,0,0,0,1,0,0,0,0,1,0,0,-30,20,1};
    QJsonObject binding{{"scope", "definition"}, {"definitionId", definition}, {"surface", "top"},
        {"planeToDefinition", plane}, {"boundsMm", QJsonObject{{"min", QJsonArray{0,0}}, {"max", QJsonArray{10,30}}}},
        {"objectIds", QJsonArray{"surface-art"}}, {"applyToAllInstances", true}};
    auto instanceBinding = binding;
    instanceBinding.remove("definitionId");
    instanceBinding.insert("scope", "instance"); instanceBinding.insert("nodeId", instance);
    instanceBinding.insert("objectIds", QJsonArray{"surface-label"}); instanceBinding.insert("applyToAllInstances", false);
    QVERIFY2(apply({{"edits", QJsonArray{QJsonObject{{"kind", "setSurfaceBinding"}, {"id", "definition-art"}, {"binding", binding}},
        QJsonObject{{"kind", "setSurfaceBinding"}, {"id", "instance-art"}, {"binding", instanceBinding}}}}}), qPrintable(result.message));
    const auto bound = snapshotScene(sdk);
    QCOMPARE(bound.value("space3d").toObject().value("schemaVersion").toInt(), 2);
    QVERIFY2(apply({{"action", "undoRefresh"}}), qPrintable(result.message));
    QCOMPARE(snapshotScene(sdk).value("objects"), originalObjects);
    QVERIFY(snapshotScene(sdk).value("space3d").toObject().value("surfaceBindings").toArray().isEmpty());
    QCOMPARE(snapshotScene(sdk).value("space3d"), QJsonValue(space));
    QVERIFY2(apply({{"action", "undoRefresh"}}), qPrintable(result.message));
    QVERIFY(snapshotScene(sdk).value("objects").toArray().isEmpty());
    QVERIFY2(apply({{"action", "redoRefresh"}}), qPrintable(result.message));
    QCOMPARE(snapshotScene(sdk).value("objects"), originalObjects);
    QVERIFY2(apply({{"action", "redoRefresh"}}), qPrintable(result.message));
    QCOMPARE(snapshotScene(sdk), bound);
    QVERIFY2(apply({{"edits", QJsonArray{QJsonObject{{"kind", "translateObjects"}, {"ids", QJsonArray{"surface-art"}}, {"dxMm", 3}, {"dyMm", 4}}}}}), qPrintable(result.message));
    const auto moved = snapshotScene(sdk);
    QVERIFY2(apply({{"action", "undoRefresh"}}), qPrintable(result.message));
    QCOMPARE(snapshotScene(sdk), bound);
    QVERIFY2(apply({{"action", "redoRefresh"}}), qPrintable(result.message));
    QCOMPARE(snapshotScene(sdk), moved);
    QVERIFY2(apply({{"edits", QJsonArray{QJsonObject{{"kind", "setSurfaceBinding"}, {"id", "definition-art"}, {"binding", QJsonValue::Null}},
        QJsonObject{{"kind", "deleteObjects"}, {"ids", QJsonArray{"surface-art"}}}}}}), qPrintable(result.message));
    const auto removed = snapshotScene(sdk);
    QVERIFY2(apply({{"action", "undoRefresh"}}), qPrintable(result.message));
    QCOMPARE(snapshotScene(sdk), moved);
    QVERIFY2(apply({{"action", "redoRefresh"}}), qPrintable(result.message));
    QCOMPARE(snapshotScene(sdk), removed);
    QVERIFY2(apply({{"action", "undoRefresh"}}), qPrintable(result.message));
    QCOMPARE(snapshotScene(sdk), moved);
    QVERIFY(sdk.saveProject(revision).ok);
    result = sdk.openProject(root);
    QVERIFY2(result.ok, qPrintable(result.message));
    QCOMPARE(snapshotScene(sdk), moved);
    QCOMPARE(sdk.snapshot().payload.value("formatVersion").toInt(), 4);
}

void Scene3dTests::meshSamplingDraftPreviewHistoryAndReopen()
{
    QTemporaryDir dir;
    const auto root = dir.filePath("project"), model = dir.filePath("triangle.glb");
    QVERIFY(writeFile(model, triangleGlb()));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    auto settled = [&] { return !project.busy() && scene.revision() == project.revision(); };
    QVERIFY(project.createProject(root)); QTRY_VERIFY(settled());
    QVERIFY(project.importGltf(model)); QTRY_VERIFY(settled());
    const auto imported = project.space3d();
    QString source;
    for (const auto &value : scene.nodes())
        if (value.toMap().value("kind") == "mesh") { source = value.toMap().value("id").toString(); break; }
    QVERIFY(!source.isEmpty()); scene.selectNode(source); QVERIFY(scene.canSampleMesh());
    const auto importedRevision = project.revision();
    QVERIFY(scene.setMaterialSize(120, 80, 100)); scene.setMargin(2); scene.setTargetSpacing(1.5);
    QCOMPARE(project.revision(), importedRevision);
    QVERIFY(!scene.pointSetupPersistent());
    scene.selectNode({}); scene.selectNode(source);
    QCOMPARE(scene.materialSize(), QVariantList({120.,80.,100.}));
    QCOMPARE(scene.margin(), 2.); QCOMPARE(scene.targetSpacing(), 1.5);
    QVERIFY(scene.generatePointPreview());
    QTRY_VERIFY_WITH_TIMEOUT(scene.previewState() == "ready" || scene.previewState() == "error", 10000);
    QVERIFY2(scene.previewState() == "ready", qPrintable(scene.error()));
    QVERIFY(settled()); QCOMPARE(project.revision(), importedRevision + 1);
    QVERIFY(project.canUndo()); QVERIFY(scene.pointSetupPersistent());
    const auto generated = project.space3d();
    QCOMPARE(generated.value("nodes").toArray().size(), imported.value("nodes").toArray().size() + 1);
    const auto pointId = scene.selectedNodeId();
    QJsonObject provenance;
    for (const auto &value : generated.value("definitions").toArray()) {
        const auto candidate = value.toObject().value("extensions").toObject().value("derivedPointSet").toObject();
        if (!candidate.isEmpty()) provenance = candidate;
    }
    QCOMPARE(provenance.value("sourceNodeId").toString(), source);
    QCOMPARE(provenance.value("targetSpacingMm").toDouble(), 1.5);
    QCOMPARE(scene.pointPlan().value("sourceNodeId").toString(), pointId);
    QCOMPARE(scene.pointPlan().value("sourceRevision").toULongLong(), project.revision());
    scene.returnToPointEditing(); project.undo(); QTRY_VERIFY(settled());
    QCOMPARE(project.space3d(), imported);
    project.redo(); QTRY_VERIFY(settled()); QCOMPARE(project.space3d(), generated);
    QVERIFY(project.saveProject()); QTRY_VERIFY(settled());
    QVERIFY(project.openProject(root)); QTRY_VERIFY(settled()); QCOMPARE(project.space3d(), generated);
    scene.selectNode(source); QVERIFY(scene.canSampleMesh());
    QVERIFY(scene.setMaterialSize(120,80,100)); scene.setMargin(2); scene.setTargetSpacing(2);
    QVERIFY(scene.generatePointPreview());
    QTRY_VERIFY_WITH_TIMEOUT(scene.previewState() == "ready" || scene.previewState() == "error", 10000);
    QVERIFY2(scene.previewState() == "ready", qPrintable(scene.error()));
    QCOMPARE(scene.selectedNodeId(), pointId);
    QCOMPARE(project.space3d().value("nodes").toArray().size(), generated.value("nodes").toArray().size());
    scene.returnToPointEditing(); scene.selectNode(source);
    QVERIFY(scene.setMaterialSize(1,1,1)); scene.setMargin(0);
    const auto beforeFailure = project.space3d(); const auto revision = project.revision();
    QVERIFY(scene.generatePointPreview());
    QTRY_COMPARE_WITH_TIMEOUT(scene.previewState(), QString("error"), 10000);
    QTRY_VERIFY(settled()); QCOMPARE(project.revision(), revision); QCOMPARE(project.space3d(), beforeFailure);
    scene.returnToPointEditing(); QVERIFY(scene.setMaterialSize(120,80,100)); scene.setMargin(2);
    QVERIFY(scene.generatePointPreview()); scene.returnToPointEditing();
    QTRY_VERIFY(settled()); QCOMPARE(scene.previewState(), QString("editing"));
    QVERIFY(project.revision() == revision || project.revision() == revision + 1);
    if (project.revision() == revision + 1) {
        project.undo(); QTRY_VERIFY(settled());
    }
    QCOMPARE(project.space3d(), beforeFailure);
}

void Scene3dTests::geometryOnlyImportRequiresChoiceAndPreservesSource()
{
    QTemporaryDir directory;
    const auto root = directory.filePath("project");
    const auto model = directory.filePath("appearance.glb");
    QJsonObject appearance{{"extensionsUsed", QJsonArray{"KHR_materials_sheen"}},
        {"materials", QJsonArray{QJsonObject{{"extensions", QJsonObject{{"KHR_materials_sheen", QJsonObject{}}}}}}}};
    const auto source = triangleGlb(appearance);
    QVERIFY(writeFile(model, source));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    auto settled = [&] { return !project.busy() && project.sceneRevision() == project.revision() && !scene.loading(); };
    QVERIFY(project.scene3dCapabilities().value("gltfImportModes").toStringList().contains("geometryOnly"));
    QVERIFY(project.createProject(root)); QTRY_VERIFY(settled());
    QVERIFY(project.scene3dCapabilities().value("gltfImportModes").toStringList().contains("geometryOnly"));
    const auto before = project.revision();
    const auto empty = project.space3d();
    QSignalSpy failures(&project, &ProjectSession::commandFailed);
    QVERIFY(project.importGltf(model)); QTRY_VERIFY(settled());
    QCOMPARE(failures.size(), 1);
    QCOMPARE(project.revision(), before);
    QCOMPARE(project.space3d(), empty);
    QVERIFY(project.gltfImportWarnings().isEmpty());
    QVERIFY(!project.importGltf(model, "unknown"));
    QCOMPARE(project.revision(), before);

    QVERIFY(project.importGltf(model, "geometryOnly")); QTRY_VERIFY(settled());
    QVERIFY(project.revision() > before);
    const auto imported = project.space3d();
    QCOMPARE(imported.value("nodes").toArray().size(), 3);
    const auto definition = imported.value("definitions").toArray().first().toObject();
    QCOMPARE(definition.value("extensions").toObject().value("importer").toObject().value("mode").toString(), QString("geometryOnly"));
    const auto warnings = project.gltfImportWarnings();
    QVERIFY(!warnings.isEmpty());
    bool extensionWarning = false;
    for (const auto &value : warnings) {
        const auto warning = value.toMap();
        if (warning.value("code") == "gltf-appearance-extensions-omitted") {
            extensionWarning = true;
            QCOMPARE(warning.value("extensionIds").toStringList(), QStringList{"KHR_materials_sheen"});
        }
    }
    QVERIFY(extensionWarning);
    const auto importedRevision = project.revision();
    QVERIFY(project.importGltf(model, "geometryOnly")); QTRY_VERIFY(settled());
    QCOMPARE(project.revision(), importedRevision);
    QCOMPARE(project.gltfImportWarnings(), warnings);
    QVERIFY(QFile::remove(model));
    project.undo(); QTRY_VERIFY(settled()); QCOMPARE(project.space3d(), empty);
    project.redo(); QTRY_VERIFY(settled()); QCOMPARE(project.space3d(), imported);
    QVERIFY(project.saveProject()); QTRY_VERIFY(settled());
    const auto sourceHash = QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex();
    QFile stored(root + "/assets/" + sourceHash);
    QVERIFY(stored.open(QIODevice::ReadOnly)); QCOMPARE(stored.readAll(), source);
    QVERIFY(project.openProject(root)); QTRY_VERIFY(settled());
    QCOMPARE(project.space3d(), imported);
    QVERIFY(project.gltfImportWarnings().isEmpty());

    appearance.insert("extensionsRequired", QJsonArray{"KHR_materials_sheen"});
    QVERIFY(writeFile(model, triangleGlb(appearance)));
    const auto reopenedRevision = project.revision();
    const auto failureCount = failures.size();
    QVERIFY(project.importGltf(model, "geometryOnly")); QTRY_VERIFY(settled());
    QCOMPARE(failures.size(), failureCount + 1);
    QCOMPARE(project.revision(), reopenedRevision);
    QCOMPARE(project.space3d(), imported);
}

void Scene3dTests::realImportHistoryAndPersistence()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto modelPath = directory.filePath("triangle.glb");
    QVERIFY(writeFile(modelPath, triangleGlb()));
    MakerSdkAdapter adapter(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    QVERIFY2(adapter.available(), qPrintable(adapter.providerName()));
    auto result = adapter.createProject(directory.filePath("project"));
    QVERIFY2(result.ok, qPrintable(result.message));
    auto revision = result.payload.value("revision").toInteger();
    const QJsonObject shape{{"id", "existing-2d"}, {"kind", "path"}, {"layerId", "layer-default"},
        {"name", "Existing rectangle"}, {"d", "M0 0 L12 0 L12 10 L0 10 Z"},
        {"transform", QJsonArray{1, 0, 0, 1, 0, 0}}};
    result = adapter.applyCommands(revision, {{"edits", QJsonArray{QJsonObject{{"kind", "addObject"}, {"object", shape}}}}});
    QVERIFY2(result.ok, qPrintable(result.message));
    revision = result.payload.value("revision").toInteger();
    const auto objects = snapshotScene(adapter).value("objects");
    result = adapter.importGltf(revision, modelPath);
    QVERIFY2(result.ok, qPrintable(result.message));
    QVERIFY(result.payload.value("historyRecorded").toBool());
    revision = result.payload.value("revision").toInteger();
    const auto importedScene = snapshotScene(adapter);
    const auto space = importedScene.value("space3d").toObject();
    QCOMPARE(space.value("definitions").toArray().size(), 1);
    const auto nodes = space.value("nodes").toArray();
    QCOMPARE(nodes.size(), 3);
    const auto definition = space.value("definitions").toArray().first().toObject();
    QByteArray bytes;
    result = adapter.readAsset(revision, definition.value("assetHash").toString(), bytes);
    QVERIFY2(result.ok, qPrintable(result.message));
    QString error;
    const auto mesh = MeshAsset::decode(bytes, error);
    QVERIFY2(mesh, qPrintable(error));
    QVERIFY((mesh->maximum - QVector3D(10, 0, 20)).length() < .001f);
    QVERIFY((mesh->minimum - QVector3D(0, -30, 0)).length() < .001f);
    result = adapter.readAsset(revision - 1, definition.value("assetHash").toString(), bytes);
    QVERIFY(!result.ok);
    QVERIFY(bytes.isEmpty());
    result = adapter.applyCommands(revision, {{"action", "undoRefresh"}});
    QVERIFY2(result.ok, qPrintable(result.message));
    revision = result.payload.value("revision").toInteger();
    QVERIFY(snapshotScene(adapter).value("space3d").toObject().value("nodes").toArray().isEmpty());
    QVERIFY(QFile::remove(modelPath));
    result = adapter.applyCommands(revision, {{"action", "redoRefresh"}});
    QVERIFY2(result.ok, qPrintable(result.message));
    revision = result.payload.value("revision").toInteger();
    QCOMPARE(snapshotScene(adapter), importedScene);
    QVERIFY(!adapter.importGltf(revision - 1, modelPath).ok);
    QVERIFY(writeFile(directory.filePath("invalid.glb"), "invalid"));
    QVERIFY(!adapter.importGltf(revision, directory.filePath("invalid.glb")).ok);
    QCOMPARE(snapshotScene(adapter), importedScene);
    QVERIFY(adapter.saveProject(revision).ok);
    result = adapter.openProject(directory.filePath("project"));
    if (!result.ok) {
        directory.setAutoRemove(false);
        qWarning().noquote() << "Preserved import-save-open reproducer:" << directory.path();
    }
    QVERIFY2(result.ok, qPrintable(result.message));
    revision = result.payload.value("revision").toInteger();

    const auto original = nodes.at(1).toObject();
    auto matrix = original.value("localTransform").toArray();
    matrix[12] = 42;
    result = adapter.applyCommands(revision, {{"edits", QJsonArray{QJsonObject{
        {"kind", "set3dNodeTransform"}, {"id", original.value("id")}, {"localTransform", matrix}}}}});
    QVERIFY2(result.ok, qPrintable(result.message));
    revision = result.payload.value("revision").toInteger();
    QCOMPARE(snapshotScene(adapter).value("objects"), objects);
    const auto edited = snapshotScene(adapter);
    result = adapter.applyCommands(revision, {{"action", "undoRefresh"}});
    QVERIFY2(result.ok, qPrintable(result.message));
    revision = result.payload.value("revision").toInteger();
    QCOMPARE(snapshotScene(adapter), importedScene);
    result = adapter.applyCommands(revision, {{"action", "redoRefresh"}});
    QVERIFY2(result.ok, qPrintable(result.message));
    revision = result.payload.value("revision").toInteger();
    QCOMPARE(snapshotScene(adapter), edited);
    QVERIFY(adapter.saveProject(revision).ok);
    result = adapter.openProject(directory.filePath("project"));
    if (!result.ok) {
        directory.setAutoRemove(false);
        qWarning().noquote() << "Preserved GLB reopen reproducer:" << directory.path();
    }
    QVERIFY2(result.ok, qPrintable(result.message));
    QCOMPARE(snapshotScene(adapter), edited);
}

void Scene3dTests::pointPlanExportKeepsSdkIdentityAndRejectsStaleDialog()
{
    QTemporaryDir directory;
    const auto root = directory.filePath("glass"), other = directory.filePath("other");
    QVERIFY(copyGlass(root)); QVERIFY(copyGlass(other));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && !scene.loading());
    const auto sourceRoot = project.projectRoot();
    const auto destination = directory.filePath("preview.json");
    QVERIFY(!scene.exportPointPlan(destination,sourceRoot,scene.revision(),"missing"));
    QVERIFY(!QFile::exists(destination));
    scene.selectNode(scene.renderNodes()[0].id);
    QVERIFY(scene.generatePointPreview()); QTRY_COMPARE_WITH_TIMEOUT(scene.previewState(),QStringLiteral("ready"),10000);
    const auto plan = QJsonObject::fromVariantMap(scene.pointPlan());
    const auto revision = scene.revision();
    const auto hash = plan.value("planHash").toString();
    const auto dirty = project.dirty();
    QVERIFY(scene.exportPointPlan(destination,sourceRoot,revision,hash));
    QFile exported(destination); QVERIFY(exported.open(QIODevice::ReadOnly));
    QCOMPARE(QJsonDocument::fromJson(exported.readAll()).object(),plan); exported.close();
    QCOMPARE(project.revision(),revision); QCOMPARE(project.dirty(),dirty); QVERIFY(scene.previewLocked());
    QCOMPARE(plan.value("physicalMachine"),QJsonValue(false));
    QVERIFY(plan.value("pointStream").toObject().contains("assetHash"));
    const auto sentinel = directory.filePath("existing.json");
    QVERIFY(writeFile(sentinel,"keep existing file"));
    QVERIFY(!scene.exportPointPlan(sentinel,sourceRoot,revision-1,hash));
    QVERIFY(!scene.exportPointPlan(sentinel,sourceRoot,revision,"sha256:wrong"));
    QVERIFY(!scene.exportPointPlan(sentinel,other,revision,hash));
    QVERIFY(!scene.exportPointPlan(directory.path(),sourceRoot,revision,hash));
    QVERIFY(!scene.error().isEmpty()); QVERIFY(scene.previewLocked());
    scene.returnToPointEditing();
    QVERIFY(!scene.exportPointPlan(sentinel,sourceRoot,revision,hash));
    const auto id = scene.selectedNodeId();
    QVERIFY(scene.setNodePosition(id,scene.revision(),1,0,0)); QTRY_VERIFY(!project.busy());
    QVERIFY(scene.generatePointPreview()); QTRY_COMPARE_WITH_TIMEOUT(scene.previewState(),QStringLiteral("ready"),10000);
    QVERIFY(!scene.exportPointPlan(sentinel,sourceRoot,revision,hash));
    QVERIFY(scene.pointPlan().value("planHash").toString() != hash);
    QVERIFY(project.openProject(other)); QTRY_VERIFY(!project.busy() && !scene.loading());
    QVERIFY(scene.generatePointPreview()); QTRY_COMPARE_WITH_TIMEOUT(scene.previewState(),QStringLiteral("ready"),10000);
    QVERIFY(!scene.exportPointPlan(sentinel,sourceRoot,revision,hash));
    QFile untouched(sentinel); QVERIFY(untouched.open(QIODevice::ReadOnly)); QCOMPARE(untouched.readAll(),QByteArray("keep existing file"));
}

void Scene3dTests::modelRotationPreservesShapeAndCenter()
{
    QTemporaryDir directory;
    const auto root = directory.filePath("glass"), modelPath = directory.filePath("triangle.glb");
    QVERIFY(copyGlass(root)); QVERIFY(writeFile(modelPath,triangleGlb()));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && !scene.loading());
    const auto id = scene.renderNodes()[0].id;
    QVERIFY(project.importGltf(modelPath)); QTRY_VERIFY(!project.busy() && !scene.loading());
    QString parent, mesh;
    for (const auto &node : scene.renderNodes()) {
        if (node.definitionId.isEmpty()) parent = node.id;
        if (node.geometryKind == "mesh") mesh = node.id;
    }
    const QJsonArray parentTransform{0,-0.8,0,0, -0.8,0,0,0, 0,0,0.8,0, 6,7,8,1};
    QVERIFY(scene.setLocalTransform(parent,scene.revision(),parentTransform.toVariantList())); QTRY_VERIFY(!project.busy());
    scene.selectNode(id);
    const QVariantList original{-1.,0.,0.,0., 0.2,1.2,0.,0., 0.1,0.25,0.8,0., 2.123456789012,3.,4.,1.};
    QVERIFY(scene.reparentNode(id,parent,scene.revision(),original)); QTRY_VERIFY(!project.busy());
    const auto before = scene.renderNodes()[0];
    const auto low = before.bounds.value("min").toArray(), high = before.bounds.value("max").toArray();
    const QVector3D center((low[0].toDouble()+high[0].toDouble())/2,
        (low[1].toDouble()+high[1].toDouble())/2,(low[2].toDouble()+high[2].toDouble())/2);
    const auto definitions = project.space3d().value("definitions");
    const auto revision = scene.revision();
    QVERIFY(!scene.setModelRotation(id,revision-1,25,35,-40));
    QVERIFY(!scene.setModelRotation(mesh,revision,25,35,-40));
    QVERIFY(!scene.setModelRotation(id,revision,181,0,0));
    QVERIFY(!scene.setModelRotation(id,revision,0,std::numeric_limits<double>::quiet_NaN(),0));
    QVERIFY(scene.setModelRotation(id,revision,25,35,-40)); QTRY_VERIFY(!project.busy() && scene.revision()==revision+1);
    const auto rotated = scene.selectedTransform();
    const auto angles = scene.selectedModelRotation();
    for (int axis=0;axis<3;++axis) QVERIFY(qAbs(angles[axis].toDouble()-QVariantList{25.,35.,-40.}[axis].toDouble()) < 1e-10);
    // Orthogonal left multiplication preserves every scale/shear inner product.
    for (int a=0;a<3;++a) for (int b=0;b<3;++b) {
        double beforeDot=0,afterDot=0;
        for (int row=0;row<3;++row) {
            beforeDot += original[a*4+row].toDouble()*original[b*4+row].toDouble();
            afterDot += rotated[a*4+row].toDouble()*rotated[b*4+row].toDouble();
        }
        QVERIFY(qAbs(beforeDot-afterDot) < 1e-12);
    }
    QVERIFY((scene.renderNodes()[0].world.map(center)-before.world.map(center)).length() < .0001f);
    QCOMPARE(scene.renderNodes()[0].mirrored,before.mirrored);
    QCOMPARE(project.space3d().value("definitions"),definitions);
    project.undo(); QTRY_VERIFY(!project.busy()); QCOMPARE(scene.selectedTransform(),original);
    project.redo(); QTRY_VERIFY(!project.busy()); QCOMPARE(scene.selectedTransform(),rotated);
    for (const double y : {90.,-90.}) {
        QVERIFY(scene.setModelRotation(id,scene.revision(),30,y,45)); QTRY_VERIFY(!project.busy());
        const auto canonical = scene.selectedModelRotation();
        const auto singularRevision = scene.revision();
        QVERIFY(scene.setModelRotation(id,singularRevision,canonical[0].toDouble(),canonical[1].toDouble(),canonical[2].toDouble()));
        QCOMPARE(scene.revision(),singularRevision); QVERIFY(!project.busy());
    }
    QVERIFY(scene.setModelRotation(id,scene.revision(),25,35,-40)); QTRY_VERIFY(!project.busy());
    QVERIFY(scene.centerSelectedInMaterial(scene.revision())); QTRY_VERIFY(!project.busy());
    QVERIFY(scene.generatePointPreview()); QTRY_COMPARE_WITH_TIMEOUT(scene.previewState(),QStringLiteral("ready"),10000);
    QVERIFY(!scene.setModelRotation(id,scene.revision(),0,0,0));
    scene.returnToPointEditing();
    const auto saved = scene.selectedTransform();
    const auto savedAngles = scene.selectedModelRotation();
    QVERIFY(project.saveProject()); QTRY_VERIFY(!project.busy());
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && !scene.loading());
    scene.selectNode(id); QCOMPARE(scene.selectedTransform(),saved); QCOMPARE(scene.selectedModelRotation(),savedAngles);
    scene.selectNode(mesh); QVERIFY(scene.selectedModelRotation().size()==3);
    QVERIFY(scene.setModelRotation(mesh,scene.revision(),0,0,90)); QTRY_VERIFY(!project.busy());
    QVERIFY(qAbs(scene.selectedModelRotation()[2].toDouble()-90) < 1e-10);
    scene.selectNode(parent); QVERIFY(scene.selectedModelRotation().isEmpty());
}

void Scene3dTests::modelWidthScalesAroundCenterAndPreservesAsset()
{
    QTemporaryDir directory;
    const auto root = directory.filePath("glass"), modelPath = directory.filePath("triangle.glb");
    QVERIFY(copyGlass(root)); QVERIFY(writeFile(modelPath,triangleGlb()));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && !scene.loading());
    const auto id = scene.renderNodes()[0].id;
    QVERIFY(project.importGltf(modelPath)); QTRY_VERIFY(!project.busy() && !scene.loading());
    QString parent, mesh;
    for (const auto &node : scene.renderNodes()) {
        if (node.definitionId.isEmpty()) parent = node.id;
        if (node.geometryKind == "mesh") mesh = node.id;
    }
    const QJsonArray parentTransform{0,-0.5,0,0, -0.75,0,0,0, 0,0,0.8,0, 5,6,7,1};
    QVERIFY(scene.setLocalTransform(parent,scene.revision(),parentTransform.toVariantList())); QTRY_VERIFY(!project.busy());
    scene.selectNode(id);
    auto transform = scene.selectedTransform(); transform[4] = 0.2; transform[12] = 2.123456789012;
    QVERIFY(scene.reparentNode(id,parent,scene.revision(),transform)); QTRY_VERIFY(!project.busy());
    const auto before = scene.renderNodes()[0];
    const auto asset = scene.points(before.assetHash);
    const auto definitions = project.space3d().value("definitions");
    const auto low = before.bounds.value("min").toArray(), high = before.bounds.value("max").toArray();
    const QVector3D center((low[0].toDouble()+high[0].toDouble())/2,
        (low[1].toDouble()+high[1].toDouble())/2,(low[2].toDouble()+high[2].toDouble())/2);
    const auto originalSize = scene.selectedModelSize();
    QCOMPARE(originalSize.size(),3);
    for (int axis=0;axis<3;++axis) {
        QVector3D direction; direction[axis] = high[axis].toDouble()-low[axis].toDouble();
        QVERIFY(qAbs(originalSize[axis].toDouble()-before.world.mapVector(direction).length()) < .0001);
    }
    const auto revision = scene.revision();
    QVERIFY(!scene.setModelWidth(id,revision-1,10)); QVERIFY(!scene.setModelWidth(mesh,revision,10));
    for (const double width : {0.,-1.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()})
        QVERIFY(!scene.setModelWidth(id,revision,width));
    const auto target = originalSize[0].toDouble()/2;
    QVERIFY(scene.setModelWidth(id,revision,target)); QTRY_VERIFY(!project.busy() && scene.revision()==revision+1);
    const auto resized = scene.selectedTransform();
    const auto size = scene.selectedModelSize();
    for (int axis=0;axis<3;++axis) QVERIFY(qAbs(size[axis].toDouble()-originalSize[axis].toDouble()/2) < 1e-10);
    for (int column=0;column<3;++column)
        for (int row=0;row<3;++row) QCOMPARE(resized[column*4+row].toDouble(),transform[column*4+row].toDouble()/2);
    QVERIFY((scene.renderNodes()[0].world.map(center)-before.world.map(center)).length() < .0001f);
    QCOMPARE(scene.points(before.assetHash).get(),asset.get()); QCOMPARE(project.space3d().value("definitions"),definitions);
    QVERIFY(scene.renderNodes()[0].mirrored == before.mirrored);
    const auto sizedRevision = scene.revision();
    QVERIFY(scene.setModelWidth(id,sizedRevision,target)); QCOMPARE(scene.revision(),sizedRevision); QVERIFY(!project.busy());
    project.undo(); QTRY_VERIFY(!project.busy()); QCOMPARE(scene.selectedTransform(),transform);
    project.redo(); QTRY_VERIFY(!project.busy()); QCOMPARE(scene.selectedTransform(),resized);
    QVERIFY(scene.centerSelectedInMaterial(scene.revision())); QTRY_VERIFY(!project.busy());
    QVERIFY(scene.generatePointPreview()); QTRY_COMPARE_WITH_TIMEOUT(scene.previewState(),QStringLiteral("ready"),10000);
    QVERIFY(!scene.setModelWidth(id,scene.revision(),target/2));
    scene.returnToPointEditing();
    QVERIFY(project.saveProject()); QTRY_VERIFY(!project.busy());
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && !scene.loading());
    scene.selectNode(id); QCOMPARE(scene.selectedModelSize(),size);
    scene.selectNode(mesh); QVERIFY(scene.selectedModelSize().size()==3);
    const auto meshWidth = scene.selectedModelSize()[0].toDouble();
    QVERIFY(scene.setModelWidth(mesh,scene.revision(),meshWidth/2)); QTRY_VERIFY(!project.busy());
    QVERIFY(qAbs(scene.selectedModelSize()[0].toDouble()-meshWidth/2) < 1e-10);
    scene.selectNode(parent); QVERIFY(scene.selectedModelSize().isEmpty());
}

void Scene3dTests::centerPointModelUsesMaterialAndPreservesTransform()
{
    QTemporaryDir directory;
    const auto root = directory.filePath("glass");
    QVERIFY(copyGlass(root));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && !scene.loading());
    const auto id = scene.renderNodes()[0].id;
    QVERIFY(!scene.centerSelectedInMaterial(scene.revision()));
    scene.selectNode(id);
    const QJsonObject material{{"min",QJsonArray{11,-19,-10}}, {"max",QJsonArray{71,21,70}}};
    QVERIFY(project.applyCommand("setPointEngravingSetup", {{"id","glass-volume-a"},{"setup",QJsonObject{
        {"nodeId",id},{"materialBoundsMm",material},{"marginMm",1}}}})); QTRY_VERIFY(!project.busy());
    const auto modelPath = directory.filePath("triangle.glb");
    QVERIFY(writeFile(modelPath,triangleGlb()));
    QVERIFY(project.importGltf(modelPath)); QTRY_VERIFY(!project.busy() && !scene.loading());
    QString parent;
    for (const auto &candidate : scene.renderNodes()) if (candidate.definitionId.isEmpty()) parent = candidate.id;
    QVERIFY(!parent.isEmpty());
    const QJsonArray parentTransform{0,-1,0,0, -1,0,0,0, 0,0,1,0, 5,6,7,1};
    QVERIFY(scene.setLocalTransform(parent,scene.revision(),parentTransform.toVariantList())); QTRY_VERIFY(!project.busy());
    auto transform = scene.selectedTransform();
    transform[0] = 0; transform[1] = -0.75; transform[4] = -0.75; transform[5] = 0; transform[10] = 0.75;
    transform[12] = 100.123456789012; transform[13] = -70.123456789012; transform[14] = -20.25;
    QVERIFY(scene.reparentNode(id,parent,scene.revision(),transform)); QTRY_VERIFY(!project.busy());
    const auto revision = scene.revision();
    QVERIFY(!scene.centerSelectedInMaterial(revision-1));
    QVERIFY(scene.centerSelectedInMaterial(revision)); QTRY_VERIFY(!project.busy() && scene.revision()==revision+1);
    const auto centered = scene.selectedTransform();
    for (int i=0;i<12;++i) QCOMPARE(centered[i],transform[i]);
    const auto node = scene.renderNodes()[0];
    const auto low = node.bounds.value("min").toArray(), high = node.bounds.value("max").toArray();
    const QVector3D center((low[0].toDouble()+high[0].toDouble())/2,
        (low[1].toDouble()+high[1].toDouble())/2,(low[2].toDouble()+high[2].toDouble())/2);
    QVERIFY((node.world.map(center)-QVector3D(41,1,30)).length() < .0001f);
    QCOMPARE(scene.materialBounds(),material.toVariantMap());
    const auto centeredRevision = scene.revision();
    QVERIFY(scene.centerSelectedInMaterial(centeredRevision));
    QCOMPARE(scene.revision(),centeredRevision); QVERIFY(!project.busy());
    const auto centerPosition = scene.selectedModelCenter();
    QCOMPARE(centerPosition.size(),3);
    QVERIFY(qAbs(centerPosition[0].toDouble()) < 1e-12 && qAbs(centerPosition[1].toDouble()) < 1e-12);
    QVERIFY(qAbs(centerPosition[2].toDouble()-40) < 1e-12);
    QVERIFY(!scene.setModelCenter(id,centeredRevision-1,3,-4,42.5));
    QVERIFY(!scene.setModelCenter(parent,centeredRevision,3,-4,42.5));
    QVERIFY(!scene.setModelCenter(id,centeredRevision,0,0,std::numeric_limits<double>::infinity()));
    QVERIFY(scene.setModelCenter(id,centeredRevision,3,-4,42.5)); QTRY_VERIFY(!project.busy());
    const auto positioned = scene.renderNodes()[0];
    QVERIFY((positioned.world.map(center)-QVector3D(44,-3,32.5)).length() < .0001f);
    for (int i=0;i<12;++i) QCOMPARE(scene.selectedTransform()[i],centered[i]);
    const auto positionedRevision = scene.revision();
    QVERIFY(scene.setModelCenter(id,positionedRevision,3,-4,42.5)); QCOMPARE(scene.revision(),positionedRevision); QVERIFY(!project.busy());
    project.undo(); QTRY_VERIFY(!project.busy()); QCOMPARE(scene.selectedTransform(),centered);
    project.undo(); QTRY_VERIFY(!project.busy()); QCOMPARE(scene.selectedTransform(),transform);
    project.redo(); QTRY_VERIFY(!project.busy()); QCOMPARE(scene.selectedTransform(),centered);
    QVERIFY(scene.generatePointPreview());
    QTRY_COMPARE_WITH_TIMEOUT(scene.previewState(),QStringLiteral("ready"),10000);
    QVERIFY(!scene.centerSelectedInMaterial(scene.revision()));
    scene.returnToPointEditing();
    QVERIFY(project.saveProject()); QTRY_VERIFY(!project.busy());
    QVERIFY(project.openProject(root)); QTRY_VERIFY(!project.busy() && !scene.loading());
    scene.selectNode(id); QCOMPARE(scene.selectedTransform(),centered);
}

void Scene3dTests::cameraPlanarDragFollowsViewAndZoom()
{
    using cavo::scene3d::SceneCamera;
    SceneCamera camera;
    const QSize viewport(800,600);
    camera.fit({-30,-20,0},{30,20,80},viewport);
    camera.top();
    const auto displacement = camera.planarDrag({40,20},viewport);
    QVERIFY(displacement.x() > 0 && displacement.y() < 0);
    const auto projection = camera.projection(viewport) * camera.view();
    const auto start = (projection * QVector4D(camera.center(),1)).toVector3DAffine();
    const auto end = (projection * QVector4D(camera.center()+QVector3D(displacement.x(),displacement.y(),0),1)).toVector3DAffine();
    QVERIFY(qAbs((end.x()-start.x())*400-40) < .001);
    QVERIFY(qAbs((start.y()-end.y())*300-20) < .001);
    camera.zoom(2);
    QVERIFY(camera.planarDrag({40,20},viewport).manhattanLength() < displacement.manhattanLength());
    camera.front();
    const auto front = camera.planarDrag({0,20},viewport);
    QCOMPARE(front, QPointF{});
    const auto frontHorizontal = camera.planarDrag({40,0},viewport);
    QVERIFY(frontHorizontal.x() > 0 && qAbs(frontHorizontal.y()) < .001);
    for (const float direction : {-1.f, 1.f}) {
        camera.front(); camera.orbit(0, direction * 2.8f);
        QCOMPARE(camera.planarDrag({0,20},viewport), QPointF{});
        camera.orbit(0, direction * .0655f);
        const auto beforeCutoff = camera.planarDrag({0,20},viewport);
        camera.orbit(0, direction * .001f);
        QVERIFY((camera.planarDrag({0,20},viewport) - beforeCutoff).manhattanLength() < .001);
        camera.front(); camera.orbit(0, direction * 5.739f);
        const auto beforeFull = camera.planarDrag({0,20},viewport);
        camera.orbit(0, direction * .001f);
        QVERIFY((camera.planarDrag({0,20},viewport) - beforeFull).manhattanLength() < .02);
    }
    camera.isometric();
    const auto iso = camera.planarDrag({40,0},viewport);
    QVERIFY(iso.x() > 0 && iso.y() > 0);
    const auto isoDrag = camera.planarDrag({40,20},viewport);
    const auto isoProjection = camera.projection(viewport) * camera.view();
    const auto isoStart = (isoProjection * QVector4D(camera.center(),1)).toVector3DAffine();
    const auto isoEnd = (isoProjection * QVector4D(camera.center()+QVector3D(isoDrag.x(),isoDrag.y(),0),1)).toVector3DAffine();
    QVERIFY(qAbs((isoEnd.x()-isoStart.x())*400-40) < .001);
    QVERIFY(qAbs((isoStart.y()-isoEnd.y())*300-20) < .001);
    QCOMPARE(camera.planarDrag({40,20},{}), QPointF{});
}

void Scene3dTests::nodeMoveUsesAuthorHierarchyAndOneTransaction()
{
    QTemporaryDir directory;
    const auto modelPath = directory.filePath("triangle.glb");
    QVERIFY(writeFile(modelPath, triangleGlb()));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    const auto firstRoot = directory.filePath("project");
    QVERIFY(project.createProject(firstRoot)); QTRY_VERIFY(!project.busy());
    QVERIFY(project.importGltf(modelPath));
    QTRY_VERIFY(!project.busy() && !scene.loading() && scene.renderNodes().size() == 3);
    const auto nodes = scene.renderNodes();
    const auto root = nodes[0].id, child = nodes[1].id, parent = nodes[2].id;
    const QJsonArray rootTransform{0,-3,0,0, -2,0,0,0, 0,0,4,0, 1.123456789012,2,3,1};
    const QJsonArray parentTransform{1,0,0,0, 0,0,1,0, 0,-1,0,0, 30,0,0,1};
    auto childTransform = project.space3d().value("nodes").toArray()[1].toObject().value("localTransform").toArray();
    childTransform[12] = 0.123456789012345;
    QVERIFY(scene.setLocalTransform(root,scene.revision(),rootTransform.toVariantList())); QTRY_VERIFY(!project.busy());
    QVERIFY(scene.setLocalTransform(parent,scene.revision(),parentTransform.toVariantList())); QTRY_VERIFY(!project.busy());
    QVERIFY(scene.reparentNode(child,parent,scene.revision(),childTransform.toVariantList())); QTRY_VERIFY(!project.busy());
    scene.selectNode(child);
    const auto before = scene.renderNodes();
    const auto author = project.space3d();
    const auto revision = project.revision();
    QVERIFY(!scene.beginNodeMove(root)); // Assembly groups are not movable model targets.
    QVERIFY(scene.beginNodeMove(child));
    for (int i = 1; i <= 6; ++i) QVERIFY(scene.previewNodeMove({double(i),double(-2*i)}));
    QVERIFY(!scene.previewNodeMove({std::numeric_limits<double>::infinity(),0}));
    QCOMPARE(project.revision(),revision);
    QCOMPARE(project.space3d(),author);
    QCOMPARE(scene.selectedTransform(),childTransform.toVariantList());
    const auto preview = scene.renderNodes();
    QVERIFY((preview[1].world.column(3).toVector3D()-before[1].world.column(3).toVector3D()-QVector3D(6,-12,0)).length() < .001f);
    QCOMPARE(preview[0].world,before[0].world);
    QCOMPARE(preview[2].world,before[2].world);
    QVERIFY(scene.commitNodeMove());
    QTRY_VERIFY(!project.busy() && scene.revision() == revision+1);
    QVERIFY(!scene.movingNode());
    const auto positioned = scene.selectedTransform();
    for (int i = 0; i < 12; ++i) QCOMPARE(positioned[i],childTransform[i].toVariant());
    QCOMPARE(positioned[12].toDouble(),childTransform[12].toDouble()+4);
    QCOMPARE(positioned[13].toDouble(),childTransform[13].toDouble());
    QCOMPARE(positioned[14].toDouble(),childTransform[14].toDouble()+3);
    QVERIFY((scene.renderNodes()[1].world.column(3).toVector3D()-before[1].world.column(3).toVector3D()-QVector3D(6,-12,0)).length() < .001f);
    project.undo(); QTRY_VERIFY(!project.busy());
    QCOMPARE(scene.selectedTransform(),childTransform.toVariantList());
    project.redo(); QTRY_VERIFY(!project.busy());
    QCOMPARE(scene.selectedTransform(),positioned);
    QVERIFY(scene.beginNodeMove(parent));
    QVERIFY(scene.previewNodeMove({2,3}));
    const auto movedFamily = scene.renderNodes();
    scene.cancelNodeMove();
    const auto family = scene.renderNodes();
    for (const int index : {1,2})
        QVERIFY((movedFamily[index].world.column(3).toVector3D()-family[index].world.column(3).toVector3D()-QVector3D(2,3,0)).length() < .001f);
    QVERIFY(!scene.commitNodeMove());
    QVERIFY(scene.beginNodeMove(child)); QVERIFY(scene.previewNodeMove({4,5}));
    scene.selectNode(parent);
    QVERIFY(!scene.movingNode() && !scene.commitNodeMove());
    QVERIFY(scene.beginNodeMove(child)); QVERIFY(scene.previewNodeMove({4,5}));
    QVERIFY(project.renameProject("Concurrent edit"));
    QTRY_VERIFY(!project.busy());
    QVERIFY(!scene.movingNode() && !scene.commitNodeMove());
    QCOMPARE(scene.selectedTransform(),positioned);
    QVERIFY(project.saveProject()); QTRY_VERIFY(!project.busy());
    QVERIFY(scene.beginNodeMove(child)); QVERIFY(scene.previewNodeMove({40,50}));
    QVERIFY(project.createProject(directory.filePath("other"))); QTRY_VERIFY(!project.busy());
    QVERIFY(!scene.movingNode() && !scene.commitNodeMove());
    QVERIFY(project.openProject(firstRoot)); QTRY_VERIFY(!project.busy() && !scene.loading());
    scene.selectNode(child); QCOMPARE(scene.selectedTransform(),positioned);
}

void Scene3dTests::sessionSharesGeometryAndPreservesWorldOnReparent()
{
    QTemporaryDir directory;
    const auto modelPath = directory.filePath("triangle.glb");
    QVERIFY(writeFile(modelPath, triangleGlb()));
    ProjectSession project(std::make_unique<MakerSdkAdapter>(QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    Scene3dSession scene(&project);
    QVERIFY(project.createProject(directory.filePath("project")));
    QTRY_VERIFY(!project.busy());
    QVERIFY(project.scene3dCapabilities().value("gltfImport").toBool());
    QVERIFY(project.renameProject(QStringLiteral("3D test")));
    QTRY_VERIFY(!project.busy());
    QVERIFY(project.canUndo());
    QVERIFY(project.importGltf(modelPath));
    QTRY_VERIFY(!project.busy() && scene.renderNodes().size() == 3 && !scene.loading());
    QVERIFY2(scene.error().isEmpty(), qPrintable(scene.error()));
    QVERIFY(project.canUndo());
    const auto nodes = scene.renderNodes();
    QCOMPARE(nodes[1].assetHash, nodes[2].assetHash);
    QVERIFY(scene.mesh(nodes[1].assetHash));
    QCOMPARE(scene.mesh(nodes[1].assetHash).get(), scene.mesh(nodes[2].assetHash).get());
    QVERIFY(nodes[1].mirrored);
    QVERIFY(!nodes[2].mirrored);
    QVERIFY((nodes[0].world.map(QVector3D()) - QVector3D(1, -3, 2)).length() < .001f);
    scene.selectNode(nodes[1].id);
    const auto world = nodes[1].world;
    const auto before = project.revision();
    const auto rawNodes = project.space3d().value("nodes").toArray();
    auto rootMatrix = rawNodes[1].toObject().value("localTransform").toArray();
    const auto parentMatrix = rawNodes[0].toObject().value("localTransform").toArray();
    for (int i = 12; i < 15; ++i) rootMatrix[i] = parentMatrix[i];
    QVERIFY(!scene.reparentNode(nodes[0].id, nodes[1].id, before, rootMatrix.toVariantList()));
    QVERIFY(!scene.reparentNode(nodes[1].id, {}, before - 1, rootMatrix.toVariantList()));
    QVERIFY(scene.reparentNode(nodes[1].id, {}, before, rootMatrix.toVariantList()));
    QTRY_VERIFY(!project.busy() && scene.revision() > before);
    QCOMPARE(project.space3d().value("nodes").toArray()[1].toObject().value("localTransform").toArray(), rootMatrix);
    QCOMPARE(scene.selectedNodeId(), nodes[1].id);
    QCOMPARE(scene.renderNodes()[1].world, world);
    QVERIFY(scene.renderNodes()[1].parentId.isEmpty());
    QVERIFY(project.canUndo());
    project.undo();
    QTRY_VERIFY(!project.busy() && scene.renderNodes()[1].parentId == nodes[0].id);
    QCOMPARE(scene.renderNodes()[1].world, world);
    project.redo();
    QTRY_VERIFY(!project.busy() && scene.renderNodes()[1].parentId.isEmpty());
    QCOMPARE(scene.renderNodes()[1].world, world);
    scene.selectNode(nodes[1].id);
    auto author = scene.selectedTransform();
    QVERIFY(scene.setNodePosition(nodes[1].id, scene.revision(), 12.345678901234, -7.25, 3.5));
    QTRY_VERIFY(!project.busy());
    const auto positioned = scene.selectedTransform();
    for (int i = 0; i < 12; ++i) QCOMPARE(positioned[i], author[i]);
    QCOMPARE(positioned[12].toDouble(), 12.345678901234);
    QCOMPARE(positioned[13].toDouble(), -7.25);
    const auto unchangedRevision = scene.revision();
    QVERIFY(scene.setNodePosition(nodes[1].id, unchangedRevision, 12.345678901234, -7.25, 3.5));
    QCOMPARE(project.revision(), unchangedRevision);
    QVERIFY(!project.busy());
    QVERIFY(!scene.setNodePosition(nodes[1].id, unchangedRevision, std::numeric_limits<double>::infinity(), 0, 0));
    const auto rows = scene.nodes();
    QCOMPARE(rows[0].toMap().value("depth").toInt(), 0);
    for (const auto &row : rows)
        if (row.toMap().value("id").toString() == nodes[2].id)
            QCOMPARE(row.toMap().value("depth").toInt(), 1);
    QVERIFY(!scene.setNodePosition(nodes[1].id, scene.revision()-1, 0,0,0));
    project.undo(); QTRY_VERIFY(!project.busy());
    QCOMPARE(scene.selectedTransform(), author);
    const auto imported = project.space3d();
    QSignalSpy failures(&project, &ProjectSession::commandFailed);
    QVERIFY(project.importGltf(directory.filePath("missing.glb")));
    QTRY_VERIFY(!project.busy());
    QCOMPARE(failures.size(), 1);
    QCOMPARE(project.space3d(), imported);
    QVERIFY(project.canUndo());
    QVERIFY(project.saveProject());
    QTRY_VERIFY(!project.busy());
    QVERIFY(project.openProject(directory.filePath("project")));
    QTRY_VERIFY(!project.busy() && scene.renderNodes().size() == 3 && !scene.loading());
    QVERIFY2(failures.size() == 1, qPrintable(failures.last().at(1).toString()));
    QVERIFY(scene.selectedNodeId().isEmpty());
    QCOMPARE(project.space3d(), imported);
}

#ifdef CAVO_TEST_METAL_SURFACE
int main(int argc, char **argv)
{
    qputenv("QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM","1");
    QGuiApplication app(argc,argv);
    Scene3dTests tests;
    return QTest::qExec(&tests,argc,argv);
}
#else
QTEST_GUILESS_MAIN(Scene3dTests)
#endif
#include "scene3d_tests.moc"
