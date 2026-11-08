#include "app/agent/mako_worker.h"
#include "app/canvas/batch_canvas.h"
#include "app/community/community_service.h"
#include "app/layout/layout_session.h"
#include "app/process/process_session.h"
#include "app/project/project_session.h"
#include "app/project/maker_sdk_adapter.h"

#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSignalSpy>
#include <QSGNode>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

using cavo::project::MakerSdkPort;
using cavo::project::PortResult;

class FakeMcpServer final : public QObject {
public:
    struct Request {
        QJsonObject body;
        QHash<QByteArray, QByteArray> headers;
    };

    explicit FakeMcpServer(QObject *parent = nullptr) : QObject(parent)
    {
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (auto *socket = m_server.nextPendingConnection()) {
                m_buffers.insert(socket, {});
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    m_buffers[socket].append(socket->readAll());
                    consumeRequest(socket);
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        m_listening = m_server.listen(QHostAddress::LocalHost, 0);
    }

    [[nodiscard]] bool listening() const { return m_listening; }
    [[nodiscard]] QUrl url() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/mcp").arg(m_server.serverPort()));
    }
    [[nodiscard]] qsizetype requestCount() const { return m_requests.size(); }
    [[nodiscard]] Request request(qsizetype index) const { return m_requests.at(index); }

private:
    void consumeRequest(QTcpSocket *socket)
    {
        auto &bytes = m_buffers[socket];
        const auto headerEnd = bytes.indexOf("\r\n\r\n");
        if (headerEnd < 0)
            return;
        const auto headerLines = bytes.left(headerEnd).split('\n');
        QHash<QByteArray, QByteArray> headers;
        for (const auto &rawLine : headerLines.mid(1)) {
            const auto line = rawLine.trimmed();
            const auto separator = line.indexOf(':');
            if (separator > 0)
                headers.insert(line.left(separator).trimmed().toLower(),
                               line.mid(separator + 1).trimmed());
        }
        bool lengthOk = false;
        const auto contentLength = headers.value("content-length").toLongLong(&lengthOk);
        if (!lengthOk || bytes.size() < headerEnd + 4 + contentLength)
            return;
        const auto bodyBytes = bytes.mid(headerEnd + 4, contentLength);
        const auto body = QJsonDocument::fromJson(bodyBytes).object();
        m_requests.append({body, headers});
        m_buffers.remove(socket);
        respond(socket, body);
    }

    void respond(QTcpSocket *socket, const QJsonObject &request)
    {
        const auto method = request.value(QStringLiteral("method")).toString();
        if (method == QStringLiteral("notifications/initialized")) {
            socket->write("HTTP/1.1 202 Accepted\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
            return;
        }

        QJsonObject response{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                             {QStringLiteral("id"), request.value(QStringLiteral("id"))}};
        QByteArray extraHeader;
        if (method == QStringLiteral("initialize")) {
            response.insert(QStringLiteral("result"),
                            QJsonObject{{QStringLiteral("protocolVersion"), QStringLiteral("2025-11-25")},
                                        {QStringLiteral("capabilities"),
                                         QJsonObject{{QStringLiteral("tools"), QJsonObject{}}}},
                                        {QStringLiteral("serverInfo"),
                                         QJsonObject{{QStringLiteral("name"), QStringLiteral("fake-community")},
                                                     {QStringLiteral("version"), QStringLiteral("1")}}}});
            extraHeader = "Mcp-Session-Id: community-test-session\r\n";
        } else {
            const auto params = request.value(QStringLiteral("params")).toObject();
            const auto tool = params.value(QStringLiteral("name")).toString();
            QJsonObject payload;
            if (tool == QStringLiteral("work.list")) {
                payload = {{QStringLiteral("items"), QJsonArray{
                    QJsonObject{{QStringLiteral("work_id"), QStringLiteral("work-1")},
                                {QStringLiteral("title"), QStringLiteral("真实铭牌")},
                                {QStringLiteral("publisher_user_id"), QStringLiteral("user-1")}}}}};
            } else if (tool == QStringLiteral("work.get")) {
                payload = {{QStringLiteral("work_id"), QStringLiteral("work-1")},
                           {QStringLiteral("title"), QStringLiteral("真实铭牌")},
                           {QStringLiteral("description"), QStringLiteral("detail")},
                           {QStringLiteral("artifacts"), QJsonArray{}}};
            } else if (tool == QStringLiteral("work.publish")) {
                payload = {{QStringLiteral("work_id"), QStringLiteral("published-1")}};
            }
            response.insert(QStringLiteral("result"),
                            QJsonObject{{QStringLiteral("structuredContent"), payload},
                                        {QStringLiteral("isError"), false}});
        }

        const auto json = QJsonDocument(response).toJson(QJsonDocument::Compact);
        const auto event = QByteArray("event: message\ndata: ") + json + "\n\n";
        const auto headers = QByteArray("HTTP/1.1 200 OK\r\n") + extraHeader
            + "Content-Type: text/event-stream\r\nContent-Length: "
            + QByteArray::number(event.size()) + "\r\nConnection: close\r\n\r\n";
        socket->write(headers + event);
        socket->disconnectFromHost();
    }

    QTcpServer m_server;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QList<Request> m_requests;
    bool m_listening = false;
};

class FakeMakerSdkPort final : public MakerSdkPort {
public:
    bool available() const override { return true; }
    QString providerName() const override { return QStringLiteral("test-maker-sdk"); }
    std::uint32_t abiVersion() const override { return 1; }

    PortResult createProject(const QString &) override
    {
        revision = 1;
        return PortResult::success({{QStringLiteral("revision"), static_cast<qint64>(revision)}});
    }

    PortResult applyCommands(std::uint64_t expectedRevision, const QJsonObject &) override
    {
        if (expectedRevision != revision)
            return PortResult::failure(QStringLiteral("revision_conflict"), QStringLiteral("conflict"));
        ++revision;
        return PortResult::success({{QStringLiteral("revision"), static_cast<qint64>(revision)}});
    }

    PortResult snapshot() override { return PortResult::success(); }

    PortResult checkProject() override
    {
        return PortResult::success({{QStringLiteral("revision"), static_cast<qint64>(revision)},
                                    {QStringLiteral("state"), QStringLiteral("unchanged")},
                                    {QStringLiteral("workspaceBaseToken"), QString(71, QLatin1Char('a'))}});
    }

    PortResult refreshProject(std::uint64_t expectedRevision,
                              const QString &workspaceBaseToken) override
    {
        if (expectedRevision != revision || workspaceBaseToken.isEmpty())
            return PortResult::failure(QStringLiteral("revision_conflict"), QStringLiteral("conflict"));
        ++revision;
        return PortResult::success({{QStringLiteral("revision"), static_cast<qint64>(revision)},
                                    {QStringLiteral("changed"), true},
                                    {QStringLiteral("workspaceToken"), workspaceBaseToken}});
    }

    PortResult saveProject(std::uint64_t expectedRevision) override
    {
        if (expectedRevision != revision)
            return PortResult::failure(QStringLiteral("revision_conflict"), QStringLiteral("conflict"));
        return PortResult::success({{QStringLiteral("revision"), static_cast<qint64>(revision)},
                                    {QStringLiteral("dirty"), false}});
    }

    PortResult checkoutProject(std::uint64_t expectedRevision) override
    {
        if (expectedRevision != revision)
            return PortResult::failure(QStringLiteral("revision_conflict"), QStringLiteral("conflict"));
        return PortResult::success({{QStringLiteral("revision"), static_cast<qint64>(revision)},
                                    {QStringLiteral("workspaceBaseToken"), QString(71, QLatin1Char('b'))}});
    }

    PortResult startCam(std::uint64_t expectedRevision, const QJsonObject &) override
    {
        if (expectedRevision != revision)
            return PortResult::failure(QStringLiteral("revision_conflict"), QStringLiteral("conflict"));
        camRunning = true;
        return PortResult::success({{QStringLiteral("state"), QStringLiteral("running")}});
    }

    PortResult pollCam() override
    {
        if (!camRunning)
            return PortResult::failure(QStringLiteral("no_task"), QStringLiteral("no task"));
        camRunning = false;
        return PortResult::success({{QStringLiteral("state"), QStringLiteral("succeeded")},
                                    {QStringLiteral("planId"), QStringLiteral("plan-1")},
                                    {QStringLiteral("planHash"), QString(64, QLatin1Char('a'))},
                                    {QStringLiteral("physicalMachine"), false},
                                    {QStringLiteral("validation"), QStringLiteral("virtual-runtime-only")}});
    }

    PortResult cancelCam() override { camRunning = false; return PortResult::success(); }

    PortResult startExportArchive(const QString &) override { return PortResult::success(); }
    PortResult startImportArchive(const QString &, const QString &) override { return PortResult::success(); }
    PortResult pollArchive() override
    {
        return PortResult::success({{QStringLiteral("state"), QStringLiteral("succeeded")},
                                    {QStringLiteral("operation"), QStringLiteral("exportArchive")}});
    }
    PortResult cancelArchive() override { return PortResult::success(); }

    std::uint64_t revision = 0;
    bool camRunning = false;
};

class SessionTests final : public QObject {
    Q_OBJECT

private slots:
    void projectRevisionIsMonotonic();
    void unavailablePortNeverReportsSuccess();
    void layoutRequiresPhotoCalibrationAndMaterial();
    void materialMoveInvalidatesLock();
    void camBecomesStaleAfterInvalidation();
    void canvasNodeCountIsIndependentOfMaterialCount();
    void communityUsesStatefulMcpSession();
    void manualAndAiEditsShareOneProjectRevision();
    void makoHostToolsRegisterThroughRealLibrary();
    void makerSdkCreatesAndReadsRealProject();
    void makerSdkGeneratesVirtualCam();
    void makerSdkRoundTripsArchive();
};

void SessionTests::projectRevisionIsMonotonic()
{
    cavo::project::ProjectSession session(std::make_unique<FakeMakerSdkPort>());
    QVERIFY(session.createProject(QStringLiteral("/tmp/nameplate")));
    QTRY_COMPARE(session.revision(), 1ULL);
    QVERIFY(session.applyCommand(QStringLiteral("object.add")));
    QTRY_COMPARE(session.revision(), 2ULL);
    QVERIFY(session.dirty());
}

void SessionTests::unavailablePortNeverReportsSuccess()
{
    cavo::project::ProjectSession session(std::make_unique<cavo::project::UnavailableMakerSdkPort>());
    QSignalSpy failure(&session, &cavo::project::ProjectSession::commandFailed);
    QVERIFY(!session.createProject(QStringLiteral("/tmp/nameplate")));
    QCOMPARE(session.revision(), 0ULL);
    QCOMPARE(failure.size(), 1);
    QCOMPARE(failure.first().first().toString(), QStringLiteral("sdk_unavailable"));
}

void SessionTests::layoutRequiresPhotoCalibrationAndMaterial()
{
    cavo::layout::LayoutSession layout;
    QVERIFY(!layout.canLock());
    layout.addMaterial();
    QVERIFY(!layout.canLock());
    layout.setPhoto(QStringLiteral("camera-a / workspace-a"), false);
    QVERIFY(!layout.canLock());
    layout.setPhoto(QStringLiteral("camera-a / workspace-a"), true);
    QVERIFY(layout.canLock());
    layout.confirmPlacement();
    QVERIFY(layout.locked());
}

void SessionTests::materialMoveInvalidatesLock()
{
    cavo::layout::LayoutSession layout;
    layout.addMaterial();
    layout.setPhoto(QStringLiteral("camera-a"), true);
    layout.confirmPlacement();
    QVERIFY(layout.locked());
    layout.unlockPlacement();
    QVERIFY(!layout.locked());
    QVERIFY(layout.moveMaterial(0, 2.0, 3.0));
}

void SessionTests::camBecomesStaleAfterInvalidation()
{
    cavo::process::ProcessSession process;
    process.markReady(QStringLiteral("plan-1"), QString(64, QLatin1Char('a')), true,
                      QStringLiteral("physical-profile-v1"));
    QVERIFY(process.canStart());
    process.invalidate(QStringLiteral("project changed"));
    QVERIFY(process.stale());
    QVERIFY(!process.canStart());
}

class TestBatchCanvas final : public cavo::canvas::BatchCanvas {
public:
    using BatchCanvas::updatePaintNode;
};

void SessionTests::canvasNodeCountIsIndependentOfMaterialCount()
{
    TestBatchCanvas canvas;
    canvas.setWidth(1000);
    canvas.setHeight(700);

    QVariantList one{{QVariantMap{{QStringLiteral("x"), 20.0}, {QStringLiteral("y"), 20.0},
                                  {QStringLiteral("width"), 80.0}, {QStringLiteral("height"), 40.0}}}};
    canvas.setMaterialRects(one);
    auto *oneNode = canvas.updatePaintNode(nullptr, nullptr);
    const auto oneCount = oneNode->childCount();
    delete oneNode;

    QVariantList many;
    for (int index = 0; index < 500; ++index) {
        many.append(QVariantMap{{QStringLiteral("x"), (index % 10) * 35.0},
                                {QStringLiteral("y"), (index / 10) * 5.0},
                                {QStringLiteral("width"), 30.0},
                                {QStringLiteral("height"), 4.0}});
    }
    canvas.setMaterialRects(many);
    auto *manyNode = canvas.updatePaintNode(nullptr, nullptr);
    const auto manyCount = manyNode->childCount();
    delete manyNode;

    QCOMPARE(oneCount, 3);
    QCOMPARE(manyCount, oneCount);
}

void SessionTests::communityUsesStatefulMcpSession()
{
    FakeMcpServer server;
    QVERIFY(server.listening());
    cavo::community::CommunityService community;
    community.setEndpoint(server.url().toString());
    community.setAccessToken(QStringLiteral("test-access-token"));

    community.listWorks(0, 12);
    QTRY_COMPARE_WITH_TIMEOUT(community.state(), QStringLiteral("ready"), 5000);
    QCOMPARE(community.works().size(), 1);
    QCOMPARE(community.works().first().toMap().value(QStringLiteral("work_id")).toString(),
             QStringLiteral("work-1"));
    QCOMPARE(server.requestCount(), 3);

    const auto initialize = server.request(0);
    QCOMPARE(initialize.body.value(QStringLiteral("method")).toString(), QStringLiteral("initialize"));
    QCOMPARE(initialize.body.value(QStringLiteral("params")).toObject()
                 .value(QStringLiteral("protocolVersion")).toString(),
             QStringLiteral("2025-11-25"));
    const auto initialized = server.request(1);
    QCOMPARE(initialized.body.value(QStringLiteral("method")).toString(),
             QStringLiteral("notifications/initialized"));
    QCOMPARE(initialized.headers.value("mcp-session-id"), QByteArray("community-test-session"));
    QCOMPARE(initialized.headers.value("mcp-protocol-version"), QByteArray("2025-11-25"));
    const auto list = server.request(2);
    QCOMPARE(list.body.value(QStringLiteral("params")).toObject()
                 .value(QStringLiteral("name")).toString(),
             QStringLiteral("work.list"));
    QCOMPARE(list.headers.value("mcp-session-id"), QByteArray("community-test-session"));

    community.getWork(QStringLiteral("work-1"));
    QTRY_COMPARE_WITH_TIMEOUT(server.requestCount(), 4, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(community.workDetail().value(QStringLiteral("work_id")).toString(),
                              QStringLiteral("work-1"), 5000);

    const QVariantList artifacts{QVariantMap{{QStringLiteral("url"), QStringLiteral("https://assets.invalid/project.cavo")},
                                             {QStringLiteral("kind"), QStringLiteral("project")},
                                             {QStringLiteral("sha256"), QString(64, QLatin1Char('a'))},
                                             {QStringLiteral("size_bytes"), 128},
                                             {QStringLiteral("format_version"), 1}}};
    community.publishWork(QStringLiteral("真实铭牌"), QStringLiteral("published"), artifacts,
                          QStringLiteral("client-publish-1"));
    QTRY_COMPARE_WITH_TIMEOUT(community.lastPublishedWorkId(), QStringLiteral("published-1"), 5000);
    QCOMPARE(server.requestCount(), 5);
    const auto publishArguments = server.request(4).body.value(QStringLiteral("params")).toObject()
                                      .value(QStringLiteral("arguments")).toObject();
    QCOMPARE(publishArguments.value(QStringLiteral("token")).toString(),
             QStringLiteral("test-access-token"));
    QCOMPARE(publishArguments.value(QStringLiteral("client_publish_id")).toString(),
             QStringLiteral("client-publish-1"));
}

void SessionTests::manualAndAiEditsShareOneProjectRevision()
{
    cavo::project::ProjectSession session(std::make_unique<FakeMakerSdkPort>());
    QVERIFY(session.createProject(QStringLiteral("/tmp/shared-project")));
    QTRY_COMPARE(session.revision(), 1ULL);
    QVERIFY(session.applyCommand(QStringLiteral("addObject")));
    QTRY_COMPARE(session.revision(), 2ULL);

    QSignalSpy hostFinished(&session, &cavo::project::ProjectSession::hostOperationFinished);
    QVERIFY(session.applyHostEdits(QStringLiteral("host-request-1"), 2,
                                   QJsonArray{QJsonObject{{QStringLiteral("kind"),
                                                          QStringLiteral("deleteObjects")},
                                                         {QStringLiteral("ids"),
                                                          QJsonArray{QStringLiteral("object-1")}}}}));
    QTRY_COMPARE(session.revision(), 3ULL);
    QTRY_COMPARE(hostFinished.size(), 1);
    QCOMPARE(hostFinished.first().at(0).toString(), QStringLiteral("host-request-1"));
    QCOMPARE(hostFinished.first().at(1).toBool(), true);
}

void SessionTests::makoHostToolsRegisterThroughRealLibrary()
{
    const QString libraryPath = QString::fromUtf8(CAVO_TEST_MAKO_LIBRARY);
    if (!QFileInfo::exists(libraryPath))
        QSKIP("mako-core debug library is not built");
    QTemporaryDir taskDirectory;
    QTemporaryDir workspaceDirectory;
    QVERIFY(taskDirectory.isValid());
    QVERIFY(workspaceDirectory.isValid());
    QJsonObject tool{{QStringLiteral("name"), QStringLiteral("mako__studio__status")},
                     {QStringLiteral("description"), QStringLiteral("Read status")},
                     {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                     {QStringLiteral("effect"), QStringLiteral("read_only")},
                     {QStringLiteral("timeout_ms"), 5000}};
    QJsonObject manifest{{QStringLiteral("schema_version"), 1},
                         {QStringLiteral("provider"), QStringLiteral("mako-tools")},
                         {QStringLiteral("tools"), QJsonArray{tool}}};
    cavo::agent::MakoWorker worker({libraryPath, taskDirectory.path(), workspaceDirectory.path(), manifest});
    QSignalSpy ready(&worker, &cavo::agent::MakoWorker::ready);
    QSignalSpy failed(&worker, &cavo::agent::MakoWorker::failed);
    const auto previousKey = qgetenv("MAKO_API_KEY");
    qputenv("MAKO_API_KEY", "local-contract-test-key");
    worker.initializeRuntime();
    if (previousKey.isNull())
        qunsetenv("MAKO_API_KEY");
    else
        qputenv("MAKO_API_KEY", previousKey);
    QCOMPARE(failed.size(), 0);
    QCOMPARE(ready.size(), 1);
    worker.close();
}

void SessionTests::makerSdkCreatesAndReadsRealProject()
{
    const QString libraryPath = QString::fromUtf8(CAVO_TEST_MAKER_LIBRARY);
    if (!QFileInfo::exists(libraryPath))
        QSKIP("maker-sdk release library is not built");
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    cavo::project::MakerSdkAdapter adapter(libraryPath);
    QVERIFY2(adapter.available(), qPrintable(adapter.providerName()));
    QCOMPARE(adapter.abiVersion() >> 16, 1U);
    const auto created = adapter.createProject(directory.path() + QStringLiteral("/project"));
    QVERIFY2(created.ok, qPrintable(created.message));
    QCOMPARE(created.payload.value(QStringLiteral("schemaVersion")).toInt(), 1);
    QCOMPARE(created.payload.value(QStringLiteral("revision")).toInt(), 1);
    const auto scene = adapter.snapshot();
    QVERIFY2(scene.ok, qPrintable(scene.message));
    QCOMPARE(scene.payload.value(QStringLiteral("schemaVersion")).toInt(), 1);
    QCOMPARE(scene.payload.value(QStringLiteral("revision")).toInt(), 1);
    QVERIFY(scene.payload.value(QStringLiteral("scene")).isObject());
}

void SessionTests::makerSdkGeneratesVirtualCam()
{
    const QString libraryPath = QString::fromUtf8(CAVO_TEST_MAKER_LIBRARY);
    if (!QFileInfo::exists(libraryPath))
        QSKIP("maker-sdk release library is not built");
    QTemporaryDir directory;
    cavo::project::MakerSdkAdapter adapter(libraryPath);
    QVERIFY(adapter.createProject(directory.path() + QStringLiteral("/cam-project")).ok);
    QJsonObject object{{QStringLiteral("id"), QStringLiteral("border")},
                       {QStringLiteral("layerId"), QStringLiteral("layer-default")},
                       {QStringLiteral("name"), QStringLiteral("border")},
                       {QStringLiteral("transform"), QJsonArray{1.0, 0.0, 0.0, 1.0, 20.0, 20.0}},
                       {QStringLiteral("output"), true},
                       {QStringLiteral("kind"), QStringLiteral("path")},
                       {QStringLiteral("d"), QStringLiteral("M0 0 L80 0 L80 40 L0 40 Z")},
                       {QStringLiteral("fillRule"), QStringLiteral("nonzero")},
                       {QStringLiteral("laser"), QJsonObject{{QStringLiteral("mode"), QStringLiteral("cut")},
                                                             {QStringLiteral("powerPercent"), 20.0},
                                                             {QStringLiteral("feedMmMin"), 800.0},
                                                             {QStringLiteral("repeat"), 1},
                                                             {QStringLiteral("airAssist"), false}}}};
    const auto applied = adapter.applyCommands(1, {{QStringLiteral("edits"), QJsonArray{
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("addObject")},
                    {QStringLiteral("object"), object}}}}});
    QVERIFY2(applied.ok, qPrintable(applied.message));
    QCOMPARE(applied.payload.value(QStringLiteral("revision")).toInt(), 2);
    const auto started = adapter.startCam(2, {{QStringLiteral("profileId"), QStringLiteral("cavo-virtual-c-v1")},
                                               {QStringLiteral("profileVersion"), QStringLiteral("1")}});
    QVERIFY2(started.ok, qPrintable(started.message));
    cavo::project::PortResult polled;
    for (int attempt = 0; attempt < 1000; ++attempt) {
        polled = adapter.pollCam();
        QVERIFY2(polled.ok, qPrintable(polled.message));
        if (polled.payload.value(QStringLiteral("state")).toString() != QStringLiteral("running"))
            break;
        QTest::qWait(1);
    }
    QCOMPARE(polled.payload.value(QStringLiteral("state")).toString(), QStringLiteral("succeeded"));
    QCOMPARE(polled.payload.value(QStringLiteral("physicalMachine")).toBool(), false);
    QCOMPARE(polled.payload.value(QStringLiteral("validation")).toString(),
             QStringLiteral("virtual-runtime-only"));
    QVERIFY(polled.payload.value(QStringLiteral("planHash")).toString().startsWith(QStringLiteral("sha256:")));
}

void SessionTests::makerSdkRoundTripsArchive()
{
    const QString libraryPath = QString::fromUtf8(CAVO_TEST_MAKER_LIBRARY);
    if (!QFileInfo::exists(libraryPath))
        QSKIP("maker-sdk release library is not built");
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    cavo::project::MakerSdkAdapter adapter(libraryPath);
    const auto projectRoot = directory.path() + QStringLiteral("/source");
    QVERIFY(adapter.createProject(projectRoot).ok);
    QJsonObject object{{QStringLiteral("id"), QStringLiteral("archive-border")},
                       {QStringLiteral("layerId"), QStringLiteral("layer-default")},
                       {QStringLiteral("name"), QStringLiteral("archive-border")},
                       {QStringLiteral("transform"), QJsonArray{1.0, 0.0, 0.0, 1.0, 0.0, 0.0}},
                       {QStringLiteral("output"), true},
                       {QStringLiteral("kind"), QStringLiteral("path")},
                       {QStringLiteral("d"), QStringLiteral("M0 0 L10 0 L10 10 Z")},
                       {QStringLiteral("fillRule"), QStringLiteral("nonzero")},
                       {QStringLiteral("laser"), QJsonObject{{QStringLiteral("mode"), QStringLiteral("cut")},
                                                             {QStringLiteral("powerPercent"), 20.0},
                                                             {QStringLiteral("feedMmMin"), 800.0},
                                                             {QStringLiteral("repeat"), 1},
                                                             {QStringLiteral("airAssist"), false}}}};
    QVERIFY(adapter.applyCommands(1, {{QStringLiteral("edits"), QJsonArray{
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("addObject")},
                    {QStringLiteral("object"), object}}}}}).ok);
    QVERIFY(adapter.saveProject(2).ok);

    const auto archive = directory.path() + QStringLiteral("/shared.cavo");
    QVERIFY(adapter.startExportArchive(archive).ok);
    PortResult exportResult;
    for (int attempt = 0; attempt < 5000; ++attempt) {
        exportResult = adapter.pollArchive();
        QVERIFY2(exportResult.ok, qPrintable(exportResult.message));
        if (exportResult.payload.value(QStringLiteral("state")).toString()
            == QStringLiteral("succeeded"))
            break;
        QTest::qWait(1);
    }
    QCOMPARE(exportResult.payload.value(QStringLiteral("sha256")).toString().size(), 64);
    QVERIFY(QFileInfo(archive).size() > 0);

    const auto importedRoot = directory.path() + QStringLiteral("/imported");
    QVERIFY(adapter.startImportArchive(archive, importedRoot).ok);
    PortResult importResult;
    for (int attempt = 0; attempt < 5000; ++attempt) {
        importResult = adapter.pollArchive();
        QVERIFY2(importResult.ok, qPrintable(importResult.message));
        if (importResult.payload.value(QStringLiteral("state")).toString()
            == QStringLiteral("succeeded"))
            break;
        QTest::qWait(1);
    }
    QCOMPARE(importResult.payload.value(QStringLiteral("root")).toString(), importedRoot);
    const auto imported = adapter.snapshot();
    QVERIFY2(imported.ok, qPrintable(imported.message));
    QCOMPARE(imported.payload.value(QStringLiteral("revision")).toInt(), 1);
    QCOMPARE(imported.payload.value(QStringLiteral("scene")).toObject()
                 .value(QStringLiteral("objects")).toArray().size(), 1);
}

QTEST_MAIN(SessionTests)
#include "session_tests.moc"
