#include "app/project/geometry_asset.h"
#include "app/project/maker_sdk_adapter.h"
#include "app/project/project_session.h"
#include "app/scene3d/scene3d_session.h"
#include "app/scene3d/scene_camera.h"
#include "app/scene3d/scene_picking.h"

#include <QDataStream>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <limits>

using namespace cavo::project;
using cavo::scene3d::Scene3dSession;

namespace {

QByteArray triangleGlb()
{
    QByteArray binary;
    QDataStream data(&binary, QIODevice::WriteOnly);
    data.setByteOrder(QDataStream::LittleEndian);
    data.setFloatingPointPrecision(QDataStream::SinglePrecision);
    for (const float value : {0.f, 0.f, 0.f, .01f, 0.f, 0.f, 0.f, .02f, .03f}) data << value;
    data << quint16(0) << quint16(1) << quint16(2) << quint16(0);
    QByteArray json = R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":44}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36,"target":34962},{"buffer":0,"byteOffset":36,"byteLength":6,"target":34963}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],"meshes":[{"name":"Triangle","primitives":[{"attributes":{"POSITION":0},"indices":1,"mode":4}]}],"nodes":[{"name":"Assembly","children":[1,2],"translation":[0.001,0.002,0.003]},{"name":"Mirrored","mesh":0,"scale":[-1,1,1]},{"name":"Second instance","mesh":0,"translation":[0.03,0,0]}],"scenes":[{"nodes":[0]}],"scene":0})";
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

} // namespace

class Scene3dTests final : public QObject {
    Q_OBJECT
private slots:
    void meshDecoderRejectsInvalidData();
    void frameOwnershipBlocksReuse();
    void pickingResolvesNearestMirroredInstance();
    void cameraFitsBothViewportOrientations();
    void realImportHistoryAndPersistence();
    void sessionSharesGeometryAndPreservesWorldOnReparent();
};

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
    QVERIFY(result.payload.value("historyReset").toBool());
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
    QVERIFY(!adapter.applyCommands(revision, {{"action", "undoRefresh"}}).ok);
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
    QVERIFY(!project.canUndo());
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

QTEST_GUILESS_MAIN(Scene3dTests)
#include "scene3d_tests.moc"
