#include "app/shell/app_controller.h"
#include "app/project/maker_sdk_adapter.h"
#include "app/agent/agent_tool_manifest.h"

#include <QDirIterator>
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
    int toolCount = 0;
    std::function<QJsonObject(int)> script;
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
                    const auto index = requests.size();
                    requests.append(QJsonDocument::fromJson(bytes->mid(split + 4, length)).object());
                    QJsonObject delta;
                    const bool tool = index < toolCount;
                    if (tool) {
                        const auto call = script(index);
                        delta.insert("tool_calls", QJsonArray{QJsonObject{{"index", 0}, {"id", "scenario-" + QString::number(index)},
                            {"type", "function"}, {"function", QJsonObject{{"name", call.value("name")},
                            {"arguments", QString::fromUtf8(QJsonDocument(call.value("arguments").toObject()).toJson(QJsonDocument::Compact))}}}}});
                    } else delta.insert("content", "Authoritative scenario completed");
                    const auto frame = QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{{"index", 0},
                        {"delta", delta}, {"finish_reason", tool ? "tool_calls" : "stop"}}}}}).toJson(QJsonDocument::Compact);
                    const auto body = "data: " + frame + "\n\ndata: [DONE]\n\n";
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nContent-Length: "
                        + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    socket->disconnectFromHost();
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
        provider.toolCount = 5;
        provider.script = [&](int index) {
            const auto revision = qint64(app.project()->revision());
            if (index == 0) return call("mako__studio__status");
            if (index == 1) return call("mako__project__apply", {{"expected_revision", revision}, {"edits", QJsonArray{
                QJsonObject{{"kind", "set3dNodeTransform"}, {"id", "mountain-instance"}, {"localTransform", matrix}}}}});
            if (index == 2) return call("mako__cam__generate", {{"expected_revision", revision}, {"kind", "glass_points"},
                {"scope", "whole_project"}, {"node_id", "mountain-instance"}});
            if (index == 3) {
                const auto data = QString::fromUtf8(QJsonDocument(provider.requests.last()).toJson());
                const auto key = QRegularExpression("key=([a-f0-9]{64})").match(data).captured(1);
                return call("mako__core__detail_get", {{"key", key}, {"offset", 0}, {"limit", 32}});
            }
            return call("mako__project__history", {{"expected_revision", revision}, {"action", "save"}});
        };
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(app.agent()->submit(QStringLiteral("把当前玻璃山景缩到八成，生成内雕软件预览并保存工程。")));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 20000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(results.size(), 4); QCOMPARE(provider.requests.size(), 6);
        for (const auto &row : results) QVERIFY2(row.at(1).toJsonObject().value("ok").toBool(), QJsonDocument(row.at(1).toJsonObject()).toJson().constData());
        const auto hostTools = cavo::agent::studioToolManifest().value("tools").toArray();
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
        bool sawRealPlan = false;
        for (const auto &value : provider.requests[3].value("messages").toArray()) {
            const auto message = value.toObject();
            if (message.value("role") == "tool" && message.value("tool_call_id") == "scenario-2")
            {
                sawRealPlan = QJsonDocument(message).toJson().contains(plan.value("planHash").toString().toUtf8());
            }
        }
        QVERIFY(sawRealPlan);
        bool sawDetailPage = false;
        for (const auto &value : provider.requests[4].value("messages").toArray()) {
            const auto message = value.toObject();
            if (message.value("role") == "tool" && message.value("tool_call_id") == "scenario-3") {
                const auto page = QJsonDocument::fromJson(message.value("content").toString().toUtf8()).object();
                sawDetailPage = page.value("applied_bytes").toInt() == 32 && !page.value("eof").toBool();
            }
        }
        QVERIFY(sawDetailPage);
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
};

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setApplicationName("cavo-scenario-test-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
    QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    qputenv("CAVO_MAKO_CORE_LIBRARY", CAVO_REAL_MAKO_LIBRARY);
    const auto config = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const auto data = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    AgentScenarioTests tests;
    const auto result = QTest::qExec(&tests, argc, argv);
    QDir(config).removeRecursively(); if (data != config) QDir(data).removeRecursively();
    return result;
}
#include "agent_scenario_tests.moc"
