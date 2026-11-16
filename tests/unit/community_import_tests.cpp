#include "app/shell/app_controller.h"
#include "app/project/maker_sdk_adapter.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QSignalSpy>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

using cavo::shell::AppController;

namespace {
QByteArray triangleGlb(const QJsonObject &extra = {})
{
    QByteArray binary;
    QDataStream data(&binary, QIODevice::WriteOnly);
    data.setByteOrder(QDataStream::LittleEndian);
    data.setFloatingPointPrecision(QDataStream::SinglePrecision);
    for (float v : {0.f, 0.f, 0.f, .01f, 0.f, 0.f, 0.f, .02f, .03f}) data << v;
    data << quint16(0) << quint16(1) << quint16(2) << quint16(0);
    QByteArray json = R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":44}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}],"nodes":[{"mesh":0}],"scenes":[{"nodes":[0]}],"scene":0})";
    if (!extra.isEmpty()) {
        auto document = QJsonDocument::fromJson(json).object();
        for (auto it = extra.begin(); it != extra.end(); ++it) document.insert(it.key(), it.value());
        json = QJsonDocument(document).toJson(QJsonDocument::Compact);
    }
    while (json.size() % 4) json.append(' ');
    QByteArray glb;
    QDataStream stream(&glb, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("glTF", 4);
    stream << quint32(2) << quint32(28 + json.size() + binary.size());
    stream << quint32(json.size()) << quint32(0x4e4f534a);
    stream.writeRawData(json.constData(), json.size());
    stream << quint32(binary.size()) << quint32(0x004e4942);
    stream.writeRawData(binary.constData(), binary.size());
    return glb;
}

class ModelServer : public QObject {
public:
    ModelServer()
    {
        server.listen(QHostAddress::LocalHost);
        connect(&server, &QTcpServer::newConnection, this, [this] {
            while (auto *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] { receive(socket); });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }
    QString url(const QString &path = {}) const
    { return QString("http://127.0.0.1:%1").arg(server.serverPort()) + path; }
    QVariantMap artifact(const QString &kind = "model", const QString &mime = "model/gltf-binary") const
    {
        return {{"kind", kind}, {"mime_type", mime},
            {"url", "cavo-object:owners/" + QString(64, 'a') + "/" + QString(32, 'b')},
            {"size_bytes", bytes.size()},
            {"sha256", QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())}};
    }
    void release() { if (held) send(held, delivered.isEmpty() ? bytes : delivered); held.clear(); }
    QTcpServer server;
    QJsonObject detail;
    QByteArray bytes = triangleGlb(), delivered;
    QString ticketMethod = "GET";
    bool hold = false;
    int tickets = 0, downloads = 0;
    QPointer<QTcpSocket> held;
private:
    static void send(QTcpSocket *socket, const QByteArray &bytes)
    {
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nMcp-Session-Id: model-test\r\nContent-Length: "
            + QByteArray::number(bytes.size()) + "\r\nConnection: close\r\n\r\n" + bytes);
        socket->disconnectFromHost();
    }
    void receive(QTcpSocket *socket)
    {
        auto &buffer = buffers[socket]; buffer += socket->readAll();
        const auto end = buffer.indexOf("\r\n\r\n"); if (end < 0) return;
        qint64 length = 0;
        for (const auto &line : buffer.left(end).split('\n'))
            if (line.toLower().startsWith("content-length:")) length = line.mid(15).trimmed().toLongLong();
        if (buffer.size() < end + 4 + length) return;
        const auto path = buffer.split(' ').value(1);
        const auto request = QJsonDocument::fromJson(buffer.mid(end + 4, length)).object();
        buffers.remove(socket);
        if (path == "/model") {
            ++downloads;
            if (hold) held = socket; else send(socket, delivered.isEmpty() ? bytes : delivered);
            return;
        }
        QJsonObject response;
        if (path == "/v1/files/downloads") {
            ++tickets;
            response = {{"method", ticketMethod}, {"url", url("/model")}};
        } else {
            const auto method = request.value("method").toString();
            if (method == "notifications/initialized") { send(socket, {}); return; }
            const QJsonObject result = method == "initialize"
                ? QJsonObject{{"protocolVersion", "2025-11-25"}}
                : QJsonObject{{"structuredContent", detail}};
            response = {{"jsonrpc", "2.0"}, {"id", request.value("id")}, {"result", result}};
        }
        send(socket, QJsonDocument(response).toJson(QJsonDocument::Compact));
    }
    QHash<QTcpSocket *, QByteArray> buffers;
};

QJsonObject modelWork(const QVariantMap &model)
{
    auto thumbnail = model; thumbnail.insert("kind", "thumbnail"); thumbnail.insert("mime_type", "image/png");
    return {{"work_id", "model"}, {"title", "Triangle"}, {"support", "asset"},
        {"artifacts", QJsonArray{QJsonObject::fromVariantMap(model), QJsonObject::fromVariantMap(thumbnail)}}};
}
bool settled(AppController &app) { return !app.projectOpening() && !app.workflowBusy() && !app.project()->busy(); }
}

class CommunityImportTests : public QObject {
    Q_OBJECT
private slots:
    void modelDownloadImportSaveAndReopen_data();
    void modelDownloadImportSaveAndReopen();
    void failuresPreserveSource_data();
    void failuresPreserveSource();
    void archiveStillOpens();
};

void CommunityImportTests::modelDownloadImportSaveAndReopen_data()
{
    QTest::addColumn<bool>("geometryOnly");
    QTest::newRow("strict") << false;
    QTest::newRow("geometryOnly") << true;
}

void CommunityImportTests::modelDownloadImportSaveAndReopen()
{
    QFETCH(bool, geometryOnly);
    QTemporaryDir dir; ModelServer server; AppController app;
    if (geometryOnly) server.bytes = triangleGlb({{"extensionsUsed", QJsonArray{"KHR_materials_sheen"}},
        {"materials", QJsonArray{QJsonObject{{"extensions", QJsonObject{{"KHR_materials_sheen", QJsonObject{}}}}}}}});
    QVERIFY(server.server.isListening());
    QVERIFY(app.createProject("Original", dir.path())); QTRY_VERIFY(settled(app));
    auto *source = app.project(); app.addRectangle(); QTRY_VERIFY(!source->busy());
    const auto original = source->sceneObjects(); const auto revision = source->revision();
    server.detail = modelWork(server.artifact()); server.hold = true;
    app.community()->setEndpoint(server.url("/mcp")); app.assets()->setConfiguration(server.url(), "fixture");
    app.community()->getWork("model"); QTRY_VERIFY(app.community()->workDetailOpenable());
    QSignalSpy downloaded(app.assets(), &cavo::community::AssetService::artifactDownloaded);
    app.openSelectedCommunityWork(dir.filePath("imports"), geometryOnly ? "geometryOnly" : "strict");
    QTRY_VERIFY(!server.held.isNull());
    QVERIFY(app.workflowBusy()); QVERIFY(app.projectOpening()); QCOMPARE(app.project(), source);
    QCOMPARE(app.projectTabs().size(), 1); QVERIFY(!app.createProject("Blocked", dir.path()));
    // A later detail response cannot replace the artifact frozen for this import.
    server.detail = {{"work_id", "other"}};
    app.community()->getWork("other"); QTRY_COMPARE(app.community()->workDetail().value("work_id").toString(), "other");
    server.release(); QTRY_VERIFY_WITH_TIMEOUT(settled(app), 10000);
    QCOMPARE(app.projectTabs().size(), 2); QVERIFY(app.project() != source);
    QCOMPARE(server.tickets, 1); QCOMPARE(server.downloads, 1); QCOMPARE(downloaded.size(), 1);
    QVERIFY(!QFile::exists(downloaded[0][0].toString()));
    QVERIFY(!app.project()->dirty()); QVERIFY(app.project()->canUndo());
    const auto space = app.project()->space3d(); QVERIFY(!space.value("nodes").toArray().isEmpty());
    QCOMPARE(app.project()->gltfImportWarnings().isEmpty(), !geometryOnly);
    const auto root = app.project()->projectRoot();
    cavo::project::MakerSdkAdapter reopened(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    auto result = reopened.openProject(root); QVERIFY2(result.ok, qPrintable(result.message));
    result = reopened.snapshot(); QVERIFY(result.ok);
    QCOMPARE(result.payload.value("scene").toObject().value("space3d").toObject(), space);
    app.project()->undo(); QTRY_VERIFY(!app.project()->busy()); QVERIFY(app.project()->space3d().value("nodes").toArray().isEmpty());
    app.project()->redo(); QTRY_VERIFY(!app.project()->busy()); QCOMPARE(app.project()->space3d(), space);
    QCOMPARE(source->revision(), revision); QCOMPARE(source->sceneObjects(), original); QVERIFY(source->dirty());
}

void CommunityImportTests::failuresPreserveSource_data()
{
    QTest::addColumn<QString>("failure");
    for (const auto *name : {"digest", "size", "ticket", "sdk", "appearance", "required"}) QTest::newRow(name) << QString(name);
}

void CommunityImportTests::failuresPreserveSource()
{
    QFETCH(QString, failure);
    QTemporaryDir dir; ModelServer server; AppController app;
    QVERIFY(app.createProject("Original", dir.path())); QTRY_VERIFY(settled(app));
    auto *source = app.project(); app.addRectangle(); QTRY_VERIFY(!source->busy());
    const auto original = source->sceneObjects(); const auto revision = source->revision();
    if (failure == "sdk") server.bytes = "not a GLB";
    if (failure == "appearance" || failure == "required") {
        QJsonObject appearance{{"extensionsUsed", QJsonArray{"KHR_materials_sheen"}},
            {"materials", QJsonArray{QJsonObject{{"extensions", QJsonObject{{"KHR_materials_sheen", QJsonObject{}}}}}}}};
        if (failure == "required") appearance.insert("extensionsRequired", QJsonArray{"KHR_materials_sheen"});
        server.bytes = triangleGlb(appearance);
    }
    auto model = server.artifact();
    if (failure == "digest") server.delivered = QByteArray(server.bytes.size(), 'x');
    if (failure == "size") model.insert("size_bytes", server.bytes.size() + 1);
    if (failure == "ticket") server.ticketMethod = "PUT";
    server.detail = modelWork(model);
    app.community()->setEndpoint(server.url("/mcp")); app.assets()->setConfiguration(server.url(), "fixture");
    app.community()->getWork("model"); QTRY_VERIFY(app.community()->workDetailOpenable());
    app.openSelectedCommunityWork(dir.filePath("imports"), failure == "required" ? "geometryOnly" : "strict");
    QTRY_VERIFY_WITH_TIMEOUT(settled(app), 10000);
    QCOMPARE(app.project(), source); QCOMPARE(app.projectTabs().size(), 1);
    QCOMPARE(source->revision(), revision); QCOMPARE(source->sceneObjects(), original); QVERIFY(source->dirty());
    QVERIFY(!app.toast().isEmpty()); QVERIFY(!app.toast().contains("已校验、导入并保存"));
    QTRY_VERIFY(QDir(dir.filePath("imports")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
    if (failure == "sdk") QVERIFY2(app.toast() != "无法启动 SDK 模型导入", qPrintable(app.toast()));
}

void CommunityImportTests::archiveStillOpens()
{
    QTemporaryDir dir; ModelServer server; AppController app;
    cavo::project::MakerSdkAdapter source(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    auto result = source.createProject(dir.filePath("archive-source")); QVERIFY(result.ok);
    result = source.saveProject(result.payload.value("revision").toInteger(1)); QVERIFY(result.ok);
    const auto zip = dir.filePath("project.zip"); QVERIFY(source.startExportArchive(zip).ok);
    for (int attempt = 0; attempt < 2000; ++attempt) {
        result = source.pollArchive();
        const auto state = result.payload.value("state").toString();
        if (!result.ok || (state != "running" && state != "queued")) break;
        QTest::qWait(5);
    }
    QVERIFY2(result.ok && result.payload.value("state") == "succeeded", qPrintable(result.message));
    QFile file(zip); QVERIFY(file.open(QIODevice::ReadOnly)); server.bytes = file.readAll();
    auto artifact = server.artifact("project", "application/zip"); artifact.insert("format_version", result.payload.value("formatVersion").toInt());
    server.detail = {{"work_id", "archive"}, {"support", "editable"}, {"artifacts", QJsonArray{QJsonObject::fromVariantMap(artifact)}}};
    app.community()->setEndpoint(server.url("/mcp")); app.assets()->setConfiguration(server.url(), "fixture");
    app.community()->getWork("archive"); QTRY_VERIFY(app.community()->workDetailOpenable());
    app.openSelectedCommunityWork(dir.filePath("imports")); QTRY_VERIFY_WITH_TIMEOUT(settled(app), 10000);
    QCOMPARE(app.projectTabs().size(), 1); QVERIFY(app.project()->revision() > 0);
    QVERIFY(!app.project()->dirty()); QVERIFY(app.project()->projectRoot().startsWith(dir.filePath("imports/")));
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv); QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("CavoTest");
    QCoreApplication::setApplicationName("community-import-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
    QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    qputenv("CAVO_MAKER_SDK_LIBRARY", CAVO_TEST_MAKER_LIBRARY);
    CommunityImportTests tests; return QTest::qExec(&tests, argc, argv);
}
#include "community_import_tests.moc"
