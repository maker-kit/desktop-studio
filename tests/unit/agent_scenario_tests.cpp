#include "app/shell/app_controller.h"
#include "app/project/maker_sdk_adapter.h"
#include "app/agent/agent_tool_manifest.h"

#include <QDirIterator>
#include <QGuiApplication>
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
