#include "app/shell/app_controller.h"
#include "app/project/maker_sdk_adapter.h"
#include "app/agent/agent_tool_manifest.h"
#include "app/canvas/artwork_render.h"

#include <QDirIterator>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

using cavo::shell::AppController;

namespace {
bool copyExample(const QString &name, const QString &target)
{
    const QString source = QStringLiteral(CAVO_DEFAULT_EXAMPLES_ROOT) + "/" + name;
    QDirIterator files(source, QDir::Files, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const auto path = files.next(), dest = target + "/" + QDir(source).relativeFilePath(path);
        if (!QDir().mkpath(QFileInfo(dest).absolutePath()) || !QFile::copy(path, dest)) return false;
    }
    return QFile::exists(target + "/scene.json");
}

class ScenarioProvider final : public QTcpServer {
public:
    QList<QJsonObject> requests;
    int summaryRequests = 0;
    std::function<int(int, const QJsonObject &)> statusForRequest;
    int toolCount = 0;
    std::function<QJsonObject(int)> script;
    std::function<QJsonObject(int)> response;
    bool streamFinal = false;
    ScenarioProvider()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (hasPendingConnections()) {
                auto *socket = nextPendingConnection();
                auto bytes = std::make_shared<QByteArray>();
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket, bytes] {
                    bytes->append(socket->readAll());
                    const auto split = bytes->indexOf("\r\n\r\n");
                    if (split < 0 || socket->property("answered").toBool()) return;
                    int length = 0;
                    for (const auto &line : bytes->left(split).split('\n'))
                        if (line.toLower().startsWith("content-length:")) length = line.mid(15).trimmed().toInt();
                    if (bytes->size() < split + 4 + length) return;
                    socket->setProperty("answered", true);
                    const auto request = QJsonDocument::fromJson(bytes->mid(split + 4, length)).object();
                    const bool summary = request.value("stream") == false && !request.contains("tools");
                    const auto index = requests.size();
                    if (!summary) requests.append(request); else ++summaryRequests;
                    const auto status = summary ? 503 : statusForRequest ? statusForRequest(index, request) : 200;
                    if (status != 200) {
                        const QByteArray body = R"({"error":{"code":"no_available_channel","message":"private-fixture-provider-body"}})";
                        socket->write("HTTP/1.1 " + QByteArray::number(status) + " Response\r\nContent-Type: application/json\r\nContent-Length: "
                            + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                        socket->disconnectFromHost();
                        return;
                    }
                    QJsonObject delta;
                    if (response) delta = response(index);
                    else if (index < toolCount) {
                        const auto call = script(index);
                        delta.insert("tool_calls", QJsonArray{QJsonObject{{"index", 0}, {"id", "scenario-" + QString::number(index)},
                            {"type", "function"}, {"function", QJsonObject{{"name", call.value("name")},
                            {"arguments", QString::fromUtf8(QJsonDocument(call.value("arguments").toObject()).toJson(QJsonDocument::Compact))}}}}});
                    } else delta.insert("content", "Authoritative scenario completed");
                    const bool tool = delta.contains("tool_calls");
                    const auto frame = QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{{"index", 0},
                        {"delta", delta}, {"finish_reason", tool ? QJsonValue("tool_calls")
                            : streamFinal ? QJsonValue(QJsonValue::Null) : QJsonValue("stop")}}}}}).toJson(QJsonDocument::Compact);
                    const auto body = "data: " + frame + "\n\n";
                    const QByteArray tail = streamFinal && !tool
                        ? QByteArray("data: {\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"stop\"}]}\n\ndata: [DONE]\n\n")
                        : QByteArray("data: [DONE]\n\n");
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nContent-Length: "
                        + QByteArray::number(body.size() + tail.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    const auto finish = [socket, tail] { socket->write(tail); socket->disconnectFromHost(); };
                    if (streamFinal && !tool) QTimer::singleShot(350, socket, finish);
                    else finish();
                });
            }
        });
    }
    QString endpoint() const { return QString("http://127.0.0.1:%1/v1").arg(serverPort()); }
};

QJsonObject call(const QString &name, const QJsonObject &args = {})
{
    return {{"name", name}, {"arguments", args}};
}

QJsonObject generatedInk(bool blue = false)
{
    return {{"boundsMm", QJsonArray{40,50,20,10}}, {"dpi", 254}, {"strokes", QJsonArray{
        QJsonObject{{"points", QJsonArray{QJsonArray{42,55,1}, QJsonArray{58,55,1}}},
            {"widthMm", 1}, {"rgba16", blue ? QJsonArray{0,0,65535,65535} : QJsonArray{0,0,0,65535}}, {"eraser", false}}}}};
}
QJsonObject inkObject(AppController &app)
{
    for (const auto &value : app.project()->sceneObjects()) {
        auto object = QJsonObject::fromVariantMap(value.toMap());
        object.remove("assetSource");
        if (object.value("extensions").toObject().contains("cavoInkDrawing")) return object;
    }
    return {};
}
QJsonObject inkLink(const QJsonObject &object)
{
    return object.value("extensions").toObject().value("cavoInkDrawing").toObject();
}
} // namespace

class AgentScenarioTests : public QObject {
    Q_OBJECT
private slots:
    void realCoreAutoSwitchAfterWriteWithoutReplay()
    {
        ScenarioProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir; AppController app;
        QVERIFY(app.agentSettings()->saveSelection(provider.endpoint(), "route-a", "private-fixture-key", false, true));
        QVERIFY(app.agentSettings()->setModelCandidate("route-b", 90, {"chat", "tools"}));
        QVERIFY(app.createProject("Auto side effect", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        const auto initialRevision = app.project()->revision();
        quint64 writtenRevision = 0; QVariantList writtenObjects;
        provider.toolCount = 1;
        provider.script = [&](int) { return call("mako__project__apply", {{"expected_revision", qint64(initialRevision)}, {"text", "AUTO CHECK"}}); };
        provider.statusForRequest = [&](int index, const QJsonObject &) {
            if (index == 1) { writtenRevision = app.project()->revision(); writtenObjects = app.project()->sceneObjects(); return 503; }
            return 200;
        };
        QSignalSpy dispatched(app.agent(), &cavo::agent::AgentSession::hostToolRequested);
        QSignalSpy completed(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(app.agent()->submit("Add the supplied text once, then report."));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 20000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(provider.requests.size(), 3);
        QCOMPARE(provider.requests[0].value("model"), "route-a");
        QCOMPARE(provider.requests[1].value("model"), "route-a");
        QCOMPARE(provider.requests[2].value("model"), "route-b");
        QCOMPARE(dispatched.size(), 1); QCOMPARE(completed.size(), 1);
        QVERIFY(completed.first()[1].toJsonObject().value("ok").toBool());
        // The existing text action imports its font asset, then creates one object.
        QCOMPARE(writtenRevision, initialRevision + 2); QCOMPARE(writtenObjects.size(), 1);
        QCOMPARE(app.project()->revision(), writtenRevision); QCOMPARE(app.project()->sceneObjects(), writtenObjects);
        QCOMPARE(app.agent()->actualModel(), "route-b");
        QVERIFY(app.agent()->modelNotice().contains("route-b"));
        int goals = 0;
        for (const auto &value : provider.requests.last().value("messages").toArray()) {
            const auto message = value.toObject();
            if (message.value("role") == "user" && message.value("content").toString().contains("Add the supplied text once")) ++goals;
        }
        QCOMPARE(goals, 1);
        qInfo() << "AUTO_SIDE_EFFECT" << "revision" << initialRevision << writtenRevision << "objects" << writtenObjects.size()
            << "dispatched" << dispatched.size() << "completed" << completed.size() << "requests" << provider.requests.size();
    }

    void realCoreAutoContinuationRetainsLatestSuccessfulText()
    {
        ScenarioProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir; AppController app;
        QVERIFY(app.agentSettings()->saveSelection(provider.endpoint(), "route-a", "private-fixture-key", false, true));
        QVERIFY(app.agentSettings()->setModelCandidate("route-b", 90, {"chat", "tools"}));
        QVERIFY(app.createProject("Auto continuation", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        QString objectId;
        provider.toolCount = 1;
        provider.script = [&](int index) {
            QJsonObject args{{"expected_revision", qint64(app.project()->revision())}, {"text", index == 0 ? "AUTO DEMO" : "MAKER DEMO"}};
            if (index != 0) args.insert("object_id", objectId);
            return call("mako__project__apply", args);
        };
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(app.agent()->submit(QStringLiteral("在当前二维工程添加文字 AUTO DEMO。")));
        QTRY_COMPARE_WITH_TIMEOUT(app.agent()->state(), "ready", 15000);
        QCOMPARE(results.size(), 1); QCOMPARE(provider.requests.size(), 2);
        objectId = app.project()->sceneObjects().first().toMap().value("id").toString();
        const auto createdRevision = app.project()->revision();
        provider.toolCount = 3;
        QVERIFY(app.agent()->submit(QStringLiteral("把同一个文字改成 MAKER DEMO。")));
        QTRY_COMPARE_WITH_TIMEOUT(app.agent()->state(), "ready", 15000);
        QCOMPARE(results.size(), 2); QCOMPARE(provider.requests.size(), 4);
        QCOMPARE(app.project()->revision(), createdRevision + 1); QCOMPARE(app.project()->sceneObjects().size(), 1);
        const auto updated = results.last()[1].toJsonObject().value("content").toObject();
        QCOMPARE(updated.value("operation"), "updated"); QCOMPARE(updated.value("object_id"), objectId);
        QCOMPARE(updated.value("revision").toInteger(), qint64(app.project()->revision()));
        const auto taskRoot = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/agent-task/" + app.activeContextId();
        QFile journal(taskRoot + "/taskline.jsonl"); QVERIFY(journal.open(QIODevice::ReadOnly));
        bool journalHasUpdate = false, summaryFailedAfterUpdate = false;
        while (!journal.atEnd()) {
            const auto event = QJsonDocument::fromJson(journal.readLine()).object().value("event").toObject();
            if (event.value("type") == "tool_resulted" && event.value("call_id") == "scenario-2") {
                QFile detail(taskRoot + "/details/" + event.value("detail").toObject().value("key").toString());
                QVERIFY(detail.open(QIODevice::ReadOnly));
                journalHasUpdate = QJsonDocument::fromJson(detail.readAll()).object() == updated;
            }
            if (journalHasUpdate && event.value("type") == "context_compaction_failed") summaryFailedAfterUpdate = true;
        }
        bool visible = false;
        for (const auto &value : provider.requests.last().value("messages").toArray()) {
            auto content = value.toObject().value("content").toString(); content.replace("\\\"", "\"");
            visible |= content.contains(objectId) && content.contains("updated")
                && QRegularExpression("\"revision\"\\s*:\\s*" + QString::number(app.project()->revision()) + "(?![0-9])").match(content).hasMatch();
        }
        qInfo() << "AUTO_CONTINUATION_FACTS" << "journal_update" << journalHasUpdate << "summary_failed_after_update" << summaryFailedAfterUpdate
            << "latest_result_visible" << visible << "next_request_messages" << provider.requests.last().value("messages").toArray().size()
            << "revision" << app.project()->revision() << "objects" << app.project()->sceneObjects().size();
        QVERIFY(journalHasUpdate); QVERIFY(summaryFailedAfterUpdate);
        QVERIFY2(visible, "The next advance lost the already successful update's object ID, operation and revision after failed compaction");
    }

    void layoutPlateSelectionFreezesItsPart()
    {
        // Live run cca7c89c: the chip read "前板" from a layout plate while no
        // 3D node was picked, so the frozen scope had no part and the model
        // guessed an ID. The frozen scope must name the same part.
        ScenarioProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir; AppController app;
        QVERIFY(app.agentSettings()->saveSelection(provider.endpoint(), "scene-model", "private-fixture-key", false, true));
        const auto root = dir.filePath("box"); QVERIFY(copyExample("lidded-storage-box", root));
        QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(root)));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy() && !app.scene3d()->loading());
        QString front, plate;
        for (const auto &node : app.scene3d()->renderNodes()) if (node.furnitureRole == "front") front = node.id;
        for (const auto &value : app.project()->sceneObjects()) {
            const auto extensions = value.toMap().value("extensions").toMap();
            if (extensions.value("derivedFrom") == "furniture-part" && extensions.value("partId") == front)
                plate = value.toMap().value("id").toString();
        }
        QVERIFY(!front.isEmpty()); QVERIFY(!plate.isEmpty());
        app.scene3d()->selectNode({}); app.selectSceneObject(plate);
        QVERIFY(app.scene3d()->selectedNodeId().isEmpty());
        provider.toolCount = 2;
        provider.script = [&](int index) {
            const auto revision = qint64(app.project()->revision());
            if (index == 0) return call("mako__scene__view", {{"expected_revision", revision}, {"mode", "surface"}});
            return call("mako__project__apply", {{"expected_revision", revision}, {"text", "MAKE ROOM"}});
        };
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(app.agent()->submit(QStringLiteral("在选中的板面加文字 MAKE ROOM")));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() != "running", 15000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(app.agent()->turnContext().value("selected_node_id").toString(), front);
        QCOMPARE(results.size(), 2);
        for (const auto &row : results) QVERIFY(row[1].toJsonObject().value("ok").toBool());
        QCOMPARE(app.scene3d()->surfaceTargetId(), front);
    }
    void realCoreSelectedBoxLidTextSaveReopenAndCam_data()
    {
        QTest::addColumn<QString>("role");
        QTest::addColumn<bool>("withHole");
        QTest::newRow("lid") << QString("lid") << false;
        QTest::newRow("front") << QString("front") << false;
        QTest::newRow("front-hole") << QString("front") << true;
    }
    void realCoreSelectedBoxLidTextSaveReopenAndCam()
    {
        QFETCH(QString, role);
        QFETCH(bool, withHole);
        ScenarioProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir; AppController app;
        QVERIFY(app.agentSettings()->saveSelection(provider.endpoint(), "scene-model", "private-fixture-key", false, true));
        const auto root = dir.filePath("box"); QVERIFY(copyExample("lidded-storage-box", root));
        QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(root)));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy() && !app.scene3d()->loading());
        if (withHole) {
            auto design = QJsonObject::fromVariantMap(app.scene3d()->furnitureParams()); design.insert("kind", "fingerJointBox");
            design.insert("holeArrays", QJsonArray{QJsonObject{{"id","reference-hole"},{"partRole","front"},
                {"rows",1},{"columns",1},{"holeDiameterMm",8},{"rowSpacingMm",12},{"columnSpacingMm",12},
                {"originXMm",40},{"originYMm",20},{"edgeMarginMm",5}}});
            QVERIFY(app.project()->generateFurnitureDesign(app.project()->revision(), design));
            QTRY_VERIFY(!app.project()->busy() && !app.scene3d()->loading());
        }
        QString lid;
        for (const auto &node : app.scene3d()->renderNodes()) if (node.furnitureRole == role) lid = node.id;
        if (!app.project()->sceneObjects().isEmpty()) app.selectSceneObject(app.project()->sceneObjects().first().toMap().value("id").toString());
        QVERIFY(!lid.isEmpty()); app.scene3d()->selectNode(lid);
        const auto originalNodes = app.project()->space3d().value("nodes");
        const auto originalDefinitions = app.project()->space3d().value("definitions");
        const auto originalObjects = app.project()->sceneObjects();
        QVERIFY(app.scene3d()->canEditSurface());
        provider.toolCount = 2;
        provider.script = [&](int index) {
            const auto revision = qint64(app.project()->revision());
            if (index == 0) return call("mako__scene__view", {{"expected_revision", revision}, {"mode", "surface"}, {"node_id", lid}});
            if (index == 1) return call("mako__project__apply", {{"expected_revision", revision}, {"text", "MAKE ROOM"}});
            return call("mako__cam__generate", {{"expected_revision", revision}, {"scope", "selected_surface"}, {"kind", "selected_surface"}});
        };
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(app.agent()->submit(QStringLiteral("在选中的板面加文字 MAKE ROOM。")));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() != "running", 15000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(results.size(), 2);
        for (const auto &row : results) QVERIFY(row[1].toJsonObject().value("ok").toBool());
        QCOMPARE(app.agent()->turnContext().value("selected_surface").toObject().value("editable"), true);
        QVERIFY(!app.agent()->turnContext().contains("selected_object_id"));
        QCOMPARE(app.scene3d()->selectedNodeId(), lid); QCOMPARE(app.scene3d()->surfaceTargetId(), lid);
        QCOMPARE(app.scene3d()->surfaceLabel(), role == "lid" ? QStringLiteral("盒盖上表面") : QStringLiteral("前板外表面"));
        const auto reference = cavo::canvas::parseCanonicalPath(app.scene3d()->surfaceOutline());
        QVERIFY(!reference.isEmpty());
        if (withHole) {
            const auto y = app.scene3d()->surfaceBounds().value("max").toList()[1].toDouble()-20;
            QVERIFY(!reference.contains(QPointF(40,y))); // canvas X-right / Y-down
            QVERIFY(reference.contains(QPointF(50,y)));
        }
        const auto bindingId = app.scene3d()->surfaceContext().value("id");
        const auto binding = app.project()->space3d().value("surfaceBindings").toArray().first().toObject();
        QCOMPARE(binding.value("id"), bindingId); QCOMPARE(binding.value("scope"), "instance");
        QCOMPARE(binding.value("nodeId"), lid); QCOMPARE(binding.value("surface"), role == "lid" ? "top" : "bottom");
        QVERIFY(!binding.contains("definitionId")); QCOMPARE(binding.value("applyToAllInstances"), false);
        const auto max = binding.value("boundsMm").toObject().value("max").toArray();
        QVERIFY(qAbs(max[0].toDouble() - (role == "lid" ? 213.6 : 220)) < 1e-4);
        QVERIFY(qAbs(max[1].toDouble() - (role == "lid" ? 143.6 : 100)) < 1e-4);
        QVERIFY(qAbs(reference.boundingRect().width()-max[0].toDouble()) < 1e-4);
        QVERIFY(qAbs(reference.boundingRect().height()-max[1].toDouble()) < 1e-4);
        QCOMPARE(app.scene3d()->surfaceObjects().size(), 1);
        const auto text = QJsonObject::fromVariantMap(app.scene3d()->surfaceObjects().first().toMap());
        QCOMPARE(text.value("content"), "MAKE ROOM"); QCOMPARE(text.value("kind"), "text");
        QCOMPARE(app.selectedObjectId(), text.value("id").toString());
        QCOMPARE(binding.value("objectIds").toArray(), QJsonArray{text.value("id")});
        const auto t = text.value("transform").toArray();
        const auto bounds = QTransform(t[0].toDouble(), t[1].toDouble(), t[2].toDouble(), t[3].toDouble(), t[4].toDouble(), t[5].toDouble())
            .map(cavo::canvas::parseCanonicalPath(text.value("outlineD").toString())).boundingRect();
        QVERIFY(!bounds.isEmpty()); QVERIFY(QRectF(0,0,max[0].toDouble(),max[1].toDouble()).contains(bounds));
        QCOMPARE(app.scene3d()->surfaceArtworks().size(), 1);
        const auto artwork = app.scene3d()->surfaceArtworks().first();
        QCOMPARE(artwork.nodeId, lid); QVERIFY(artwork.definitionId.isEmpty()); QVERIFY(!artwork.texture.isNull());
        QCOMPARE(artwork.planeToDefinition.map(QVector3D(0,0,0)), role == "lid"
            ? QVector3D(0,max[1].toDouble(),3) : QVector3D(0,max[1].toDouble(),0));
        for (const auto &node : app.scene3d()->renderNodes()) if (node.id == lid) {
            const auto world = node.world * artwork.planeToDefinition;
            if (role == "lid") {
                QVERIFY((world.map(QVector3D(0,0,0)) - QVector3D(3.2f,3.2f+max[1].toDouble(),100)).length() < 1e-4);
                QCOMPARE(world.mapVector(QVector3D(1,0,0)), QVector3D(1,0,0));
                QCOMPARE(world.mapVector(QVector3D(0,1,0)), QVector3D(0,-1,0));
                QCOMPARE(world.mapVector(QVector3D(0,0,1)), QVector3D(0,0,1));
            } else {
                QVERIFY((world.mapVector(QVector3D(0,0,1))-QVector3D(0,-1,0)).length()<1e-4);
                QCOMPARE(world.mapVector(QVector3D(1,0,0)), QVector3D(1,0,0));
                QCOMPARE(world.mapVector(QVector3D(0,1,0)), QVector3D(0,0,-1));
            }
        }
        QCOMPARE(app.project()->space3d().value("nodes"), originalNodes);
        QCOMPARE(app.project()->space3d().value("definitions"), originalDefinitions);
        for (int i = 0; i < originalObjects.size(); ++i) QCOMPARE(app.project()->sceneObjects()[i], originalObjects[i]);
        const auto success = results.last()[1].toJsonObject().value("content").toObject();
        QCOMPARE(success.value("surface_node_id"), lid);
        QCOMPARE(success.value("surface_binding_id"), bindingId);
        QCOMPARE(success.value("operation"), "created");
        QVERIFY(QJsonDocument(success).toJson(QJsonDocument::Compact).size() <= 512);
        // Writing is independently confirmed above; ready additionally proves
        // natural completion of the local model fixture, without replaying it.
        QCOMPARE(provider.requests.size(), 3);
        QVERIFY(app.project()->saveProject()); QTRY_VERIFY(!app.project()->busy());
        QVERIFY(!app.project()->dirty());
        // SDK validates the actual plate boundary; an out-of-bounds write is atomic.
        const auto revision = app.project()->revision(); QSignalSpy failed(app.project(), &cavo::project::ProjectSession::commandFailed);
        QVERIFY(app.project()->applyCommand("translateObjects", {{"ids", QJsonArray{text.value("id")}}, {"dxMm", 3000}, {"dyMm", 0}}));
        QTRY_VERIFY(!app.project()->busy()); QCOMPARE(failed.size(), 1); QCOMPARE(app.project()->revision(), revision);
        QVERIFY(app.project()->openProject(root));
        QTRY_VERIFY(!app.project()->busy() && !app.scene3d()->loading());
        app.scene3d()->selectNode(lid); QVERIFY(app.scene3d()->beginSurfaceEdit());
        QCOMPARE(app.scene3d()->surfaceContext().value("id"), bindingId);
        QCOMPARE(app.scene3d()->surfaceObjects().first().toMap().value("id"), text.value("id").toVariant());
        QCOMPARE(app.project()->space3d().value("surfaceBindings").toArray().first().toObject(), binding);
        provider.toolCount = 4;
        QVERIFY(app.agent()->submit(QStringLiteral("为当前盒盖表面生成加工预览。")));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() != "running", 15000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(results.size(), 3); QVERIFY(results.last()[1].toJsonObject().value("ok").toBool());
        const auto plan = app.process()->plan();
        QCOMPARE(plan.value("coordinateSpace"), "surface-local");
        QCOMPARE(plan.value("surfaceBinding").toMap().value("nodeId"), lid);
        QCOMPARE(plan.value("surfaceBinding").toMap().value("id"), bindingId.toVariant());
        QCOMPARE(plan.value("sourceRevision").toULongLong(), app.project()->revision());
        for (const auto &op : plan.value("operations").toList()) QCOMPARE(op.toMap().value("sourceObjectId"), text.value("id").toVariant());
        QVERIFY(!plan.value("operations").toList().isEmpty());
        QVERIFY(!app.process()->physicalMachine()); QVERIFY(QFile::exists(app.process()->jobPath()));
        QCOMPARE(app.project()->space3d().value("nodes"), originalNodes);
        qInfo() << "SELECTED_SURFACE" << role << "binding" << binding.value("scope") << "text_objects" << app.scene3d()->surfaceObjects().size()
            << "tools" << results.size() << "saved_reopened" << true << "surface_cam" << true;
    }

    void unsupportedSelectedSurfaceStopsWithoutChangingPart()
    {
        ScenarioProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir; AppController app;
        QVERIFY(app.agentSettings()->saveSelection(provider.endpoint(), "scene-model", "private-fixture-key", false, true));
        const auto root = dir.filePath("box"); QVERIFY(copyExample("lidded-storage-box", root));
        QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(root)));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy() && !app.scene3d()->loading());
        const auto assembly = app.project()->space3d().value("nodes").toArray().first().toObject().value("id").toString();
        app.scene3d()->selectNode(assembly);
        const auto revision = app.project()->revision(); const auto objects = app.project()->sceneObjects().size();
        provider.toolCount = 100;
        provider.script = [&](int) { return call("mako__scene__view", {{"expected_revision", qint64(revision)}, {"mode", "surface"}, {"node_id", assembly}}); };
        QSignalSpy dispatched(app.agent(), &cavo::agent::AgentSession::hostToolRequested);
        QVERIFY(app.agent()->submit(QStringLiteral("在选中的部件表面加文字。")));
        QTRY_COMPARE_WITH_TIMEOUT(app.agent()->state(), "error", 3000);
        QCOMPARE(app.agent()->outcome().value("code"), "unsupported");
        QVERIFY(app.agent()->statusLabel().contains(QStringLiteral("经验证的可编辑表面")));
        QVERIFY(app.agent()->activityLabel().isEmpty()); QCOMPARE(dispatched.size(), 1);
        QCOMPARE(app.agent()->turnContext().value("selected_surface").toObject().value("editable"), false);
        const auto requests = provider.requests.size(); QTest::qWait(100); QCOMPARE(provider.requests.size(), requests);
        QCOMPARE(app.project()->revision(), revision); QCOMPARE(app.project()->sceneObjects().size(), objects);
        QCOMPARE(app.scene3d()->selectedNodeId(), assembly); QVERIFY(!app.scene3d()->surfaceEditing());
    }

    void realCoreFurnitureEditViewsSurfaceAndCam_data()
    {
        QTest::addColumn<QString>("example");
        QTest::newRow("table") << QString("desk-chair");
        QTest::newRow("box") << QString("lidded-storage-box");
    }
    void realCoreFurnitureEditViewsSurfaceAndCam()
    {
        QFETCH(QString, example);
        ScenarioProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir; const auto root = dir.filePath("project"); QVERIFY(copyExample(example, root));
        AppController app;
        QVERIFY(app.agentSettings()->saveSelection(provider.endpoint(), "scene-model", "private-fixture-key", false, true));
        QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(root)));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy() && !app.scene3d()->loading());
        const bool box = example == "lidded-storage-box";
        const auto initialRevision = app.project()->revision();
        QString surfaceNode;
        QStringList views;
        provider.toolCount = 7;
        provider.script = [&](int index) {
            const auto revision = qint64(app.project()->revision());
            if (index == 0) {
                if (!box) return call("mako__furniture__generate", {{"expected_revision", revision}, {"scope", "whole_project"},
                    {"action", "edit"}, {"params", QJsonObject{{"tableLengthMm", 1400}}}});
                auto design = QJsonObject::fromVariantMap(app.scene3d()->furnitureParams()); design.insert("kind", "fingerJointBox"); design.insert("widthMm", 320);
                return call("mako__furniture__generate", {{"expected_revision", revision}, {"scope", "whole_project"}, {"action", "edit"}, {"design", design}});
            }
            if (index >= 1 && index <= 3) return call("mako__scene__view", {{"expected_revision", revision},
                {"mode", QStringList{"explode", "assembly", "layout"}[index - 1]}});
            if (index == 4) {
                for (const auto &value : app.project()->space3d().value("nodes").toArray()) {
                    const auto node = value.toObject();
                    const auto role = node.value("extensions").toObject().value("furnitureRole").toString();
                    if (role == (box ? "front" : "top")) { surfaceNode = node.value("id").toString(); break; }
                }
                return call("mako__scene__view", {{"expected_revision", revision}, {"mode", "surface"}, {"node_id", surfaceNode}});
            }
            if (index == 5) return call("mako__project__apply", {{"expected_revision", revision}, {"text", "MAKE ROOM"}});
            if (index == 6) return call("mako__cam__generate", {{"expected_revision", revision}, {"scope", "selected_surface"}, {"kind", "selected_surface"}});
            if (index == 8) return call("mako__cam__edit", {{"expected_revision", revision}, {"action", "return_to_edit"}});
            if (index == 9) return call("mako__scene__view", {{"expected_revision", revision}, {"mode", box ? "whole" : "layout"}});
            return call("mako__cam__generate", {{"expected_revision", revision}, {"scope", "whole_project"}, {"kind", box ? "box_virtual" : "table_router"}});
        };
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        connect(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested, &app, [&] {
            if (results.size() >= 2 && results.size() <= 4) views.append(app.scene3d()->viewMode());
        });
        QVERIFY(app.agent()->submit("Edit the whole design dimensions, show exploded, assembly and layout views, then add text on the front/top surface and preview that surface."));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 30000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(results.size(), 7);
        for (const auto &row : results) QVERIFY2(row[1].toJsonObject().value("ok").toBool(), QJsonDocument(row[1].toJsonObject()).toJson().constData());
        QCOMPARE(views, (QStringList{"explode", "assembly", "layout"}));
        QVERIFY(!surfaceNode.isEmpty()); QCOMPARE(app.scene3d()->surfaceObjects().size(), 1);
        QCOMPARE(app.scene3d()->surfaceObjects().first().toMap().value("content").toString(), "MAKE ROOM");
        QVERIFY(app.project()->revision() > initialRevision);
        QCOMPARE(app.scene3d()->furnitureParams().value(box ? "widthMm" : "tableLengthMm").toInt(), box ? 320 : 1400);
        QCOMPARE(app.process()->plan().value("coordinateSpace").toString(), "surface-local");
        QVERIFY(QFile::exists(app.process()->jobPath())); QVERIFY(!app.process()->physicalMachine());
        provider.toolCount = 11;
        QVERIFY(app.agent()->submit("Return to design editing and generate the whole-project preview with the existing process."));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 30000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(results.size(), 10);
        for (const auto &row : results) QVERIFY2(row[1].toJsonObject().value("ok").toBool(), QJsonDocument(row[1].toJsonObject()).toJson().constData());
        QCOMPARE(app.process()->state(), "ready"); QVERIFY(!app.process()->physicalMachine());
        if (box) QVERIFY(QFile::exists(app.process()->jobPath()));
        else { QVERIFY(app.process()->jobPath().isEmpty()); QCOMPARE(app.process()->plan().value("validation").toString(), "virtual-geometry-only"); }
        QCOMPARE(app.process()->plan().value("sourceRevision").toULongLong(), app.project()->revision());
        qInfo() << "FURNITURE_AGENT" << example << "tools" << results.size() << "revision" << initialRevision << app.project()->revision()
            << "operations" << app.process()->plan().value("operations").toList().size();
    }

    void sceneOverviewPreservesEditingSemanticsAndExplicitDetail()
    {
        QTemporaryDir dir; const auto root = dir.filePath("nameplate");
        QVERIFY(copyExample("studio-nameplate", root));
        AppController app;
        QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(root)));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        cavo::project::MakerSdkAdapter reopened(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
        QVERIFY(reopened.openProject(root).ok);
        const auto original = reopened.snapshot().payload;
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        // Concurrent requests must retain their own projection choice.
        emit app.agent()->hostToolRequested("overview", "mako__project__scene", {});
        emit app.agent()->hostToolRequested("full", "mako__project__scene", {{"detail", true}});
        QTRY_COMPARE(results.size(), 2);
        QJsonObject overview, full;
        for (const auto &row : results) {
            QVERIFY(row[1].toJsonObject().value("ok").toBool());
            if (row[0].toString() == "overview") overview = row[1].toJsonObject().value("content").toObject();
            else full = row[1].toJsonObject().value("content").toObject();
        }
        QCOMPARE(full, original);
        QCOMPARE(overview.value("revision"), full.value("revision"));
        const auto small = overview.value("scene").toObject().value("objects").toArray();
        const auto raw = full.value("scene").toObject().value("objects").toArray();
        QCOMPARE(small.size(), raw.size());
        bool textFound = false;
        for (qsizetype i = 0; i < small.size(); ++i) {
            const auto object = small[i].toObject(), source = raw[i].toObject();
            for (const auto &key : {"id", "kind", "name", "transform", "content", "fontRef", "sizeMm", "layerId"})
                QCOMPARE(object.value(key), source.value(key));
            if (source.value("kind") == "text") {
                textFound = true;
                QVERIFY(!source.value("outlineD").toString().isEmpty());
                QVERIFY(!object.contains("outlineD")); QVERIFY(!object.contains("glyphs"));
                QVERIFY(object.value("geometry_summary").toObject().value("bytes").toInt() > 1000);
                QVERIFY(!object.value("localBoundsMm").toArray().isEmpty());
            }
        }
        QVERIFY(textFound);
        QVERIFY(QJsonDocument(overview).toJson(QJsonDocument::Compact).size()
            < QJsonDocument(full).toJson(QJsonDocument::Compact).size() / 2);
    }

    void fourReadsThenTableProposal_data()
    {
        QTest::addColumn<QString>("example");
        QTest::addColumn<bool>("detail");
        QTest::newRow("populated-nameplate") << QString("studio-nameplate") << false;
        QTest::newRow("full-nameplate-detail") << QString("studio-nameplate") << true;
        QTest::newRow("populated-table") << QString("desk-chair") << false;
    }
    void fourReadsThenTableProposal()
    {
        QFETCH(QString, example); QFETCH(bool, detail);
        ScenarioProvider provider; provider.streamFinal = true;
        QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir; const auto root = dir.filePath("source");
        QVERIFY(copyExample(example, root));
        AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "four-read-model", "fake-four-read-key", false));
        QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(root)));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        QTRY_COMPARE(app.project()->sceneRevision(), app.project()->revision());
        const auto revision = app.project()->revision();
        const auto originalObjects = app.project()->sceneObjects();
        const auto original3d = app.project()->space3d();
        const auto calls = [](const QList<QJsonObject> &requests, int round) {
            QJsonArray result;
            for (qsizetype i = 0; i < requests.size(); ++i) {
                const auto request = requests[i];
                result.append(QJsonObject{{"index", i}, {"id", QString("call_%1_%2_28280a4c3581b24b66").arg(round).arg(i)},
                    {"type", "function"}, {"function", QJsonObject{{"name", request.value("name")},
                    {"arguments", QString::fromUtf8(QJsonDocument(request.value("arguments").toObject()).toJson(QJsonDocument::Compact))}}}});
            }
            return QJsonObject{{"tool_calls", result}};
        };
        provider.response = [&](int index) {
            if (index == 0) {
                auto delta = calls({call("mako__project__scene", {{"detail", detail}}), call("mako__studio__status"),
                    call("mako__cam__status"), call("mako__project__check")}, 0);
                delta.insert("content", QStringLiteral("我先读取当前工作区状态，再生成桌子。"));
                return delta;
            }
            if (index == 1) return calls({call("mako__furniture__generate", {
                {"expected_revision", qint64(revision)}, {"scope", "whole_project"}, {"action", "proposal"},
                {"params", [&] {
                    QFile file(QStringLiteral(CAVO_DEFAULT_EXAMPLES_ROOT) + "/desk-chair/scene.json");
                    if (!file.open(QIODevice::ReadOnly)) return QJsonObject{};
                    auto params = QJsonDocument::fromJson(file.readAll()).object().value("space3d").toObject()
                        .value("definitions").toArray().first().toObject().value("extensions").toObject()
                        .value("generator").toObject().value("params").toObject();
                    params.insert("tableLengthMm", 1200); params.insert("tableWidthMm", 700); params.insert("tableHeightMm", 740);
                    return params;
                }()}})}, 1);
            return QJsonObject{{"content", QStringLiteral("本地模型流式测试：桌子方案已由 SDK 生成。")}};
        };
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        bool sawStreaming = false;
        connect(app.agent(), &cavo::agent::AgentSession::messagesChanged, &app, [&] {
            if (app.agent()->messages().isEmpty()) return;
            const auto last = app.agent()->messages().last().toMap();
            if (last.value("text").toString().contains(QStringLiteral("本地模型流式测试"))
                && last.value("streaming").toBool() && app.agent()->state() == "running"
                && !app.agent()->activityLabel().isEmpty()) sawStreaming = true;
        });
        QVERIFY(app.agent()->submit(QStringLiteral("生成一张1200×700×740mm桌子")));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 20000);
        for (const auto &row : results) qInfo() << "FOUR_READ_RESULT_BYTES" << row[0].toString()
            << QJsonDocument(row[1].toJsonObject().value("content").toObject()).toJson(QJsonDocument::Compact).size();
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(results.size(), 5); QCOMPARE(provider.requests.size(), 3);
        for (const auto &row : results) QVERIFY2(row[1].toJsonObject().value("ok").toBool(), QJsonDocument(row[1].toJsonObject()).toJson().constData());
        const auto snapshot = results[0][1].toJsonObject().value("content").toObject();
        const auto snapshotObjects = snapshot.value("scene").toObject().value("objects").toArray();
        QCOMPARE(snapshotObjects.size(), originalObjects.size());
        for (qsizetype i = 0; i < snapshotObjects.size(); ++i) {
            const auto object = snapshotObjects[i].toObject();
            QCOMPARE(object.value("id").toString(), originalObjects[i].toMap().value("id").toString());
            if (object.value("kind") == "text") {
                QCOMPARE(object.value("content").toString(), originalObjects[i].toMap().value("content").toString());
                QCOMPARE(object.contains("outlineD"), detail);
                QCOMPARE(object.contains("glyphs"), detail);
                if (!detail) QCOMPARE(object.value("geometry_summary").toObject().value("sha256").toString().size(), 64);
            }
        }
        if (detail) {
            // Verify Core retained every byte even when its next model request uses a bounded preview.
            const auto bytes = QJsonDocument(snapshot).toJson(QJsonDocument::Compact);
            const auto key = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
            QFile stored(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                + "/agent-task/" + app.activeContextId() + "/details/" + key);
            QVERIFY(stored.open(QIODevice::ReadOnly)); QCOMPARE(stored.readAll(), bytes);
        }
        QVERIFY(sawStreaming); QVERIFY(app.agent()->activityLabel().isEmpty());
        QCOMPARE(app.agent()->messages().last().toMap().value("text").toString(),
            QStringLiteral("本地模型流式测试：桌子方案已由 SDK 生成。"));
        QCOMPARE(app.project()->revision(), revision);
        QCOMPARE(app.project()->sceneObjects(), originalObjects); QCOMPARE(app.project()->space3d(), original3d);
        QCOMPARE(app.furnitureProposals().size(), 1);
        const auto proposal = app.furnitureProposals().first().toMap();
        QCOMPARE(proposal.value("state").toString(), "ready");
        QCOMPARE(proposal.value("widthMm").toDouble(), 1200.);
        QCOMPARE(proposal.value("depthMm").toDouble(), 700.);
        QCOMPARE(proposal.value("heightMm").toDouble(), 740.);
        // A real model-supplied greeting after the tool-heavy turn must remain sendable.
        provider.response = [](int) { return QJsonObject{{"content", QStringLiteral("你好，这是本地模型返回的问候。")}}; };
        QVERIFY(app.agent()->submit(QStringLiteral("你好")));
        QTRY_COMPARE_WITH_TIMEOUT(app.agent()->state(), "ready", 15000);
        QCOMPARE(provider.requests.size(), 4); QCOMPARE(results.size(), 5);
        QCOMPARE(app.agent()->messages().last().toMap().value("text").toString(), QStringLiteral("你好，这是本地模型返回的问候。"));
    }

    void budgetFailureThenGreetingRecovers()
    {
        ScenarioProvider provider; provider.streamFinal = true;
        provider.response = [](int) { return QJsonObject{{"content", QStringLiteral("你好，来自本地测试模型的回复。")}}; };
        QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir; AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "recovery-model", "fake-recovery-key", false));
        QVERIFY(app.createProject("Recovery", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        const auto revision = app.project()->revision();
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(app.agent()->submit(QString(10000, 'a')));
        QVERIFY(!app.agent()->startNewConversation());
        QTRY_COMPARE_WITH_TIMEOUT(app.agent()->state(), "error", 15000);
        QCOMPARE(app.agent()->outcome().value("code").toString(), "context_budget_exceeded");
        QVERIFY(app.agent()->statusLabel().contains(QStringLiteral("重新发送")));
        QVERIFY(app.agent()->activityLabel().isEmpty()); QCOMPARE(provider.requests.size(), 0);
        const auto oldJournal = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
            + "/agent-task/" + app.activeContextId() + "/taskline.jsonl";
        QVERIFY(QFile::exists(oldJournal));
        app.agent()->setDraft(QStringLiteral("你好"));
        QVERIFY(app.agent()->startNewConversation());
        QTRY_COMPARE_WITH_TIMEOUT(app.agent()->state(), "ready", 15000);
        QVERIFY(app.agent()->messages().isEmpty()); QVERIFY(app.agent()->outcome().isEmpty());
        QCOMPARE(app.agent()->draft(), QStringLiteral("你好"));
        QVERIFY(QFile::exists(oldJournal));
        QVERIFY(app.agent()->submit(QStringLiteral("你好")));
        QTRY_COMPARE_WITH_TIMEOUT(app.agent()->state(), "ready", 15000);
        QCOMPARE(provider.requests.size(), 1); QCOMPARE(results.size(), 0);
        QCOMPARE(app.agent()->messages().last().toMap().value("text").toString(), QStringLiteral("你好，来自本地测试模型的回复。"));
        QCOMPARE(app.project()->revision(), revision);
        QVERIFY(!QJsonDocument(provider.requests.first()).toJson().contains(QByteArray(100, 'a')));
        const auto messages = provider.requests.first().value("messages").toArray();
        const auto system = messages.first().toObject().value("content").toString();
        QVERIFY(system.contains("Chat: reply directly, no tools/checks"));
        QVERIFY(system.contains("read only missing task data"));
    }

    void realCoreGlassEditPreviewSave()
    {
        ScenarioProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir; const auto root = dir.filePath("glass");
        QVERIFY(copyExample("glass-engraving", root));
        AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "scenario-model", "fake-scenario-key", false));
        QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(root))); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        QTRY_VERIFY(app.scene3d()->hasPoints());
        const auto initial = app.project()->space3d();
        const auto matrix = QJsonArray{.8,0,0,0, 0,.8,0,0, 0,0,.8,0, 0,0,1,1};
        provider.toolCount = 20;
        QString detailKey;
        QByteArray detailBytes;
        QString pageFailure;
        int detailOffset = 0, detailPages = 0;
        bool validPages = true, detailComplete = false;
        provider.script = [&](int index) {
            const auto revision = qint64(app.project()->revision());
            if (index == 0) return call("mako__studio__status");
            if (index == 1) return call("mako__project__apply", {{"expected_revision", revision}, {"edits", QJsonArray{
                QJsonObject{{"kind", "set3dNodeTransform"}, {"id", "mountain-instance"}, {"localTransform", matrix}}}}});
            if (index == 2) return call("mako__cam__generate", {{"expected_revision", revision}, {"kind", "glass_points"},
                {"scope", "whole_project"}, {"node_id", "mountain-instance"}});
            if (index == 3) {
                // Bind to the exact CAM result even when the model history has
                // compacted it; unrelated scene/status references are not CAM.
                QFile journal(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                    + "/agent-task/" + app.activeContextId() + "/taskline.jsonl");
                if (journal.open(QIODevice::ReadOnly)) while (!journal.atEnd()) {
                    const auto event = QJsonDocument::fromJson(journal.readLine()).object().value("event").toObject();
                    if (event.value("type") == "tool_resulted" && event.value("call_id") == "scenario-2")
                        detailKey = event.value("detail").toObject().value("key").toString();
                }
                return call("mako__core__detail_get", {{"key", detailKey}, {"offset", 0}, {"limit", 2048}});
            }
            bool foundPage = false;
            for (const auto &value : provider.requests.last().value("messages").toArray()) {
                const auto message = value.toObject();
                if (message.value("role") != "tool" || message.value("tool_call_id") != "scenario-" + QString::number(index - 1)) continue;
                const auto content = message.value("content").toString();
                const auto page = QJsonDocument::fromJson(content.toUtf8()).object();
                const auto bytes = page.value("encoding") == "base64"
                    ? QByteArray::fromBase64(page.value("data").toString().toLatin1()) : page.value("text").toString().toUtf8();
                foundPage = true; ++detailPages;
                validPages &= !bytes.isEmpty() && page.value("applied_bytes").toInt() == bytes.size()
                    && page.value("detail_ref").toObject().value("key") == detailKey
                    && page.value("offset").toInt() == detailOffset
                    && page.value("partial").toBool() == !page.value("eof").toBool()
                    && page.value("next_offset").toInt() == detailOffset + bytes.size()
                    && !content.contains("[truncated:") && !content.contains("[detail_ref:");
                if (!validPages) pageFailure = content;
                detailBytes += bytes; detailOffset = page.value("next_offset").toInt();
                detailComplete = page.value("eof").toBool();
            }
            validPages &= foundPage;
            if (validPages && !detailComplete)
                return call("mako__core__detail_get", {{"key", detailKey}, {"offset", detailOffset}, {"limit", 2048}});
            provider.toolCount = index + 1;
            return call("mako__project__history", {{"expected_revision", revision}, {"action", "save"}});
        };
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(app.agent()->submit(QStringLiteral("把当前玻璃山景缩到八成，生成内雕软件预览并保存工程。")));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 20000);
        qInfo() << "GLASS_PROGRESS" << "requests" << provider.requests.size() << "summaries" << provider.summaryRequests
            << "detail_pages" << detailPages << "detail_offset" << detailOffset << "valid_pages" << validPages;
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(results.size(), 4); QCOMPARE(provider.requests.size(), 5 + detailPages);
        for (const auto &row : results) QVERIFY2(row.at(1).toJsonObject().value("ok").toBool(), QJsonDocument(row.at(1).toJsonObject()).toJson().constData());
        const auto hostTools = cavo::agent::studioToolManifest(app.project()->furnitureDiscoverySchema()).value("tools").toArray();
        QCOMPARE(hostTools.size(), 14);
        const auto registered = QJsonDocument(provider.requests.first().value("tools").toArray()).toJson();
        for (const auto &tool : hostTools) QVERIFY(registered.contains(tool.toObject().value("name").toString().toUtf8()));
        QVERIFY(QJsonDocument(provider.requests.first()).toJson().contains("glass_points"));
        const auto status = results[0][1].toJsonObject().value("content").toObject();
        QVERIFY(status.value("capabilities").toObject().contains("glass_points"));
        const auto preview = results[2][1].toJsonObject().value("content").toObject();
        QVERIFY(preview.value("preview_only").toBool()); QVERIFY(!preview.value("job_available").toBool());
        const auto plan = preview.value("point_plan").toObject();
        QCOMPARE(plan.value("pointCount").toInt(), 420);
        QCOMPARE(plan.value("sourceRevision").toInteger(), qint64(app.project()->revision()));
        QCOMPARE(plan.value("physicalMachine"), false); QCOMPARE(plan.value("validation"), "virtual-runtime-only");
        QVERIFY(!plan.value("planHash").toString().isEmpty());
        QCOMPARE(app.scene3d()->previewState(), "ready");
        QVERIFY(app.scene3d()->pointPreview()); QCOMPARE(app.scene3d()->pointPreview()->points->positions.size(), 420);
        QVERIFY(app.process()->jobPath().isEmpty()); QVERIFY(!app.project()->dirty());
        // Core may compact the closed tool pair into a bounded reference before
        // its next advance. The following pages must reconstruct the exact SDK result.
        const auto planRequest = QJsonDocument(provider.requests[3]).toJson();
        QVERIFY(!detailKey.isEmpty());
        QVERIFY(planRequest.contains(plan.value("planHash").toString().toUtf8()) || planRequest.contains(detailKey.toUtf8()));
        if (!validPages) {
            QJsonArray requests;
            for (const auto &request : provider.requests) {
                QJsonObject roles;
                for (const auto &value : request.value("messages").toArray()) {
                    const auto message = value.toObject(); const auto role = message.value("role").toString();
                    auto counts = roles.value(role).toObject();
                    counts.insert("count", counts.value("count").toInt() + 1);
                    counts.insert("serialized_bytes", counts.value("serialized_bytes").toInt()
                        + QJsonDocument(message).toJson(QJsonDocument::Compact).size());
                    roles.insert(role, counts);
                }
                const auto tools = request.value("tools").toArray();
                requests.append(QJsonObject{{"roles", roles}, {"tools_count", tools.size()},
                    {"tools_bytes", QJsonDocument(tools).toJson(QJsonDocument::Compact).size()},
                    {"request_bytes", QJsonDocument(request).toJson(QJsonDocument::Compact).size()}});
            }
            qInfo().noquote() << "GLASS_BUDGET_COUNTS" << QJsonDocument(QJsonObject{
                {"host_tools_count", hostTools.size()}, {"host_tools_bytes", QJsonDocument(hostTools).toJson(QJsonDocument::Compact).size()},
                {"requests", requests}}).toJson(QJsonDocument::Compact);
        }
        QVERIFY2(validPages, qPrintable(pageFailure)); QVERIFY(detailComplete); QVERIFY(detailPages > 0); QVERIFY(detailBytes.size() > 1000);
        QFile storedDetail(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
            + "/agent-task/" + app.activeContextId() + "/details/" + detailKey);
        QVERIFY(storedDetail.open(QIODevice::ReadOnly));
        QCOMPARE(detailBytes, storedDetail.readAll());
        QCOMPARE(QString::fromLatin1(QCryptographicHash::hash(detailBytes, QCryptographicHash::Sha256).toHex()), detailKey);
        auto readBack = QJsonDocument::fromJson(detailBytes).object();
        auto readPlan = readBack.value("point_plan").toObject();
        auto expectedPlan = preview.value("point_plan").toObject();
        const auto readBounds = readPlan.take("pointBoundsMm").toObject();
        const auto expectedBounds = expectedPlan.take("pointBoundsMm").toObject();
        QCOMPARE(readBounds.keys(), expectedBounds.keys());
        // JSON round trips can change the final binary digit of computed bounds.
        for (const auto &key : expectedBounds.keys()) {
            const auto actual = readBounds.value(key).toArray(), expected = expectedBounds.value(key).toArray();
            QCOMPARE(actual.size(), expected.size());
            QCOMPARE(expected.size(), 3);
            for (qsizetype axis = 0; axis < actual.size(); ++axis) {
                QVERIFY(actual[axis].isDouble());
                QVERIFY(qAbs(actual[axis].toDouble() - expected[axis].toDouble()) <= 1e-12);
            }
        }
        readBack.insert("point_plan", readPlan);
        auto expectedPreview = preview;
        expectedPreview.insert("point_plan", expectedPlan);
        QCOMPARE(readBack, expectedPreview);
        const auto saved = app.project()->space3d(); QVERIFY(saved != initial);
        QCOMPARE(saved.value("nodes").toArray().first().toObject().value("localTransform"), matrix);
        cavo::project::MakerSdkAdapter reopened(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
        QVERIFY(reopened.openProject(root).ok);
        QCOMPARE(reopened.snapshot().payload.value("scene").toObject().value("space3d"), saved);
        app.scene3d()->returnToPointEditing();
        QVERIFY(app.scene3d()->setModelWidth("mountain-instance", app.project()->revision(), 20));
        QTRY_VERIFY(!app.project()->busy());
        QVERIFY(app.project()->canUndo()); app.project()->undo(); QTRY_VERIFY(!app.project()->busy());
        QCOMPARE(app.project()->space3d(), saved);
    }

    void glassRejectsInvalidTargetsAndCancels()
    {
        QTemporaryDir dir; const auto root = dir.filePath("glass");
        QVERIFY(copyExample("glass-engraving", root));
        AppController app; QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(root)));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        const auto args = [&] { return QJsonObject{{"expected_revision", qint64(app.project()->revision())},
            {"kind", "glass_points"}, {"scope", "whole_project"}, {"node_id", "mountain-instance"}}; };
        auto invalid = args(); invalid.insert("node_id", "missing");
        emit app.agent()->hostToolRequested("invalid", "mako__cam__generate", invalid);
        QTRY_COMPARE(results.size(), 1); QVERIFY(!results.last()[1].toJsonObject().value("ok").toBool());
        QVERIFY(app.scene3d()->selectedNodeId().isEmpty());
        auto stale = args(); stale.insert("expected_revision", -1);
        emit app.agent()->hostToolRequested("stale", "mako__cam__generate", stale);
        QTRY_COMPARE(results.size(), 2);
        QCOMPARE(results.last()[1].toJsonObject().value("error").toObject().value("code"), "revision_conflict");
        emit app.agent()->hostToolRequested("cancel", "mako__cam__generate", args());
        emit app.agent()->hostToolCancelled("cancel");
        QTRY_VERIFY(!app.project()->busy());
        QCOMPARE(results.size(), 2); QCOMPARE(app.scene3d()->previewState(), "editing");
        QVERIFY(!app.scene3d()->pointPreview()); QVERIFY(app.process()->jobPath().isEmpty());
    }

    void realCoreGeneratedInkSourcePngAndCam()
    {
        ScenarioProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir; AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "ink-model", "fake-ink-key", false));
        QVERIFY(app.createProject("Generated strokes", dir.path()));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        provider.toolCount = 5;
        provider.script = [&](int index) {
            const auto revision = qint64(app.project()->revision());
            const auto object = inkObject(app);
            if (index == 0) return call("mako__studio__status");
            if (index == 1) return call("mako__project__apply", {{"expected_revision", revision}, {"ink", generatedInk()}});
            if (index == 2) return call("mako__project__scene", {{"ink_object_id", object.value("id")}});
            if (index == 3) {
                auto ink = generatedInk(true); ink.insert("id", object.value("id"));
                ink.insert("expectedSourceAssetHash", inkLink(object).value("sourceAssetHash"));
                return call("mako__project__apply", {{"expected_revision", revision}, {"ink", ink}});
            }
            if (index == 6) return call("mako__cam__generate", {{"expected_revision", revision},
                {"kind", "nameplate"}, {"scope", "whole_project"}});
            return call("mako__project__history", {{"expected_revision", revision}, {"action", "save"}});
        };
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(app.agent()->submit(QStringLiteral("在当前二维工程生成透明背景线条，把线条改成蓝色，并保存可编辑源。")));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 20000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(results.size(), 5); QCOMPARE(provider.requests.size(), 6);
        for (const auto &row : results) QVERIFY2(row[1].toJsonObject().value("ok").toBool(), QJsonDocument(row[1].toJsonObject()).toJson().constData());
        const auto created = results[1][1].toJsonObject().value("content").toObject();
        QCOMPARE(created.value("origin"), "model_strokes"); QVERIFY(!created.value("human_input").toBool());
        const auto read = results[2][1].toJsonObject().value("content").toObject();
        QCOMPARE(read.value("source").toObject().value("codec"), "maker-desktop-ink");
        QCOMPARE(read.value("asset_hash"), created.value("sourceAssetHash"));
        const auto object = inkObject(app), link = inkLink(object);
        QCOMPARE(object.value("name"), QStringLiteral("AI 生成笔画"));
        QCOMPARE(object.value("id"), created.value("sceneObjectId"));
        QVERIFY(link.value("sourceAssetHash") != created.value("sourceAssetHash"));
        QVERIFY(!app.project()->dirty());
        const auto root = app.project()->projectRoot();
        cavo::project::MakerSdkAdapter reopened(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
        QVERIFY(reopened.openProject(root).ok);
        const auto snapshot = reopened.snapshot();
        QCOMPARE(snapshot.payload.value("scene").toObject().value("objects").toArray().first(), object);
        const auto savedRevision = snapshot.payload.value("revision").toInteger();
        QByteArray bytes, png; QVERIFY(reopened.readInkSource(savedRevision, object.value("id").toString(), bytes).ok);
        QVERIFY(reopened.readAsset(savedRevision, object.value("assetHash").toString(), png).ok);
        const auto image = QImage::fromData(png, "PNG"); QVERIFY(!image.isNull());
        QCOMPARE(image.size(), QSize(200,100)); QCOMPARE(image.pixelColor(0,0).alpha(), 0);
        QVERIFY(image.pixelColor(100,50).blue() > 200); QVERIFY(image.pixelColor(100,50).alpha() > 200);
        app.project()->undo(); QTRY_VERIFY(!app.project()->busy());
        QCOMPARE(inkLink(inkObject(app)).value("sourceAssetHash"), created.value("sourceAssetHash"));
        app.project()->redo(); QTRY_VERIFY(!app.project()->busy()); QCOMPARE(inkObject(app), object);
        QVERIFY(app.ink()->open(object.value("id").toString())); QTRY_VERIFY(!app.ink()->busy());
        QVERIFY(app.ink()->editable()); QVERIFY(!app.ink()->modified());
        QCOMPARE(app.ink()->originalSource(), bytes);
        QVERIFY(app.ink()->drawing()->beginStroke(1, {{45,53}, 1}, Qt::black, .5));
        QVERIFY(app.ink()->drawing()->endStroke(1)); QVERIFY(app.ink()->modified());
        QVERIFY(app.ink()->save()); QTRY_VERIFY(!app.project()->busy() && !app.ink()->busy());
        QVERIFY(!app.ink()->modified()); QCOMPARE(app.ink()->drawing()->strokes().size(), 2);
        // Placement/calibration remains the existing manual gate; the Agent cannot invent a device photo.
        app.layout()->addMaterial(); QTRY_VERIFY(!app.project()->busy());
        app.layout()->setPhoto("isolated placement fixture", true); app.layout()->confirmPlacement();
        QVERIFY(app.layout()->locked()); provider.toolCount = 7;
        QVERIFY(app.agent()->submit(QStringLiteral("按已经确认的材料摆放生成加工预览。")));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 20000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(results.size(), 6); QVERIFY(results.last()[1].toJsonObject().value("ok").toBool());
        QCOMPARE(app.process()->state(), "ready"); QVERIFY(!app.process()->physicalMachine());
        QVERIFY(QFile::exists(app.process()->jobPath()));
        QCOMPARE(app.process()->plan().value("sourceRevision").toULongLong(), app.project()->revision());
        bool raster = false;
        for (const auto &value : app.process()->plan().value("operations").toList())
            raster |= value.toMap().value("sourceObjectId") == object.value("id").toString()
                && value.toMap().value("mode") == "raster";
        QVERIFY(raster);
    }

    void inkRejectsInvalidDataAndPreservesDrafts()
    {
        QTemporaryDir dir; AppController app;
        QVERIFY(app.createProject("Ink guards", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        auto *project = app.project(); auto *agent = app.agent(); auto *ink = app.ink();
        const auto context = app.activeContextId();
        QSignalSpy results(agent, &cavo::agent::AgentSession::toolCompletionRequested);
        const auto send = [&](const QString &id, const QJsonObject &drawing) {
            emit agent->hostToolRequested(id, "mako__project__apply", {{"expected_revision", qint64(project->revision())}, {"ink", drawing}});
        };
        const auto revision = project->revision();
        auto bad = generatedInk(); bad.insert("path", "/must-not-be-read.png"); send("path", bad);
        QTRY_COMPARE(results.size(), 1); QVERIFY(!results.last()[1].toJsonObject().value("ok").toBool());
        bad = generatedInk(); bad.insert("boundsMm", QJsonArray{0,0,1e10,1e10}); send("huge", bad);
        QTRY_COMPARE(results.size(), 2); QVERIFY(!results.last()[1].toJsonObject().value("ok").toBool());
        bad = generatedInk(); bad.insert("strokes", QJsonArray{QJsonObject{{"points", QJsonArray{QJsonArray{1,1,2}}}}}); send("bad-points", bad);
        QTRY_COMPARE(results.size(), 3); QVERIFY(!results.last()[1].toJsonObject().value("ok").toBool());
        QCOMPARE(project->revision(), revision); QVERIFY(project->sceneObjects().isEmpty());
        QVERIFY(ink->create(QRectF(0,0,20,10), 254));
        QVERIFY(ink->drawing()->beginStroke(1, {{5,5}, 1}, Qt::black, 1)); QVERIFY(ink->drawing()->endStroke(1));
        QVERIFY(ink->modified()); send("draft", generatedInk()); QTRY_COMPARE(results.size(), 4);
        QCOMPARE(results.last()[1].toJsonObject().value("error").toObject().value("code"), "unsaved_ink");
        QVERIFY(!ink->create(QRectF(0,0,10,10), 254)); QVERIFY(!ink->open("another-source"));
        QCOMPARE(ink->previewDrawing()->strokes().size(), 1);
        QVERIFY(app.createProject("Other ink context", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        QVERIFY(app.ink() != ink); QVERIFY(!app.ink()->active());
        send("background", generatedInk()); QTRY_COMPARE(results.size(), 5);
        QCOMPARE(results.last()[1].toJsonObject().value("error").toObject().value("code"), "inactive_context");
        QVERIFY(app.activateProject(context)); QCOMPARE(app.ink(), ink); QVERIFY(ink->modified());
        QVERIFY(ink->undo()); QVERIFY(!ink->modified()); QVERIFY(ink->redo()); QVERIFY(ink->modified());
        QVERIFY(ink->clear()); QVERIFY(!ink->modified()); QVERIFY(ink->undo()); QVERIFY(ink->modified());
        QVERIFY(project->renameProject("external revision")); QTRY_VERIFY(!project->busy());
        QVERIFY(!ink->editable()); QVERIFY(ink->modified()); QVERIFY(!ink->save());
        QVERIFY(!ink->error().isEmpty()); QCOMPARE(ink->previewDrawing()->strokes().size(), 1);
        QVERIFY(ink->discard()); QVERIFY(!ink->active()); QVERIFY(!ink->modified());
    }

    void realCoreNameplateTextCreateEditAndCam()
    {
        ScenarioProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir; AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "nameplate-model", "fake-nameplate-key", false));
        QVERIFY(app.createProject("Agent nameplate", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        QJsonObject original;
        const auto textObject = [&] {
            for (const auto &value : app.project()->sceneObjects()) {
                auto object = QJsonObject::fromVariantMap(value.toMap());
                if (object.value("kind") == "text") {
                    object.remove("fontSource");
                    // Scene display aliases are rebuilt from the SDK outline after reopening.
                    if (object.value("pathData") != object.value("outlineD")) return QJsonObject{};
                    object.remove("pathData");
                    return object;
                }
            }
            return QJsonObject{};
        };
        provider.toolCount = 5;
        provider.script = [&](int index) {
            const auto revision = qint64(app.project()->revision());
            if (index == 0) return call("mako__project__apply", {{"expected_revision", revision}, {"text", "MAKER"}});
            if (index == 1) { original = textObject(); return call("mako__project__scene"); }
            if (index == 2 || index == 3) return call("mako__project__apply", {{"expected_revision", revision},
                {"object_id", original.value("id")}, {"text", "HELLO"}});
            if (index == 6) return call("mako__cam__generate", {{"expected_revision", revision},
                {"kind", "nameplate"}, {"scope", "whole_project"}});
            return call("mako__project__history", {{"expected_revision", revision}, {"action", "save"}});
        };
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(app.agent()->submit(QStringLiteral("在当前二维铭牌工程添加 MAKER，再改成 HELLO，保存可编辑文字。")));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 20000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(results.size(), 5); QCOMPARE(provider.requests.size(), 6);
        for (const auto &row : results) QVERIFY2(row[1].toJsonObject().value("ok").toBool(), QJsonDocument(row[1].toJsonObject()).toJson().constData());
        const auto edited = textObject();
        for (const auto index : {0, 2, 3}) {
            const auto facts = results[index][1].toJsonObject().value("content").toObject();
            QCOMPARE(facts.value("object_id"), edited.value("id"));
            QCOMPARE(facts.value("text"), index == 0 ? QJsonValue("MAKER") : QJsonValue("HELLO"));
            QCOMPARE(facts.value("operation"), index == 0 ? QJsonValue("created") : index == 2 ? QJsonValue("updated") : QJsonValue("unchanged"));
            QCOMPARE(facts.value("object_count").toInt(), 1);
            QVERIFY(!facts.contains("outlineD")); QVERIFY(!facts.contains("scene"));
        }
        QCOMPARE(results[2][1].toJsonObject().value("content").toObject().value("revision"),
            results[3][1].toJsonObject().value("content").toObject().value("revision"));
        QCOMPARE(original.value("content"), "MAKER"); QCOMPARE(edited.value("content"), "HELLO");
        QCOMPARE(edited.value("id"), original.value("id")); QCOMPARE(edited.value("transform"), original.value("transform"));
        QCOMPARE(edited.value("fontRef"), original.value("fontRef"));
        QVERIFY(!edited.value("fontRef").toObject().value("assetHash").toString().isEmpty());
        QVERIFY(!edited.value("outlineD").toString().isEmpty());
        QVERIFY(edited.value("outlineD") != original.value("outlineD"));
        QVERIFY(!app.project()->dirty());
        cavo::project::MakerSdkAdapter reopened(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
        QVERIFY(reopened.openProject(app.project()->projectRoot()).ok);
        const auto saved = reopened.snapshot().payload.value("scene").toObject().value("objects").toArray().first();
        QCOMPARE(saved, edited);
        app.project()->undo(); QTRY_VERIFY(!app.project()->busy()); QCOMPARE(textObject(), original);
        app.project()->redo(); QTRY_VERIFY(!app.project()->busy()); QCOMPARE(textObject(), edited);
        app.updateText(edited.value("id").toString(), "MANUAL"); QTRY_VERIFY(!app.project()->busy());
        QCOMPARE(textObject().value("content"), "MANUAL");
        app.project()->undo(); QTRY_VERIFY(!app.project()->busy()); QCOMPARE(textObject(), edited);
        QVERIFY(!app.layout()->locked());
        QCOMPARE(app.project()->sceneObjects().size(), 1);
        const auto sourceRevision = app.project()->revision();
        provider.toolCount = 7;
        QVERIFY(app.agent()->submit(QStringLiteral("直接为当前文字生成铭牌加工预览。")));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 20000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(results.size(), 6); QVERIFY(results.last()[1].toJsonObject().value("ok").toBool());
        QCOMPARE(app.process()->state(), "ready"); QVERIFY(!app.process()->physicalMachine());
        QVERIFY(QFile::exists(app.process()->jobPath()));
        QCOMPARE(app.process()->plan().value("sourceRevision").toULongLong(), app.project()->revision());
        QCOMPARE(app.project()->revision(), sourceRevision);
        QCOMPARE(app.project()->sceneObjects().size(), 1);
        bool engraved = false;
        for (const auto &value : app.process()->plan().value("operations").toList())
            engraved |= value.toMap().value("sourceObjectId") == edited.value("id").toString()
                && value.toMap().value("mode") == "engraveFill";
        QVERIFY(engraved);
    }

    void surfaceTextUpdatesStayOnBoundSurface()
    {
        QTemporaryDir dir; AppController app;
        const auto root = dir.filePath("box"); QVERIFY(copyExample("lidded-storage-box", root));
        QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(root)));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy() && !app.scene3d()->loading());
        QString front;
        for (const auto &value : app.project()->space3d().value("nodes").toArray()) {
            const auto node = value.toObject();
            if (node.value("extensions").toObject().value("furnitureRole") == "front") front = node.value("id").toString();
        }
        QVERIFY(!front.isEmpty()); app.scene3d()->selectNode(front); QVERIFY(app.scene3d()->beginSurfaceEdit());
        app.addText("BOUND"); QTRY_VERIFY(!app.project()->busy());
        QCOMPARE(app.scene3d()->surfaceObjects().size(), 1);
        auto unbound = QJsonObject::fromVariantMap(app.scene3d()->surfaceObjects().first().toMap());
        const auto boundId = unbound.value("id");
        unbound.remove("pathData"); unbound.remove("fontSource"); unbound.insert("id", "unbound-text");
        QVERIFY(app.project()->addObject(unbound)); QTRY_VERIFY(!app.project()->busy());
        const auto revision = app.project()->revision(); const auto objects = app.project()->sceneObjects();
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        emit app.agent()->hostToolRequested("outside", "mako__project__apply", {
            {"expected_revision", qint64(revision)}, {"object_id", "unbound-text"}, {"text", "WRONG"}});
        QTRY_COMPARE(results.size(), 1);
        QCOMPARE(results.last()[1].toJsonObject().value("error").toObject().value("code"), "unsupported_scope");
        QCOMPARE(app.project()->revision(), revision); QCOMPARE(app.project()->sceneObjects(), objects);
        emit app.agent()->hostToolRequested("bound", "mako__project__apply", {
            {"expected_revision", qint64(revision)}, {"object_id", boundId}, {"text", "EDITED"}});
        QTRY_COMPARE(results.size(), 2); QVERIFY(results.last()[1].toJsonObject().value("ok").toBool());
        QCOMPARE(app.scene3d()->surfaceObjects().first().toMap().value("content").toString(), "EDITED");
        QCOMPARE(app.project()->sceneObjects().last().toMap().value("content").toString(), "BOUND");
    }

    void realCoreRejectsScopeWidening_data()
    {
        QTest::addColumn<bool>("glass");
        QTest::newRow("2d-text") << false;
        QTest::newRow("glass-transform") << true;
    }

    void realCoreRejectsScopeWidening()
    {
        QFETCH(bool, glass);
        ScenarioProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir; AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "scope-model", "fake-scope-key", false));
        QString selected, sibling;
        if (glass) {
            const auto root = dir.filePath("glass"); QVERIFY(copyExample("glass-engraving", root));
            QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(root)));
            QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
            auto node = app.project()->space3d().value("nodes").toArray().first().toObject();
            selected = node.value("id").toString(); sibling = "sibling-point-node";
            node.insert("id", sibling);
            QVERIFY(app.project()->applyCommand("add3dNode", {{"node", node}})); QTRY_VERIFY(!app.project()->busy());
            app.scene3d()->selectNode(selected);
        } else {
            QVERIFY(app.createProject("Scope text", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
            app.addText("FIRST"); QTRY_VERIFY(!app.project()->busy());
            app.addText("SECOND"); QTRY_VERIFY(!app.project()->busy());
            QCOMPARE(app.project()->sceneObjects().size(), 2);
            selected = app.project()->sceneObjects()[0].toMap().value("id").toString();
            sibling = app.project()->sceneObjects()[1].toMap().value("id").toString();
            app.selectSceneObject(selected);
        }
        const auto before = app.project()->sceneObjects(); const auto before3d = app.project()->space3d();
        const auto revision = app.project()->revision(); provider.toolCount = 2;
        bool rejectionPreservedProject = false;
        provider.script = [&](int index) {
            if (index == 1) {
                rejectionPreservedProject = app.project()->revision() == revision && app.project()->sceneObjects() == before
                    && app.project()->space3d() == before3d;
                if (glass) return call("mako__project__apply", {{"expected_revision", qint64(revision)}, {"edits", QJsonArray{
                    QJsonObject{{"kind", "set3dNodeTransform"}, {"id", selected},
                        {"localTransform", QJsonArray{1,0,0,0,0,1,0,0,0,0,1,0,1,0,0,1}}}}}});
                return call("mako__project__apply", {{"expected_revision", qint64(revision)}, {"object_id", selected}, {"text", "RECOVERED"}});
            }
            // A late UI selection change must not expand the submitted turn's scope.
            if (glass) {
                app.scene3d()->selectNode(sibling);
                return call("mako__project__apply", {{"expected_revision", qint64(revision)}, {"edits", QJsonArray{
                    QJsonObject{{"kind", "set3dNodeTransform"}, {"id", sibling},
                        {"localTransform", QJsonArray{1,0,0,0,0,1,0,0,0,0,1,0,1,0,0,1}}}}}});
            }
            app.selectSceneObject(sibling);
            return call("mako__project__apply", {{"expected_revision", qint64(revision)}, {"object_id", sibling}, {"text", "WRONG TARGET"}});
        };
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(app.agent()->submit(QStringLiteral("只修改我发送时选中的对象。")));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 20000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(results.size(), 2);
        QCOMPARE(results.first()[1].toJsonObject().value("error").toObject().value("code"), "unsupported_scope");
        const auto response = QJsonDocument(provider.requests[1].value("messages").toArray()).toJson();
        QVERIFY(response.contains("permission_denied")); QVERIFY(response.contains("unsupported_scope"));
        QVERIFY(rejectionPreservedProject); QVERIFY(results.last()[1].toJsonObject().value("ok").toBool());
        QVERIFY(app.project()->revision() > revision);
        if (glass) {
            const auto nodes = app.project()->space3d().value("nodes").toArray();
            QCOMPARE(nodes[1], before3d.value("nodes").toArray()[1]);
            QVERIFY(nodes[0] != before3d.value("nodes").toArray()[0]);
        } else {
            QCOMPARE(app.project()->sceneObjects()[1], before[1]);
            QCOMPARE(app.project()->sceneObjects()[0].toMap().value("content").toString(), "RECOVERED");
        }
    }
};

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setApplicationName("cavo-scenario-test-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
    QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    if (qEnvironmentVariableIsEmpty("CAVO_MAKO_CORE_LIBRARY"))
        qputenv("CAVO_MAKO_CORE_LIBRARY", CAVO_REAL_MAKO_LIBRARY);
    const auto config = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const auto data = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    AgentScenarioTests tests;
    const auto result = QTest::qExec(&tests, argc, argv);
    QDir(config).removeRecursively(); if (data != config) QDir(data).removeRecursively();
    return result;
}
#include "agent_scenario_tests.moc"
