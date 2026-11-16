#include "app/shell/app_controller.h"
#include "app/project/maker_sdk_adapter.h"
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

using cavo::shell::AppController;
namespace {
QJsonObject readObject(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject{};
}
QJsonObject tableParams()
{
    const auto scene = readObject(QStringLiteral(CAVO_DEFAULT_EXAMPLES_ROOT) + "/desk-chair/scene.json");
    return scene.value("space3d").toObject().value("definitions").toArray().first().toObject()
        .value("extensions").toObject().value("generator").toObject().value("params").toObject();
}
class ToolProvider : public QTcpServer {
public:
    QList<QJsonObject> requests;
    QJsonObject arguments;
    bool callTool = true;
    ToolProvider() {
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
                    requests.append(QJsonDocument::fromJson(bytes->mid(split + 4, length)).object());
                    const bool first = callTool && requests.size() == 1;
                    QJsonObject delta;
                    if (first) delta.insert("tool_calls", QJsonArray{QJsonObject{{"index", 0}, {"id", "call-table"},
                        {"type", "function"}, {"function", QJsonObject{{"name", "mako__furniture__generate"},
                        {"arguments", QString::fromUtf8(QJsonDocument(arguments).toJson(QJsonDocument::Compact))}}}}});
                    else delta.insert("content", "SDK table completed");
                    const auto frame = QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{{"index", 0},
                        {"delta", delta}, {"finish_reason", first ? "tool_calls" : "stop"}}}}}).toJson(QJsonDocument::Compact);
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
}

class AgentProjectTests : public QObject {
    Q_OBJECT
private slots:
    void greetingWithPopulatedProjectAndFullManifest() {
        ToolProvider provider; provider.callTool = false;
        QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir;
        AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "fake-tool-model", "fake-tool-key", false));
        QVERIFY(app.createProject("Chat table", dir.path()));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        QVERIFY(app.project()->generateFurniture(app.project()->revision(), tableParams()));
        QTRY_VERIFY(!app.project()->busy());
        QVERIFY(app.agent()->submit(QStringLiteral("你好")));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 15000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(provider.requests.size(), 1);
        QVERIFY(provider.requests.first().value("tools").toArray().size() >= 14);
    }
    void realCoreToolLoopChangesSavedTable() {
        ToolProvider provider;
        QVERIFY2(provider.listen(QHostAddress::LocalHost), qPrintable(provider.errorString()));
        QTemporaryDir dir;
        AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "fake-tool-model", "fake-tool-key", false));
        QVERIFY(app.createProject("Chat table", dir.path()));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        auto params = tableParams(); QVERIFY(!params.isEmpty()); params.insert("tableLengthMm", 1250);
        provider.arguments = {{"expected_revision", qint64(app.project()->revision())}, {"scope", "whole_project"}, {"params", params}};
        QSignalSpy tools(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(app.agent()->submit("Generate the whole table using these supplied dimensions."));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 15000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(provider.requests.size(), 2);
        QCOMPARE(tools.size(), 1);
        QVERIFY(tools.first().at(1).toJsonObject().value("ok").toBool());
        const auto result = tools.first().at(1).toJsonObject().value("content").toObject();
        QCOMPARE(result.value("revision"), result.value("scene_revision"));
        QCOMPARE(app.scene3d()->furnitureParams().value("tableLengthMm").toInt(), 1250);
        QCOMPARE(app.project()->sceneObjects().size(), 5);
        QCOMPARE(app.agent()->messages().last().toMap().value("text").toString(), "SDK table completed");
        bool sawResult = false;
        bool sawCall = false;
        for (const auto &value : provider.requests.last().value("messages").toArray()) {
            const auto message = value.toObject();
            if (message.value("role") == "assistant") {
                for (const auto &call : message.value("tool_calls").toArray()) {
                    const auto object = call.toObject();
                    if (object.value("id") == "call-table"
                        && object.value("function").toObject().value("name") == "mako__furniture__generate") sawCall = true;
                }
            }
            if (message.value("role") == "tool" && message.value("tool_call_id") == "call-table"
                && QJsonDocument(message).toJson(QJsonDocument::Compact).contains("1250")) sawResult = true;
        }
        QVERIFY(sawCall);
        QVERIFY(sawResult);
        QCOMPARE(app.agent()->toolSteps().size(), 1);
        QCOMPARE(app.agent()->toolSteps().first().toMap().value("state").toString(), "done");
        const auto expectedScene = app.project()->space3d();
        QVERIFY(app.project()->saveProject()); QTRY_VERIFY(!app.project()->busy());
        cavo::project::MakerSdkAdapter reopened(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
        QVERIFY(reopened.openProject(app.project()->projectRoot()).ok);
        QCOMPARE(reopened.snapshot().payload.value("scene").toObject().value("space3d").toObject(), expectedScene);
    }
    void scopedToolsHistoryCamAndContextIsolation() {
        QTemporaryDir dir;
        AppController app;
        QVERIFY(app.createProject("Tool table", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        auto *agent = app.agent(); auto *project = app.project();
        QSignalSpy results(agent, &cavo::agent::AgentSession::toolCompletionRequested);
        int next = 0;
        const auto call = [&](const QString &tool, QJsonObject args) {
            args.insert("expected_revision", qint64(project->revision()));
            emit agent->hostToolRequested(QString::number(++next), tool, args);
        };
        call("mako__furniture__generate", {{"scope", "whole_project"}, {"params", tableParams()}});
        QTRY_COMPARE(results.size(), 1); QVERIFY(results.last().at(1).toJsonObject().value("ok").toBool());
        const auto original = app.scene3d()->furnitureParams();
        const auto revision = project->revision();
        call("mako__furniture__generate", {{"scope", "selected_part"}, {"params", QJsonObject{{"tableLengthMm", 1250}}}});
        QTRY_COMPARE(results.size(), 2); QVERIFY(!results.last().at(1).toJsonObject().value("ok").toBool());
        QCOMPARE(project->revision(), revision);
        emit agent->hostToolRequested("stale", "mako__furniture__generate", {{"expected_revision", qint64(revision - 1)}, {"scope", "whole_project"}, {"params", tableParams()}});
        QTRY_COMPARE(results.size(), 3); QCOMPARE(results.last().at(1).toJsonObject().value("error").toObject().value("code"), "revision_conflict");
        call("mako__furniture__generate", {{"scope", "whole_project"}, {"params", QJsonObject{{"tableLengthMm", 1250}}}});
        QTRY_COMPARE(results.size(), 4); QCOMPARE(app.scene3d()->furnitureParams().value("tableLengthMm").toInt(), 1250);
        call("mako__project__history", {{"action", "undo"}}); QTRY_COMPARE(results.size(), 5); QCOMPARE(app.scene3d()->furnitureParams(), original);
        call("mako__project__history", {{"action", "redo"}}); QTRY_COMPARE(results.size(), 6); QCOMPARE(app.scene3d()->furnitureParams().value("tableLengthMm").toInt(), 1250);
        call("mako__scene__view", {{"mode", "layout"}}); QTRY_COMPARE(results.size(), 7); QCOMPARE(app.scene3d()->viewMode(), "layout");
        call("mako__cam__generate", {{"kind", "table_router"}, {"scope", "whole_project"}});
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 8, 15000);
        QVERIFY2(results.last().at(1).toJsonObject().value("ok").toBool(), QJsonDocument(results.last().at(1).toJsonObject()).toJson().constData());
        QCOMPARE(app.process()->state(), "ready"); QVERIFY(app.process()->jobPath().isEmpty()); QVERIFY(!app.process()->physicalMachine());
        call("mako__cam__edit", {{"action", "return_to_edit"}}); QTRY_COMPARE(results.size(), 9); QVERIFY(app.process()->stale());
        call("mako__furniture__generate", {{"scope", "whole_project"}, {"params", QJsonObject{{"tableLengthMm", 1260}}}});
        QTRY_COMPARE(results.size(), 10); QVERIFY(app.process()->stale());
        const auto oldRevision = project->revision();
        QVERIFY(app.createProject("Other context", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        const auto otherRevision = app.project()->revision();
        call("mako__project__history", {{"action", "undo"}}); QTRY_COMPARE(results.size(), 11);
        QCOMPARE(results.last().at(1).toJsonObject().value("error").toObject().value("code"), "inactive_context");
        QCOMPARE(project->revision(), oldRevision); QCOMPARE(app.project()->revision(), otherRevision);
    }
    void structuredBoxUsesSdkAndVirtualJob() {
        QTemporaryDir dir;
        AppController app;
        QVERIFY(app.createProject("SDK box", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        const auto request = readObject(QStringLiteral(CAVO_TEST_MAKER_SDK_ROOT) + "/contracts/fixtures/control-v1/generate-finger-joint-box.json");
        QVERIFY(request.value("design").isObject());
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        emit app.agent()->hostToolRequested("box", "mako__furniture__generate", {{"expected_revision", qint64(app.project()->revision())}, {"scope", "whole_project"}, {"design", request.value("design")}});
        QTRY_COMPARE(results.size(), 1); QVERIFY2(results.last().at(1).toJsonObject().value("ok").toBool(), qPrintable(app.project()->statusMessage()));
        QCOMPARE(app.project()->sceneObjects().size(), 5);
        const auto generated = app.project()->space3d();
        QCOMPARE(generated.value("definitions").toArray().size(), 5);
        QCOMPARE(app.scene3d()->furnitureKind(), "finger-joint-box");
        QVERIFY(app.scene3d()->furnitureParams().value("virtualLaserCut").canConvert<QVariantMap>());
        emit app.agent()->hostToolRequested("box-cam", "mako__cam__generate", {{"expected_revision", qint64(app.project()->revision())}, {"scope", "whole_project"}, {"kind", "box_virtual"}});
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 2, 15000);
        QVERIFY2(results.last().at(1).toJsonObject().value("ok").toBool(), QJsonDocument(results.last().at(1).toJsonObject()).toJson().constData());
        QCOMPARE(app.process()->state(), "ready"); QVERIFY(QFile::exists(app.process()->jobPath()));
        QVERIFY(!app.process()->physicalMachine()); QCOMPARE(app.process()->validation(), "virtual-runtime-only");
        QVERIFY(app.process()->plan().contains("panelProcess"));
        app.startJob(); QVERIFY(!app.workflowBusy());
    }
};

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setApplicationName("cavo-agent-test-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
    qputenv("CAVO_MAKO_CORE_LIBRARY", CAVO_REAL_MAKO_LIBRARY);
    const auto config = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const auto data = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    AgentProjectTests tests;
    const auto result = QTest::qExec(&tests, argc, argv);
    QDir(config).removeRecursively(); if (data != config) QDir(data).removeRecursively();
    return result;
}
#include "agent_project_tests.moc"
