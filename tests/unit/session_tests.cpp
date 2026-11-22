#include "app/agent/mako_worker.h"
#include "app/canvas/batch_canvas.h"
#include "app/canvas/artwork_fill.h"
#include "app/canvas/inline_text_input.h"
#include <QQuickWindow>
#include <QInputMethodEvent>
#include "app/community/asset_service.h"
#include "app/community/community_service.h"
#include "app/device/device_session.h"
#include "app/layout/layout_session.h"
#include "app/process/process_session.h"
#include "app/project/project_session.h"
#include "app/project/maker_sdk_adapter.h"
#include "app/shell/app_controller.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QScopeGuard>
#include <QSaveFile>
#include <QSignalSpy>
#include <QSGNode>
#include <QSGGeometryNode>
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

class FakeAssetServer final : public QObject {
public:
    struct Request {
        QByteArray method;
        QByteArray path;
        QByteArray body;
        QHash<QByteArray, QByteArray> headers;
    };

    explicit FakeAssetServer(QObject *parent = nullptr) : QObject(parent)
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
    [[nodiscard]] QString baseUrl() const
    {
        return QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort());
    }
    [[nodiscard]] qsizetype requestCount() const { return m_requests.size(); }
    [[nodiscard]] Request request(qsizetype index) const { return m_requests.at(index); }
    [[nodiscard]] QByteArray uploadedBytes() const { return m_uploadedBytes; }
    [[nodiscard]] QJsonObject completedPhoto() const { return m_completedPhoto; }
    void setDownloadBytes(QByteArray bytes) { m_downloadBytes = std::move(bytes); }

private:
    void consumeRequest(QTcpSocket *socket)
    {
        auto &bytes = m_buffers[socket];
        const auto headerEnd = bytes.indexOf("\r\n\r\n");
        if (headerEnd < 0)
            return;
        const auto lines = bytes.left(headerEnd).split('\n');
        const auto requestParts = lines.value(0).trimmed().split(' ');
        if (requestParts.size() < 2)
            return;
        QHash<QByteArray, QByteArray> headers;
        for (const auto &rawLine : lines.mid(1)) {
            const auto line = rawLine.trimmed();
            const auto separator = line.indexOf(':');
            if (separator > 0)
                headers.insert(line.left(separator).trimmed().toLower(),
                               line.mid(separator + 1).trimmed());
        }
        bool lengthOk = false;
        auto contentLength = headers.value("content-length").toLongLong(&lengthOk);
        if (!lengthOk)
            contentLength = 0;
        if (bytes.size() < headerEnd + 4 + contentLength)
            return;
        const auto body = bytes.mid(headerEnd + 4, contentLength);
        const Request request{requestParts.at(0), requestParts.at(1), body, headers};
        m_requests.append(request);
        m_buffers.remove(socket);
        respond(socket, request);
    }

    void respond(QTcpSocket *socket, const Request &request)
    {
        if (request.method == "POST" && request.path == "/v1/files/uploads") {
            writeJson(socket, {{QStringLiteral("object_key"), QStringLiteral("objects/uploaded-1")},
                               {QStringLiteral("method"), QStringLiteral("PUT")},
                               {QStringLiteral("url"), baseUrl() + QStringLiteral("/objects/uploaded-1")},
                               {QStringLiteral("headers"),
                                QJsonObject{{QStringLiteral("Content-Type"),
                                             QStringLiteral("application/x-cavo-project")}}},
                               {QStringLiteral("expires_at"), QStringLiteral("2026-11-08T12:00:00Z")}});
            return;
        }
        if (request.method == "PUT" && request.path == "/objects/uploaded-1") {
            m_uploadedBytes = request.body;
            if (m_downloadBytes.isEmpty())
                m_downloadBytes = request.body;
            writeJson(socket, {});
            return;
        }
        if (request.method == "POST" && request.path == "/v1/files/downloads") {
            writeJson(socket, {{QStringLiteral("method"), QStringLiteral("GET")},
                               {QStringLiteral("url"), baseUrl() + QStringLiteral("/objects/download")},
                               {QStringLiteral("expires_at"), QStringLiteral("2026-11-08T12:00:00Z")}});
            return;
        }
        if (request.method == "GET" && request.path == "/objects/download") {
            writeResponse(socket, QByteArray("application/octet-stream"), m_downloadBytes);
            return;
        }
        if (request.method == "POST" && request.path == "/v1/photos/complete") {
            m_completedPhoto = QJsonDocument::fromJson(request.body).object();
            auto response = m_completedPhoto;
            response.insert(QStringLiteral("status"), QStringLiteral("ready"));
            writeJson(socket, response);
            return;
        }
        writeResponse(socket, QByteArray("application/json"), QByteArray("{}"), 404,
                      QByteArray("Not Found"));
    }

    void writeJson(QTcpSocket *socket, const QJsonObject &body)
    {
        writeResponse(socket, QByteArray("application/json"),
                      QJsonDocument(body).toJson(QJsonDocument::Compact));
    }

    void writeResponse(QTcpSocket *socket, const QByteArray &contentType, const QByteArray &body,
                       int status = 200, const QByteArray &reason = QByteArray("OK"))
    {
        const auto headers = QByteArray("HTTP/1.1 ") + QByteArray::number(status) + " " + reason
            + "\r\nContent-Type: " + contentType + "\r\nContent-Length: "
            + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n";
        socket->write(headers + body);
        socket->disconnectFromHost();
    }

    QTcpServer m_server;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QList<Request> m_requests;
    QByteArray m_uploadedBytes;
    QByteArray m_downloadBytes;
    QJsonObject m_completedPhoto;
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
        objects = {};
        return PortResult::success({{QStringLiteral("revision"), static_cast<qint64>(revision)}});
    }

    PortResult applyCommands(std::uint64_t expectedRevision, const QJsonObject &batch) override
    {
        if (expectedRevision != revision)
            return PortResult::failure(QStringLiteral("revision_conflict"), QStringLiteral("conflict"));
        // Mirror the maker-sdk scene so derived views (layout plates) read back the
        // same authoritative objects a real SDK would return in its snapshot.
        for (const auto &value : batch.value(QStringLiteral("edits")).toArray()) {
            const auto edit = value.toObject();
            const auto kind = edit.value(QStringLiteral("kind")).toString();
            if (kind == QStringLiteral("addObject")) {
                objects.append(edit.value(QStringLiteral("object")).toObject());
            } else if (kind == QStringLiteral("deleteObjects")) {
                const auto ids = edit.value(QStringLiteral("ids")).toArray();
                QStringList toRemove;
                for (const auto &id : ids)
                    toRemove.append(id.toString());
                for (int index = objects.size() - 1; index >= 0; --index) {
                    if (toRemove.contains(objects.at(index).toObject()
                                              .value(QStringLiteral("id")).toString()))
                        objects.removeAt(index);
                }
            } else if (kind == QStringLiteral("translateObjects")) {
                const auto ids = edit.value(QStringLiteral("ids")).toArray();
                QStringList targets;
                for (const auto &id : ids)
                    targets.append(id.toString());
                const auto dx = edit.value(QStringLiteral("dxMm")).toDouble();
                const auto dy = edit.value(QStringLiteral("dyMm")).toDouble();
                for (int index = 0; index < objects.size(); ++index) {
                    auto object = objects.at(index).toObject();
                    if (!targets.contains(object.value(QStringLiteral("id")).toString()))
                        continue;
                    auto transform = object.value(QStringLiteral("transform")).toArray();
                    if (transform.size() == 6) {
                        transform[4] = transform.at(4).toDouble() + dx;
                        transform[5] = transform.at(5).toDouble() + dy;
                        object.insert(QStringLiteral("transform"), transform);
                        objects[index] = object;
                    }
                }
            }
        }
        lastBatch = batch;
        ++revision;
        return PortResult::success({{QStringLiteral("revision"), static_cast<qint64>(revision)}});
    }

    PortResult snapshot() override
    {
        return PortResult::success(
            {{QStringLiteral("scene"), QJsonObject{{QStringLiteral("objects"), objects}}}});
    }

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
    QJsonObject lastBatch;
    QJsonArray objects;
};

class SessionTests final : public QObject {
    Q_OBJECT

private slots:
    void objectBorderUsesSdkGeometryHistoryAndIndependentCam();
    void borderStylesUseSdkPathsAndRetainDesign();
    void makerSdkPersistsTitleAndPortableCover();
    void projectCoverRejectsLateCaptureAndKeepsSuccessfulSave();
    void projectLibrarySurvivesRestartAndRelocation();
    void existingDirectoryOpenPreservesCurrentOnFailure();
    void projectRevisionIsMonotonic();
    void newProjectValidationPreservesCurrentProject();
    void unavailablePortNeverReportsSuccess();
    void layoutRequiresPhotoCalibrationAndMaterial();
    void materialMoveInvalidatesLock();
    void camBecomesStaleAfterInvalidation();
    void canvasNodeCountIsIndependentOfMaterialCount();
    void patternFillPreservesVisualStyleAndHoles();
    void canvasRendersSceneAndCamBatches();
    void canvasSelectsAndMovesSceneObject();
    void canvasHandlePreviewCancelsAndCommits();
    void communityUsesStatefulMcpSession();
    void assetServiceTransfersVerifiedArtifacts();
    void appControllerDownloadsVerifiedPhotoBackground();
    void appControllerInvalidatesPlacementAcrossProjects();
    void appControllerCamRecoversAndGeneratesRoundedNameplate();
    void appControllerRejectsInvalidLocalArchive();
    void realIotCameraAndJobFlow();
    void deviceJobFlowFollowsAuthoritativeStates();
    void manualAndAiEditsShareOneProjectRevision();
    void projectSessionReplacesObjectAtomically();
    void artworkPreservesSelectionGeometryAndHistory();
    void makoHostToolsRegisterThroughRealLibrary();
    void makerSdkCreatesAndReadsRealProject();
    void makerSdkGeneratesVirtualCam();
    void makerSdkImportsTextAndImage();
    void makerSdkUpdatesTextWithoutLosingObjectProperties();
    void inlineTextPreviewUsesSdkLayoutAndOneTransaction();
    void makerSdkReplacesObjectTransform();
    void projectSessionSyncsManualAndAiScene();
    void makerSdkRoundTripsArchive();
    void archiveMetadataUsesCommittedFormatAndPreservesWarnings();
};

void SessionTests::objectBorderUsesSdkGeometryHistoryAndIndependentCam()
{
    QTemporaryDir directory;
    cavo::shell::AppController app;
    auto *project = app.project();
    QVERIFY(project->createProject(directory.filePath("border")));
    QTRY_VERIFY(!project->busy());
    QVERIFY(project->supportedBorderStyles().contains(QStringLiteral("solid")));
    QVariantMap design{{"style", QVariantMap{{"kind", "solid"}}}, {"paddingMm", 3.0},
                        {"output", false}, {"laser", QVariant()}};
    QVERIFY(!app.setSelectedBorder(design));
    app.addRectangle();
    QTRY_VERIFY(!project->busy());
    const auto id = app.selectedObjectId();
    app.addRectangle();
    QTRY_VERIFY(!project->busy());
    app.selectSceneObject(id);
    const auto before = project->sceneObjects();
    auto unsupported = design;
    unsupported["style"] = QVariantMap{{"kind", "unknown-style"}};
    QVERIFY(!app.setSelectedBorder(unsupported));
    QVERIFY(app.setSelectedBorder(design));
    QTRY_VERIFY(!project->busy());
    const auto withBorder = project->sceneObjects();
    const auto border = withBorder.first().toMap().value("border").toMap();
    QVERIFY(!border.value("pathD").toString().isEmpty());
    QVERIFY(!border.value("output").toBool());
    QVERIFY(border.value("laser").isNull());
    QCOMPARE(withBorder.size(), before.size());
    project->undo(); QTRY_VERIFY(!project->busy()); QCOMPARE(project->sceneObjects(), before);
    project->redo(); QTRY_VERIFY(!project->busy()); QCOMPARE(project->sceneObjects(), withBorder);
    const auto revision = project->revision();
    QVERIFY(app.setSelectedBorder(design));
    QCOMPARE(project->revision(), revision);
    QVERIFY(project->applyCommand(QStringLiteral("replacePath"),
        {{"id", id}, {"d", "M0 0 L60 0 L60 20 L0 20 Z"}, {"fillRule", "nonzero"}}));
    QTRY_VERIFY(!project->busy());
    const auto changed = project->sceneObjects().first().toMap();
    const auto linked = changed.value("border").toMap();
    QVERIFY(linked.value("pathD") != border.value("pathD"));
    QVERIFY(linked.value("sourceGeometryHash") != border.value("sourceGeometryHash"));
    QCOMPARE(linked.value("paddingMm").toDouble(), 3.0);
    QVERIFY(project->applyCommand(QStringLiteral("setObjectTransform"),
        {{"id", id}, {"transform", QJsonArray{-0.5, 0.1, 0.1, 0.6, 90, 70}}}));
    QTRY_VERIFY(!project->busy());
    class BorderCanvas : public cavo::canvas::BatchCanvas {
    public:
        using BatchCanvas::updatePaintNode;
    } canvas;
    canvas.setWidth(1200);
    canvas.setHeight(900);
    canvas.setSceneObjects({project->sceneObjects().first()});
    const QTransform transform(-0.5, 0.1, 0.1, 0.6, 90, 70);
    QCOMPARE(canvas.artworkBounds(), transform.mapRect(QRectF(-3, -3, 66, 26)).adjusted(-0.01, -0.01, 0.01, 0.01));
    const std::unique_ptr<QSGNode> render(canvas.updatePaintNode(nullptr, nullptr));
    auto *paths = static_cast<QSGGeometryNode *>(render->childAtIndex(1));
    QCOMPARE(paths->geometry()->vertexCount(), 16);
    const auto *vertices = paths->geometry()->vertexDataAsPoint2D();
    const QPointF origin(canvas.workspaceOriginX(), canvas.workspaceOriginY());
    const QList<QPointF> borderCorners{{-3, -3}, {63, -3}, {63, 23}, {-3, 23}};
    for (int i = 0; i < 8; ++i) {
        const auto expected = origin + transform.map(borderCorners[((i + 1) / 2) % 4]) * canvas.workspaceScale();
        QVERIFY(QLineF(QPointF(vertices[i].x, vertices[i].y), expected).length() < 0.001);
    }
    QVERIFY(project->saveProject()); QTRY_VERIFY(!project->busy());
    cavo::project::MakerSdkAdapter adapter(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    QVERIFY(adapter.openProject(project->projectRoot()).ok);
    QCOMPARE(adapter.snapshot().payload.value("scene").toObject().value("objects").toArray().first().toObject()
                 .value("border").toObject(), QJsonObject::fromVariantMap(project->sceneObjects().first().toMap().value("border").toMap()));
    auto generate = [&] {
        const auto snapshot = adapter.snapshot();
        auto result = adapter.startCam(snapshot.payload.value("revision").toInteger(),
            {{"profileId", "cavo-virtual-c-v1"}, {"profileVersion", "1"}, {"toleranceMm", 0.05},
             {"jobOutputPath", directory.filePath("border.gcode")}});
        if (!result.ok) return result;
        for (int attempt = 0; attempt < 1000; ++attempt) {
            result = adapter.pollCam();
            if (!result.ok || result.payload.value("state").toString() == QStringLiteral("succeeded")) return result;
            QTest::qWait(1);
        }
        return result;
    };
    auto cam = generate(); QVERIFY2(cam.ok, qPrintable(cam.message));
    QCOMPARE(cam.payload.value("state").toString(), QStringLiteral("succeeded"));
    for (const auto &operation : cam.payload.value("plan").toObject().value("operations").toArray())
        QVERIFY(operation.toObject().value("sourceComponent").toString() != QStringLiteral("border"));
    design["output"] = true;
    design["laser"] = QVariantMap{{"mode", "engraveLine"}, {"powerPercent", 12.5},
        {"feedMmMin", 1700}, {"repeat", 2}, {"airAssist", false}};
    QVERIFY(app.setSelectedBorder(design)); QTRY_VERIFY(!project->busy());
    QCOMPARE(project->sceneObjects().first().toMap().value("laser"), before.first().toMap().value("laser"));
    QVERIFY(project->saveProject()); QTRY_VERIFY(!project->busy());
    QVERIFY(adapter.openProject(project->projectRoot()).ok);
    cam = generate(); QVERIFY2(cam.ok, qPrintable(cam.message));
    QCOMPARE(cam.payload.value("state").toString(), QStringLiteral("succeeded"));
    int borderOperations = 0;
    for (const auto &value : cam.payload.value("plan").toObject().value("operations").toArray()) {
        const auto operation = value.toObject();
        if (operation.value("sourceComponent").toString() != QStringLiteral("border")) continue;
        ++borderOperations;
        QCOMPARE(operation.value("sourceObjectId").toString(), id);
        QCOMPARE(operation.value("mode").toString(), QStringLiteral("engraveLine"));
        QCOMPARE(operation.value("powerPercent").toDouble(), 12.5);
        QCOMPARE(operation.value("feedMmMin").toDouble(), 1700.0);
        QCOMPARE(operation.value("repeat").toInt(), 2);
    }
    QCOMPARE(borderOperations, 1);
    auto invalid = design;
    auto laser = design.value("laser").toMap();
    laser["mode"] = "raster";
    invalid["laser"] = laser;
    QVERIFY(!app.setSelectedBorder(invalid));
    laser["mode"] = "cut";
    design["laser"] = laser;
    QVERIFY(app.setSelectedBorder(design)); QTRY_VERIFY(!project->busy());
    QCOMPARE(project->sceneObjects().first().toMap().value("border").toMap()
                 .value("laser").toMap().value("mode").toString(), QStringLiteral("cut"));
    app.process()->markReady("test-plan", {}, false, "virtual-runtime-only");
    QVERIFY(!app.setSelectedBorder(design));
    QVERIFY(!app.removeSelectedBorder(id, project->revision(), project->projectRoot()));
    app.beginProcessEdit();
    const auto savedBorder = project->sceneObjects();
    QVERIFY(!app.removeSelectedBorder(id, project->revision() - 1, project->projectRoot()));
    QVERIFY(app.removeSelectedBorder(id, project->revision(), project->projectRoot()));
    QTRY_VERIFY(!project->busy());
    QVERIFY(project->sceneObjects().first().toMap().value("border").isNull());
    QCOMPARE(project->sceneObjects().size(), before.size());
    project->undo(); QTRY_VERIFY(!project->busy()); QCOMPARE(project->sceneObjects(), savedBorder);
    project->redo(); QTRY_VERIFY(!project->busy());
    QVERIFY(project->saveProject()); QTRY_VERIFY(!project->busy());
    QVERIFY(project->openProject(project->projectRoot())); QTRY_VERIFY(!project->busy());
    QVERIFY(project->sceneObjects().first().toMap().value("border").isNull());
    QVERIFY(project->supportedBorderStyles().contains(QStringLiteral("solid")));
}

void SessionTests::borderStylesUseSdkPathsAndRetainDesign()
{
    QTemporaryDir directory;
    cavo::shell::AppController app;
    auto *project = app.project();
    QVERIFY(project->createProject(directory.filePath("styles"))); QTRY_VERIFY(!project->busy());
    app.addRectangle(); QTRY_VERIFY(!project->busy());
    const auto id = app.selectedObjectId();
    QStringList supported = project->supportedBorderStyles();
    supported.sort();
    QCOMPARE(supported, (QStringList{"corners", "dash", "double", "scallop", "solid", "wave"}));
    int sourceWidth = 60;
    for (const auto &entry : app.borderPreviews()) {
        const auto item = entry.toMap();
        const auto kind = item.value("styleKind").toString();
        QVERIFY(supported.contains(kind));
        const auto style = item.value("style").toMap();
        QCOMPARE(style.value("kind").toString(), kind);
        QVariantMap design{{"style", style}, {"paddingMm", 3.0}, {"output", false}, {"laser", QVariant()}};
        QVERIFY(app.setSelectedBorder(design)); QTRY_VERIFY(!project->busy());
        const auto initial = project->sceneObjects();
        const auto border = initial.first().toMap().value("border").toMap();
        QCOMPARE(border.value("style").toMap(), style);
        const auto path = border.value("pathD").toString();
        QVERIFY(!path.isEmpty());
        QVERIFY(path != item.value("d").toString());
        QVERIFY(!border.value("output").toBool());
        QVERIFY(border.value("laser").isNull());
        const bool open = kind == QStringLiteral("dash") || kind == QStringLiteral("corners");
        if (open) QVERIFY(!path.contains('Z'));
        if (kind == QStringLiteral("dash")) QVERIFY(path.count('M') > 4);
        if (kind == QStringLiteral("corners")) QCOMPARE(path.count('M'), 4);
        if (kind == QStringLiteral("double")) QCOMPARE(path.count('Z'), 2);
        design["paddingMm"] = 4.0;
        QVERIFY(app.setSelectedBorder(design)); QTRY_VERIFY(!project->busy());
        QCOMPARE(project->sceneObjects().first().toMap().value("border").toMap().value("style").toMap(), style);
        QVERIFY(project->sceneObjects().first().toMap().value("border").toMap().value("pathD").toString() != path);
        project->undo(); QTRY_VERIFY(!project->busy()); QCOMPARE(project->sceneObjects(), initial);
        project->redo(); QTRY_VERIFY(!project->busy());
        const auto beforeSourceEdit = project->sceneObjects().first().toMap().value("border").toMap();
        const auto source = QStringLiteral("M0 0 L%1 0 L%1 24 L0 24 Z").arg(sourceWidth++);
        QVERIFY(project->applyCommand("replacePath", {{"id", id}, {"d", source}, {"fillRule", "nonzero"}}));
        QTRY_VERIFY(!project->busy());
        const auto linked = project->sceneObjects().first().toMap().value("border").toMap();
        QCOMPARE(linked.value("style").toMap(), style);
        QVERIFY(linked.value("sourceGeometryHash") != beforeSourceEdit.value("sourceGeometryHash"));
        QVERIFY(linked.value("pathD") != beforeSourceEdit.value("pathD"));
        design["output"] = true;
        design["laser"] = QVariantMap{{"mode", "engraveLine"}, {"powerPercent", 17},
                                     {"feedMmMin", 900}, {"repeat", 1}, {"airAssist", true}};
        QVERIFY(app.setSelectedBorder(design)); QTRY_VERIFY(!project->busy());
        QVERIFY(project->saveProject()); QTRY_VERIFY(!project->busy());
        cavo::project::MakerSdkAdapter adapter(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
        QVERIFY(adapter.openProject(project->projectRoot()).ok);
        const auto savedBorder = adapter.snapshot().payload.value("scene").toObject().value("objects")
                                     .toArray().first().toObject().value("border").toObject();
        QCOMPARE(savedBorder, QJsonObject::fromVariantMap(project->sceneObjects().first().toMap().value("border").toMap()));
        const auto revision = adapter.snapshot().payload.value("revision").toInteger();
        QVERIFY(adapter.startCam(revision, {{"profileId", "cavo-virtual-c-v1"}, {"profileVersion", "1"},
            {"toleranceMm", 0.05}, {"jobOutputPath", directory.filePath(kind + ".gcode")}}).ok);
        PortResult cam;
        for (int attempt = 0; attempt < 5000; ++attempt) {
            cam = adapter.pollCam();
            QVERIFY2(cam.ok, qPrintable(cam.message));
            if (cam.payload.value("state").toString() == QStringLiteral("succeeded")) break;
            QTest::qWait(1);
        }
        QCOMPARE(cam.payload.value("state").toString(), QStringLiteral("succeeded"));
        int borderOperations = 0;
        for (const auto &value : cam.payload.value("plan").toObject().value("operations").toArray()) {
            const auto operation = value.toObject();
            if (operation.value("sourceComponent").toString() != QStringLiteral("border")) continue;
            ++borderOperations;
            QCOMPARE(operation.value("sourceObjectId").toString(), id);
            QCOMPARE(operation.value("mode").toString(), QStringLiteral("engraveLine"));
            QCOMPARE(operation.value("powerPercent").toDouble(), 17.0);
        }
        QCOMPARE(borderOperations, 1);
        auto laser = design.value("laser").toMap(); laser["mode"] = "cut"; design["laser"] = laser;
        QCOMPARE(app.setSelectedBorder(design), !open); QTRY_VERIFY(!project->busy());
        const auto beforeRemoval = project->sceneObjects();
        QVERIFY(app.removeSelectedBorder(id, project->revision(), project->projectRoot())); QTRY_VERIFY(!project->busy());
        QVERIFY(project->sceneObjects().first().toMap().value("border").isNull());
        project->undo(); QTRY_VERIFY(!project->busy()); QCOMPARE(project->sceneObjects(), beforeRemoval);
    }
}

void SessionTests::makerSdkPersistsTitleAndPortableCover()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    cavo::project::MakerSdkAdapter adapter(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
    const auto root = directory.filePath("Original");
    auto opened = adapter.createNamedProject(root, QStringLiteral("First title"));
    QVERIFY2(opened.ok, qPrintable(opened.message));
    if (!opened.payload.contains("projectTitle"))
        QSKIP("the SDK project title/cover release is not available yet");
    QCOMPARE(opened.payload.value("projectTitle").toString(), QStringLiteral("First title"));
    auto revision = opened.payload.value("revision").toInteger();
    auto renamed = adapter.applyCommands(revision, {{"edits", QJsonArray{
        QJsonObject{{"kind", "setProjectTitle"}, {"title", " Second title "}}}}});
    QVERIFY2(renamed.ok, qPrintable(renamed.message));
    revision = renamed.payload.value("revision").toInteger();
    QCOMPARE(adapter.snapshot().payload.value("projectTitle").toString(), QStringLiteral("Second title"));
    auto undone = adapter.applyCommands(revision, {{"action", "undoRefresh"}});
    QVERIFY2(undone.ok, qPrintable(undone.message));
    QCOMPARE(adapter.snapshot().payload.value("projectTitle").toString(), QStringLiteral("First title"));
    auto redone = adapter.applyCommands(undone.payload.value("revision").toInteger(), {{"action", "redoRefresh"}});
    QVERIFY2(redone.ok, qPrintable(redone.message));
    revision = redone.payload.value("revision").toInteger();
    auto saved = adapter.saveProject(revision);
    QVERIFY2(saved.ok, qPrintable(saved.message));
    QVERIFY(saved.payload.value("coverSupported").toBool());
    const auto token = saved.payload.value("headToken").toString();
    const auto pngPath = directory.filePath("rendered.png");
    QImage png(48, 24, QImage::Format_ARGB32);
    png.fill(QColor("#D95D48"));
    QVERIFY(png.save(pngPath, "PNG"));
    const QJsonObject request{{"schemaVersion", 1}, {"sourceRevision", revision},
        {"sourceHeadToken", token}, {"capture", QJsonObject{{"kind", "2d"}, {"scope", "completeArtwork"}}}};
    auto covered = adapter.setCover(root, request, pngPath);
    QVERIFY2(covered.ok, qPrintable(covered.message));
    QCOMPARE(covered.payload.value("revision").toInteger(), revision);
    QCOMPARE(covered.payload.value("headToken").toString(), token);
    QVERIFY(!covered.payload.value("dirty").toBool());
    QCOMPARE(covered.payload.value("cover").toObject().value("state").toString(), QStringLiteral("current"));
    QVERIFY(QFileInfo::exists(covered.payload.value("coverPath").toString()));
    opened = adapter.openProject(root);
    QVERIFY2(opened.ok, qPrintable(opened.message));
    QCOMPARE(opened.payload.value("projectTitle").toString(), QStringLiteral("Second title"));
    QCOMPARE(opened.payload.value("cover").toObject().value("state").toString(), QStringLiteral("current"));
    const auto archive = directory.filePath("portable.cavo");
    QVERIFY(adapter.startExportArchive(archive).ok);
    cavo::project::PortResult exported;
    QTRY_VERIFY(([&] { if (exported.payload.value("state").toString() == "succeeded") return true; exported = adapter.pollArchive(); return !exported.ok || exported.payload.value("state").toString() == "succeeded"; })());
    QVERIFY2(exported.ok, qPrintable(exported.message));
    const auto importedRoot = directory.filePath("Different-directory-name");
    QVERIFY(adapter.startImportArchive(archive, importedRoot).ok);
    cavo::project::PortResult imported;
    QTRY_VERIFY(([&] { if (imported.payload.value("state").toString() == "succeeded") return true; imported = adapter.pollArchive(); return !imported.ok || imported.payload.value("state").toString() == "succeeded"; })());
    QVERIFY2(imported.ok, qPrintable(imported.message));
    QCOMPARE(imported.payload.value("projectTitle").toString(), QStringLiteral("Second title"));
    QCOMPARE(imported.payload.value("cover").toObject().value("state").toString(), QStringLiteral("current"));
    const auto restored = QImage(imported.payload.value("coverPath").toString());
    QCOMPARE(restored.size(), png.size());
    QCOMPARE(restored.pixelColor(0,0), png.pixelColor(0,0));
    QVERIFY(QFileInfo(root).isDir());
}

void SessionTests::projectCoverRejectsLateCaptureAndKeepsSuccessfulSave()
{
    QTemporaryDir directory;
    cavo::project::ProjectSession session(std::make_unique<cavo::project::MakerSdkAdapter>(
        QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    QVERIFY(session.validProjectTitle(QString::fromUcs4(U"\U0001F642").repeated(128)));
    QVERIFY(!session.validProjectTitle(QString::fromUcs4(U"\U0001F642").repeated(129)));
    QVERIFY(!session.validProjectTitle(QStringLiteral("a") + QChar(0x7f)));
    QVERIFY(session.createNewProject(directory.path(), "Cover source"));
    QTRY_VERIFY(!session.busy());
    if (!session.canRename())
        QSKIP("the SDK project title/cover release is not available yet");
    QVERIFY(session.applyCommand(QStringLiteral("addObject"), {{"object", QJsonObject{
        {"id", "test-path"}, {"name", "Path"}, {"kind", "path"}, {"layerId", "layer-default"},
        {"d", "M 0 0 L 10 0 L 10 10 Z"}, {"fillRule", "nonzero"},
        {"transform", QJsonArray{1,0,0,1,0,0}}, {"output", true}, {"laser", QJsonValue::Null}}}}));
    QTRY_VERIFY(!session.busy());
    QSignalSpy captures(&session, &cavo::project::ProjectSession::coverCaptureRequested);
    QSignalSpy writes(&session, &cavo::project::ProjectSession::coverRequested);
    QSignalSpy failures(&session, &cavo::project::ProjectSession::coverFailed);
    QSignalSpy ready(&session, &cavo::project::ProjectSession::coverReady);
    QVERIFY(session.saveProject());
    QTRY_COMPARE(captures.size(), 1);
    QTRY_VERIFY(!session.busy());
    const auto firstId = captures[0][0].toULongLong();
    const auto savedObjects = captures[0][1].toList();
    QCOMPARE(savedObjects, session.sceneObjects());
    QVERIFY(session.coverPending());
    QVERIFY(session.applyCommand(QStringLiteral("translateObjects"),
        {{"ids", QJsonArray{"test-path"}}, {"dxMm", 30}, {"dyMm", 20}}));
    QTRY_VERIFY(!session.busy());
    QVERIFY(!session.coverPending());
    QCOMPARE(captures[0][1].toList(), savedObjects);
    QVERIFY(session.sceneObjects() != savedObjects);
    QImage latePng(48, 24, QImage::Format_ARGB32);
    latePng.fill(Qt::white);
    QVERIFY(latePng.save(captures[0][2].toString(), "PNG"));
    session.completeCoverCapture(firstId, true);
    QCOMPARE(writes.size(), 0);
    QVERIFY(!QFileInfo::exists(captures[0][2].toString()));
    QVERIFY(session.saveProject());
    QTRY_COMPARE(captures.size(), 2);
    QTRY_VERIFY(!session.busy());
    session.completeCoverCapture(firstId, true);
    QCOMPARE(writes.size(), 0);
    const auto secondId = captures[1][0].toULongLong();
    QFile badPng(captures[1][2].toString());
    QVERIFY(badPng.open(QIODevice::WriteOnly));
    badPng.write("not a PNG");
    badPng.close();
    const auto savedRevision = session.revision();
    session.completeCoverCapture(secondId, true);
    session.completeCoverCapture(secondId, true);
    QTRY_COMPARE(failures.size(), 1);
    QCOMPARE(writes.size(), 1);
    QVERIFY(!session.coverPending());
    QCOMPARE(session.revision(), savedRevision);
    QVERIFY(!session.dirty());
    QVERIFY(session.saveProject());
    QTRY_COMPARE(captures.size(), 3);
    QTRY_VERIFY(!session.busy());
    QImage png(48, 24, QImage::Format_ARGB32);
    png.fill(QColor("#D95D48"));
    QVERIFY(png.save(captures[2][2].toString(), "PNG"));
    session.completeCoverCapture(captures[2][0].toULongLong(), true);
    QTRY_COMPARE(ready.size(), 1);
    QVERIFY(!session.coverPending());
    QCOMPARE(session.revision(), savedRevision);
    QVERIFY(!session.dirty());
    QVERIFY(session.saveProject());
    QTRY_COMPARE(captures.size(), 4);
    QTRY_VERIFY(!session.busy());
    QVERIFY(session.saveProject());
    QTRY_COMPARE(captures.size(), 5);
    QTRY_VERIFY(!session.busy());
    const auto writesBeforeRepeatedSave = writes.size();
    QVERIFY(latePng.save(captures[3][2].toString(), "PNG"));
    session.completeCoverCapture(captures[3][0].toULongLong(), true);
    QCOMPARE(writes.size(), writesBeforeRepeatedSave);
    QVERIFY(!QFileInfo::exists(captures[3][2].toString()));
    QVERIFY(session.coverPending());
    QVERIFY(png.save(captures[4][2].toString(), "PNG"));
    session.completeCoverCapture(captures[4][0].toULongLong(), true);
    QTRY_COMPARE(ready.size(), 2);
    QVERIFY(!session.coverPending());
    QVERIFY(session.saveProject());
    QTRY_COMPARE(captures.size(), 6);
    QTRY_VERIFY(!session.busy());
    QVERIFY(session.createNewProject(directory.path(), "Other source"));
    QTRY_VERIFY(!session.busy());
    QVERIFY(!session.coverPending());
    const auto priorWrites = writes.size();
    QVERIFY(latePng.save(captures[5][2].toString(), "PNG"));
    session.completeCoverCapture(captures[5][0].toULongLong(), true);
    QCOMPARE(writes.size(), priorWrites);
    QVERIFY(!QFileInfo::exists(captures[5][2].toString()));
}

void SessionTests::projectLibrarySurvivesRestartAndRelocation()
{
    using cavo::project::ProjectLibrary;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto database = directory.filePath("library.sqlite");
    const auto root = directory.filePath("Original");
    QVERIFY(QDir().mkdir(root));
    QString id;
    {
        ProjectLibrary library(database);
        QSignalSpy failures(&library, &ProjectLibrary::failed);
        QTRY_VERIFY(library.ready());
        library.opened(root, QStringLiteral("Original"));
        QTRY_COMPARE(library.records().size(), 1);
        id = library.records().first().toMap().value("id").toString();
        QVERIFY(!id.isEmpty());
        library.opened(root + QStringLiteral("/../Original"), QStringLiteral("Original"));
        library.saved(root);
        QTRY_VERIFY(!library.record(id).value("lastSaved").toString().isEmpty());
        QCOMPARE(library.record(id).value("title").toString(), QStringLiteral("Original"));
        library.updateCover(root, directory.filePath("cached.png"), QStringLiteral("saved-head"));
        QTRY_COMPARE(library.record(id).value("coverSource").toString(), QStringLiteral("saved-head"));
        library.updateCover(root, {}, {});
        QTRY_VERIFY(library.record(id).value("coverPath").toString().isEmpty());
        QVERIFY(library.record(id).value("coverSource").toString().isEmpty());
        QCOMPARE(library.records().size(), 1);
        QCOMPARE(failures.size(), 0);
    }
    const auto moved = directory.filePath("Moved");
    QVERIFY(QDir().rename(root, moved));
    {
        ProjectLibrary library(database);
        QSignalSpy failures(&library, &ProjectLibrary::failed);
        QTRY_VERIFY(library.ready());
        QCOMPARE(library.records().size(), 1);
        QCOMPARE(library.record(id).value("title").toString(), QStringLiteral("Original"));
        QVERIFY(library.record(id).value("missing").toBool());
        library.opened(moved, QStringLiteral("Moved"), id);
        QTRY_COMPARE(library.record(id).value("root").toString(), QFileInfo(moved).canonicalFilePath());
        QVERIFY(!library.record(id).value("missing").toBool());
        QCOMPARE(library.records().size(), 1);
        library.removeConfirmed(id);
        QTRY_VERIFY(library.records().isEmpty());
        QVERIFY(QFileInfo(moved).isDir());
        QCOMPARE(failures.size(), 0);
    }
    ProjectLibrary reopened(database);
    QTRY_VERIFY(reopened.ready());
    QVERIFY(reopened.records().isEmpty());
}

void SessionTests::existingDirectoryOpenPreservesCurrentOnFailure()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    cavo::project::ProjectSession session(std::make_unique<cavo::project::MakerSdkAdapter>(
        QStringLiteral(CAVO_TEST_MAKER_LIBRARY)));
    QVERIFY(session.sdkAvailable());
    QSignalSpy opened(&session, &cavo::project::ProjectSession::projectOpened);
    QSignalSpy failed(&session, &cavo::project::ProjectSession::commandFailed);
    QVERIFY(session.createNewProject(directory.path(), QStringLiteral("Original")));
    QTRY_COMPARE(opened.size(), 1);
    QTRY_VERIFY(!session.busy());
    const auto root = session.projectRoot();
    QVERIFY(session.applyCommand(QStringLiteral("addObject"), {{"object", QJsonObject{
        {"id", "test-path"}, {"name", "Path"}, {"kind", "path"}, {"layerId", "layer-default"},
        {"d", "M 0 0 L 10 0 L 10 10 Z"}, {"fillRule", "nonzero"},
        {"transform", QJsonArray{1,0,0,1,0,0}}, {"output", true}, {"laser", QJsonValue::Null}}}}));
    QTRY_VERIFY(!session.busy());
    const auto scene = session.sceneObjects();
    const auto revision = session.revision();
    QVERIFY(session.dirty());
    const auto invalid = directory.filePath("NotAProject");
    QVERIFY(QDir().mkdir(invalid));
    QVERIFY(session.openProject(invalid));
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(session.projectRoot(), root);
    QCOMPARE(session.revision(), revision);
    QCOMPARE(session.sceneObjects(), scene);
    QVERIFY(session.dirty());
    QVERIFY(!QFileInfo::exists(invalid + QStringLiteral("/HEAD")));
    QVERIFY(session.saveProject());
    QTRY_VERIFY(!session.busy());
    QVERIFY(session.openProject(root));
    QTRY_COMPARE(opened.size(), 2);
    QTRY_VERIFY(!session.busy());
    QCOMPARE(session.projectRoot(), root);
    QCOMPARE(session.sceneObjects(), scene);
    QVERIFY(!session.dirty());
}

void SessionTests::projectRevisionIsMonotonic()
{
    cavo::project::ProjectSession session(std::make_unique<FakeMakerSdkPort>());
    QVERIFY(session.createProject(QStringLiteral("/tmp/nameplate")));
    QTRY_COMPARE(session.revision(), 1ULL);
    QVERIFY(session.applyCommand(QStringLiteral("object.add")));
    QTRY_COMPARE(session.revision(), 2ULL);
    QVERIFY(session.dirty());
}

void SessionTests::newProjectValidationPreservesCurrentProject()
{
    QTemporaryDir directory;
    cavo::project::ProjectSession session(std::make_unique<cavo::project::MakerSdkAdapter>(
        QString::fromUtf8(CAVO_TEST_MAKER_LIBRARY)));
    if (!session.sdkAvailable())
        QSKIP("maker-sdk release library is unavailable");
    const auto originalRoot = directory.filePath(QStringLiteral("original"));
    QVERIFY(session.createProject(originalRoot));
    QTRY_VERIFY_WITH_TIMEOUT(!session.busy(), 5000);
    const auto originalRevision = session.revision();
    QSignalSpy failed(&session, &cavo::project::ProjectSession::projectCreationFailed);
    QSignalSpy opened(&session, &cavo::project::ProjectSession::projectOpened);
    QSignalSpy genericFailure(&session, &cavo::project::ProjectSession::commandFailed);
    const auto futureParent = directory.filePath(QStringLiteral("not-created"));
    for (const auto &name : {QString{}, QStringLiteral(".."), QStringLiteral("a/b"),
                              QStringLiteral("a:b"), QStringLiteral("a\nb"), QString(129, QLatin1Char('a')),
                              QStringLiteral("a") + QChar(0x7f), QString(241, QLatin1Char('a'))}) {
        const auto previousFailures = failed.size();
        QVERIFY(session.createNewProject(futureParent, name));
        QTRY_VERIFY_WITH_TIMEOUT(!session.busy(), 5000);
        QCOMPARE(failed.size(), previousFailures + 1);
        QCOMPARE(session.projectRoot(), originalRoot);
        QCOMPARE(session.revision(), originalRevision);
        QVERIFY(!QFileInfo::exists(futureParent));
    }
    QVERIFY(QDir(directory.path()).mkdir(QStringLiteral("collision")));
    const auto collision = directory.filePath(QStringLiteral("collision"));
    QFile sentinel(collision + QStringLiteral("/keep.txt"));
    QVERIFY(sentinel.open(QIODevice::WriteOnly));
    QCOMPARE(sentinel.write("keep"), 4LL);
    sentinel.close();
    for (const auto &parent : {QString{}, QStringLiteral("relative/path"), sentinel.fileName()}) {
        const auto previousFailures = failed.size();
        QVERIFY(session.createNewProject(parent, QStringLiteral("new")));
        QTRY_VERIFY_WITH_TIMEOUT(!session.busy(), 5000);
        QCOMPARE(failed.size(), previousFailures + 1);
        QCOMPARE(session.projectRoot(), originalRoot);
    }
    QVERIFY(session.createNewProject(directory.path(), QStringLiteral("collision")));
    QTRY_VERIFY_WITH_TIMEOUT(!session.busy(), 5000);
    QVERIFY(sentinel.open(QIODevice::ReadOnly));
    QCOMPARE(sentinel.readAll(), QByteArray("keep"));
    QCOMPARE(session.projectRoot(), originalRoot);
    QCOMPARE(session.revision(), originalRevision);
    QCOMPARE(opened.size(), 0);
    QCOMPARE(genericFailure.size(), 0);

    QVERIFY(session.createNewProject(futureParent, QStringLiteral("  我的铭牌  ")));
    QTRY_VERIFY_WITH_TIMEOUT(!session.busy(), 5000);
    const auto createdRoot = QFileInfo(futureParent + QStringLiteral("/我的铭牌")).canonicalFilePath();
    QCOMPARE(session.projectRoot(), createdRoot);
    QCOMPARE(session.title(), QStringLiteral("我的铭牌"));
    QCOMPARE(opened.size(), 1);
    QVERIFY(QFileInfo(createdRoot).isDir());
    QVERIFY(session.saveProject());
    QTRY_VERIFY_WITH_TIMEOUT(!session.busy(), 5000);
    QVERIFY(session.createProject(createdRoot));
    QTRY_VERIFY_WITH_TIMEOUT(!session.busy(), 5000);
    QCOMPARE(session.projectRoot(), createdRoot);
    QCOMPARE(session.title(), QStringLiteral("我的铭牌"));
    QCOMPARE(opened.size(), 2);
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
    cavo::project::ProjectSession project(std::make_unique<FakeMakerSdkPort>());
    cavo::layout::LayoutSession layout;
    layout.bindProject(&project);
    QVERIFY(project.createProject(QStringLiteral("/tmp/nameplate")));
    QTRY_COMPARE(project.revision(), 1ULL);

    QVERIFY(!layout.canLock());
    // A plate is an authoritative project object; it must round-trip through the SDK
    // scene snapshot before the derived layout view reports it.
    layout.addMaterial();
    QTRY_COMPARE(layout.materialRects().size(), 1);
    QVERIFY(layout.canLock());
    layout.setPhoto(QStringLiteral("camera-a / workspace-a"), false);
    QVERIFY(!layout.canLock());
    layout.setPhoto(QStringLiteral("camera-a / workspace-a"), true);
    QVERIFY(layout.canLock());
    layout.confirmPlacement();
    QVERIFY(layout.locked());
}

void SessionTests::materialMoveInvalidatesLock()
{
    cavo::project::ProjectSession project(std::make_unique<FakeMakerSdkPort>());
    cavo::layout::LayoutSession layout;
    layout.bindProject(&project);
    QVERIFY(project.createProject(QStringLiteral("/tmp/nameplate")));
    QTRY_COMPARE(project.revision(), 1ULL);

    layout.addMaterial();
    QTRY_COMPARE(layout.materialRects().size(), 1);
    layout.setPhoto(QStringLiteral("camera-a"), true);
    layout.confirmPlacement();
    QVERIFY(layout.locked());
    // A locked layout rejects moves until it is explicitly unlocked.
    QVERIFY(!layout.moveMaterial(0, 2.0, 3.0));
    layout.unlockPlacement();
    QVERIFY(!layout.locked());
    // The move is committed as an atomic translate through the project source; the
    // derived rectangle shifts once the updated snapshot is read back.
    const auto before = layout.materialRects().first().toMap();
    QVERIFY(layout.moveMaterial(0, 2.0, 3.0));
    QTRY_VERIFY(!qFuzzyCompare(layout.materialRects().first().toMap()
                                   .value(QStringLiteral("x")).toDouble(),
                               before.value(QStringLiteral("x")).toDouble()));
    const auto after = layout.materialRects().first().toMap();
    QVERIFY(qFuzzyCompare(after.value(QStringLiteral("x")).toDouble(),
                          before.value(QStringLiteral("x")).toDouble() + 2.0));
    QVERIFY(qFuzzyCompare(after.value(QStringLiteral("y")).toDouble(),
                          before.value(QStringLiteral("y")).toDouble() + 3.0));
}

void SessionTests::camBecomesStaleAfterInvalidation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto jobPath = directory.filePath(QStringLiteral("job.gcode"));
    QFile job(jobPath);
    QVERIFY(job.open(QIODevice::WriteOnly));
    QVERIFY(job.write("G21\nG90\n") > 0);
    job.close();
    cavo::process::ProcessSession process;
    process.markReady(QStringLiteral("plan-1"), QString(64, QLatin1Char('a')), true,
                      QStringLiteral("physical-profile-v1"), jobPath,
                      QStringLiteral("text/x-gcode"), QFileInfo(jobPath).size());
    QVERIFY(process.canStart());
    process.invalidate(QStringLiteral("project changed"));
    QVERIFY(process.stale());
    QVERIFY(!process.canStart());
    QVERIFY(!QFileInfo::exists(jobPath));
}

class TestBatchCanvas final : public cavo::canvas::BatchCanvas {
public:
    using BatchCanvas::mouseMoveEvent;
    using BatchCanvas::mousePressEvent;
    using BatchCanvas::mouseReleaseEvent;
    using BatchCanvas::updatePaintNode;
};

void SessionTests::patternFillPreservesVisualStyleAndHoles()
{
    QVariantMap object{{"kind", "path"}, {"extensions", QVariantMap{{"cavoPattern", "rectangle"}}}};
    for (const auto &mode : {"engraveFill", "engraveLine", "cut"}) {
        object.insert("laser", QVariantMap{{"mode", mode}});
        QVERIFY(cavo::canvas::isSolidPattern(object));
    }
    object.remove("extensions");
    QVERIFY(!cavo::canvas::isSolidPattern(object));

    QPainterPath path;
    path.addRect(QRectF(10, 20, 100, 100));
    auto image = cavo::canvas::patternFill(path);
    QCOMPARE(image.pixelColor(200, 200).alpha(), 255);
    path.addRect(QRectF(35, 45, 50, 50));
    path.setFillRule(Qt::OddEvenFill);
    image = cavo::canvas::patternFill(path);
    QCOMPARE(image.pixelColor(200, 200).alpha(), 0);
    QCOMPARE(image.pixelColor(20, 20).alpha(), 255);
    path.setFillRule(Qt::WindingFill);
    QCOMPARE(cavo::canvas::patternFill(path).pixelColor(200, 200).alpha(), 255);
    QPainterPath large;
    large.addRect(QRectF(0, 0, 100000, 10000));
    const auto bounded = cavo::canvas::patternFill(large);
    QVERIFY(bounded.width() <= 2048 && bounded.height() <= 2048);
}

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

void SessionTests::canvasRendersSceneAndCamBatches()
{
    TestBatchCanvas canvas;
    canvas.setWidth(1000);
    canvas.setHeight(700);
    canvas.setSceneObjects(QVariantList{QVariantMap{
        {QStringLiteral("kind"), QStringLiteral("path")},
        {QStringLiteral("pathData"), QStringLiteral("M0 0 C10 0 10 10 20 10 L0 10 Z")},
        {QStringLiteral("transform"), QVariantList{1.0, 0.0, 0.0, 1.0, 30.0, 40.0}}}});
    canvas.setPreviewSegments(QVariantList{
        QVariantMap{{QStringLiteral("motion"), QStringLiteral("move")},
                    {QStringLiteral("from"), QVariantList{0.0, 0.0}},
                    {QStringLiteral("to"), QVariantList{30.0, 40.0}}},
        QVariantMap{{QStringLiteral("motion"), QStringLiteral("work")},
                    {QStringLiteral("from"), QVariantList{30.0, 40.0}},
                    {QStringLiteral("to"), QVariantList{50.0, 50.0}}}});
    canvas.setPreviewRasterRows(QVariantList{
        QVariantMap{{QStringLiteral("yMm"), 60.0},
                    {QStringLiteral("segments"),
                     QVariantList{QVariantList{40.0, 80.0, 25.0}}}}});
    auto *root = canvas.updatePaintNode(nullptr, nullptr);
    QCOMPARE(root->childCount(), 4);
    delete root;
}

void SessionTests::canvasSelectsAndMovesSceneObject()
{
    TestBatchCanvas canvas;
    canvas.setWidth(1000);
    canvas.setHeight(700);
    canvas.setLayoutLocked(true);
    canvas.setSceneObjects(QVariantList{QVariantMap{
        {QStringLiteral("id"), QStringLiteral("path-1")},
        {QStringLiteral("kind"), QStringLiteral("path")},
        {QStringLiteral("pathData"), QStringLiteral("M0 0 L20 0 L20 10 L0 10 Z")},
        {QStringLiteral("transform"), QVariantList{1.0, 0.0, 0.0, 1.0, 30.0, 40.0}}}});
    QSignalSpy selected(&canvas, &cavo::canvas::BatchCanvas::objectSelected);
    QSignalSpy moved(&canvas, &cavo::canvas::BatchCanvas::objectMoveCommitted);
    const auto start = QPointF(canvas.workspaceOriginX() + 35.0 * canvas.workspaceScale(),
                               canvas.workspaceOriginY() + 45.0 * canvas.workspaceScale());
    const auto end = start + QPointF(10.0 * canvas.workspaceScale(),
                                     5.0 * canvas.workspaceScale());
    QMouseEvent press(QEvent::MouseButtonPress, start, start, Qt::LeftButton,
                      Qt::LeftButton, Qt::NoModifier);
    canvas.mousePressEvent(&press);
    QMouseEvent move(QEvent::MouseMove, end, end, Qt::NoButton,
                     Qt::LeftButton, Qt::NoModifier);
    canvas.mouseMoveEvent(&move);
    QMouseEvent release(QEvent::MouseButtonRelease, end, end, Qt::LeftButton,
                        Qt::NoButton, Qt::NoModifier);
    canvas.mouseReleaseEvent(&release);

    QCOMPARE(selected.size(), 1);
    QCOMPARE(selected.first().first().toString(), QStringLiteral("path-1"));
    QCOMPARE(moved.size(), 1);
    QCOMPARE(moved.first().at(0).toString(), QStringLiteral("path-1"));
    QVERIFY(qAbs(moved.first().at(1).toReal() - 10.0) < 0.001);
    QVERIFY(qAbs(moved.first().at(2).toReal() - 5.0) < 0.001);

    canvas.setEditingEnabled(false);
    canvas.mousePressEvent(&press);
    canvas.mouseMoveEvent(&move);
    canvas.mouseReleaseEvent(&release);
    QCOMPARE(selected.size(), 2);
    QCOMPARE(moved.size(), 1);

    canvas.setEditingEnabled(true);
    canvas.mousePressEvent(&press);
    canvas.mouseMoveEvent(&move);
    canvas.setEditingEnabled(false);
    canvas.mouseReleaseEvent(&release);
    QCOMPARE(moved.size(), 1);

    canvas.setEditingEnabled(true);
    canvas.mousePressEvent(&press);
    canvas.mouseMoveEvent(&move);
    canvas.mouseReleaseEvent(&release);
    QCOMPARE(moved.size(), 2);
}

void SessionTests::canvasHandlePreviewCancelsAndCommits()
{
    TestBatchCanvas canvas;
    canvas.setWidth(1000);
    canvas.setHeight(700);
    const QVariantList objects{QVariantMap{
        {QStringLiteral("id"), QStringLiteral("path-1")},
        {QStringLiteral("kind"), QStringLiteral("path")},
        {QStringLiteral("pathData"), QStringLiteral("M0 0 L80 0 L80 40 L0 40 Z")},
        {QStringLiteral("transform"), QVariantList{1.0, 0.0, 0.0, 1.0, 30.0, 40.0}}}};
    canvas.setSceneObjects(objects);
    canvas.setSelectedObjectId(QStringLiteral("path-1"));
    QSignalSpy committed(&canvas, &cavo::canvas::BatchCanvas::objectTransformCommitted);
    const auto corners = canvas.selectionCorners();
    const auto start = corners.at(2).toPointF();
    const auto anchor = corners.at(0).toPointF();
    const auto end = anchor + (start - anchor) * 1.5;
    const auto drag = [&] {
        QMouseEvent press(QEvent::MouseButtonPress, start, start, Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        canvas.mousePressEvent(&press);
        QMouseEvent move(QEvent::MouseMove, end, end, Qt::NoButton,
                         Qt::LeftButton, Qt::NoModifier);
        canvas.mouseMoveEvent(&move);
    };
    const auto release = [&] {
        QMouseEvent event(QEvent::MouseButtonRelease, end, end, Qt::LeftButton,
                          Qt::NoButton, Qt::NoModifier);
        canvas.mouseReleaseEvent(&event);
    };
    drag();
    QVERIFY(canvas.selectionCorners() != corners);
    QCOMPARE(canvas.sceneObjects(), objects);
    QCOMPARE(committed.size(), 0);
    canvas.cancelInteraction();
    release();
    QCOMPARE(canvas.selectionCorners(), corners);
    QCOMPARE(committed.size(), 0);
    drag();
    canvas.setEditingEnabled(false);
    release();
    QCOMPARE(canvas.selectionCorners(), corners);
    QCOMPARE(committed.size(), 0);
    canvas.setEditingEnabled(true);
    drag();
    release();
    QCOMPARE(committed.size(), 1);
    const auto matrix = committed.first().at(1).toList();
    QVERIFY(qAbs(matrix.at(0).toDouble() - 1.5) < 0.001);
    QCOMPARE(canvas.sceneObjects(), objects);

    auto sheared = objects.first().toMap();
    sheared.insert(QStringLiteral("transform"), QVariantList{-0.8, 0.4, -0.3, 0.7, 130.0, 40.0});
    canvas.setSceneObjects({sheared});
    canvas.setProportionalScaling(false);
    const auto affineCorners = canvas.selectionCorners();
    const auto affineStart = affineCorners.at(2).toPointF();
    const auto affineAnchor = affineCorners.at(0).toPointF();
    const auto affineEnd = affineAnchor
        + (affineCorners.at(1).toPointF() - affineAnchor) * 2
        + (affineCorners.at(3).toPointF() - affineAnchor) * 0.5;
    QMouseEvent affinePress(QEvent::MouseButtonPress, affineStart, affineStart, Qt::LeftButton,
                            Qt::LeftButton, Qt::NoModifier);
    QMouseEvent affineMove(QEvent::MouseMove, affineEnd, affineEnd, Qt::NoButton,
                           Qt::LeftButton, Qt::NoModifier);
    QMouseEvent affineRelease(QEvent::MouseButtonRelease, affineEnd, affineEnd, Qt::LeftButton,
                              Qt::NoButton, Qt::NoModifier);
    canvas.mousePressEvent(&affinePress);
    canvas.mouseMoveEvent(&affineMove);
    canvas.mouseReleaseEvent(&affineRelease);
    QCOMPARE(committed.size(), 2);
    const auto affine = committed.last().at(1).toList();
    const QVariantList expected{-1.6, 0.8, -0.15, 0.35, 130.0, 40.0};
    for (int index = 0; index < expected.size(); ++index)
        QVERIFY(qAbs(affine.at(index).toDouble() - expected.at(index).toDouble()) < 0.001);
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

    const auto owner = QString(64, QLatin1Char('a'));
    const QVariantList artifacts{
        QVariantMap{{QStringLiteral("url"), QStringLiteral("cavo-object:owners/") + owner
                                                   + QLatin1Char('/') + QString(32, QLatin1Char('b'))},
                    {QStringLiteral("kind"), QStringLiteral("project")},
                    {QStringLiteral("mime_type"), QStringLiteral("application/zip")},
                    {QStringLiteral("sha256"), QString(64, QLatin1Char('c'))},
                    {QStringLiteral("size_bytes"), 128},
                    {QStringLiteral("format_version"), 3}},
        QVariantMap{{QStringLiteral("url"), QStringLiteral("cavo-object:owners/") + owner
                                                   + QLatin1Char('/') + QString(32, QLatin1Char('d'))},
                    {QStringLiteral("kind"), QStringLiteral("thumbnail")},
                    {QStringLiteral("mime_type"), QStringLiteral("image/png")},
                    {QStringLiteral("sha256"), QString(64, QLatin1Char('e'))},
                    {QStringLiteral("size_bytes"), 256}}};
    const auto publishId = QStringLiteral("11111111-1111-4111-8111-111111111111");
    community.publishWork(QStringLiteral("真实铭牌"), QStringLiteral("published"), artifacts,
                          publishId);
    QTRY_COMPARE_WITH_TIMEOUT(community.lastPublishedWorkId(), QStringLiteral("published-1"), 5000);
    QCOMPARE(server.requestCount(), 5);
    const auto publishArguments = server.request(4).body.value(QStringLiteral("params")).toObject()
                                      .value(QStringLiteral("arguments")).toObject();
    QCOMPARE(publishArguments.value(QStringLiteral("token")).toString(),
             QStringLiteral("test-access-token"));
    QCOMPARE(publishArguments.value(QStringLiteral("client_publish_id")).toString(),
             publishId);
}

void SessionTests::assetServiceTransfersVerifiedArtifacts()
{
    FakeAssetServer server;
    QVERIFY(server.listening());
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray archiveBytes("real-cavo-project-archive-bytes");
    const auto archivePath = directory.filePath(QStringLiteral("source.cavo"));
    QFile archive(archivePath);
    QVERIFY(archive.open(QIODevice::WriteOnly));
    QCOMPARE(archive.write(archiveBytes), archiveBytes.size());
    archive.close();

    cavo::community::AssetService assets;
    assets.setConfiguration(server.baseUrl(), QStringLiteral("owner-test"));
    QSignalSpy uploaded(&assets, &cavo::community::AssetService::artifactUploaded);
    QSignalSpy downloadTicket(&assets, &cavo::community::AssetService::downloadTicketReady);
    QSignalSpy downloaded(&assets, &cavo::community::AssetService::artifactDownloaded);
    QSignalSpy photoCompleted(&assets, &cavo::community::AssetService::photoCompleted);
    QSignalSpy failed(&assets, &cavo::community::AssetService::failed);

    assets.uploadFile(QStringLiteral("project"), archivePath,
                      QStringLiteral("application/x-cavo-project"), 1);
    QTRY_COMPARE_WITH_TIMEOUT(uploaded.size(), 1, 5000);
    QCOMPARE(failed.size(), 0);
    QCOMPARE(server.uploadedBytes(), archiveBytes);
    QCOMPARE(server.requestCount(), 2);
    QCOMPARE(server.request(0).headers.value("x-iot-owner-id"), QByteArray("owner-test"));
    QCOMPARE(QJsonDocument::fromJson(server.request(0).body).object()
                 .value(QStringLiteral("content_type")).toString(),
             QStringLiteral("application/x-cavo-project"));
    QCOMPARE(server.request(1).headers.value("content-type"),
             QByteArray("application/x-cavo-project"));

    const auto artifact = uploaded.first().at(1).toMap();
    QCOMPARE(artifact.value(QStringLiteral("url")).toString(),
             QStringLiteral("cavo-object:objects/uploaded-1"));
    QCOMPARE(artifact.value(QStringLiteral("kind")).toString(), QStringLiteral("project"));
    QCOMPARE(artifact.value(QStringLiteral("format_version")).toInt(), 1);
    QCOMPARE(artifact.value(QStringLiteral("size_bytes")).toLongLong(), archiveBytes.size());
    QCOMPARE(artifact.value(QStringLiteral("sha256")).toString(),
             QString::fromLatin1(QCryptographicHash::hash(archiveBytes,
                                                          QCryptographicHash::Sha256).toHex()));

    assets.requestDownloadTicket(QStringLiteral("job.download"),
                                 artifact.value(QStringLiteral("url")).toString());
    QTRY_COMPARE_WITH_TIMEOUT(downloadTicket.size(), 1, 5000);
    QCOMPARE(downloadTicket.first().at(0).toString(), QStringLiteral("job.download"));
    QCOMPARE(server.requestCount(), 3);
    QCOMPARE(server.request(2).headers.value("x-iot-owner-id"), QByteArray("owner-test"));
    QCOMPARE(QJsonDocument::fromJson(server.request(2).body).object()
                 .value(QStringLiteral("object_key")).toString(),
             QStringLiteral("objects/uploaded-1"));

    const auto downloadedPath = directory.filePath(QStringLiteral("downloaded.cavo"));
    assets.downloadArtifact(artifact, downloadedPath);
    QTRY_COMPARE_WITH_TIMEOUT(downloaded.size(), 1, 5000);
    QCOMPARE(failed.size(), 0);
    QCOMPARE(server.requestCount(), 5);
    QCOMPARE(server.request(3).headers.value("x-iot-owner-id"), QByteArray("owner-test"));
    QCOMPARE(QJsonDocument::fromJson(server.request(3).body).object()
                 .value(QStringLiteral("object_key")).toString(),
             QStringLiteral("objects/uploaded-1"));
    QFile downloadedArchive(downloadedPath);
    QVERIFY(downloadedArchive.open(QIODevice::ReadOnly));
    QCOMPARE(downloadedArchive.readAll(), archiveBytes);

    server.setDownloadBytes(QByteArray("tampered-archive"));
    const auto rejectedPath = directory.filePath(QStringLiteral("rejected.cavo"));
    assets.downloadArtifact(artifact, rejectedPath);
    QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 5000);
    QCOMPARE(failed.first().at(0).toString(), QStringLiteral("asset_integrity_failed"));
    QVERIFY(!QFileInfo::exists(rejectedPath));

    const QJsonObject photo{{QStringLiteral("capture_id"), QStringLiteral("capture-1")},
                            {QStringLiteral("image_id"), QStringLiteral("objects/uploaded-1")},
                            {QStringLiteral("camera_id"), QStringLiteral("camera-1")},
                            {QStringLiteral("device_id"), QStringLiteral("device-1")},
                            {QStringLiteral("workspace_id"), QStringLiteral("bed-main")},
                            {QStringLiteral("content_type"), QStringLiteral("image/jpeg")},
                            {QStringLiteral("width_px"), 1280},
                            {QStringLiteral("height_px"), 720},
                            {QStringLiteral("size_bytes"), archiveBytes.size()},
                            {QStringLiteral("sha256"), artifact.value(QStringLiteral("sha256")).toString()},
                            {QStringLiteral("captured_at"), QStringLiteral("2026-11-08T11:00:00Z")},
                            {QStringLiteral("clock_quality"), QStringLiteral("synced")},
                            {QStringLiteral("calibration"), QJsonObject{}},
                            {QStringLiteral("placement_revision"), QStringLiteral("placement-1")},
                            {QStringLiteral("simulated"), true}};
    assets.completePhoto(photo);
    QTRY_COMPARE_WITH_TIMEOUT(photoCompleted.size(), 1, 5000);
    QCOMPARE(server.completedPhoto(), photo);
    QCOMPARE(server.requestCount(), 8);
    QCOMPARE(server.request(7).headers.value("x-iot-owner-id"), QByteArray("owner-test"));
}

void SessionTests::appControllerDownloadsVerifiedPhotoBackground()
{
    const QList<QByteArray> keys{QByteArrayLiteral("CAVO_IOT_APP_LIBRARY"),
                                 QByteArrayLiteral("CAVO_IOT_APP_CONFIG"),
                                 QByteArrayLiteral("CAVO_IOT_MAIN_TARGET"),
                                 QByteArrayLiteral("CAVO_IOT_CAMERA_TARGET")};
    QHash<QByteArray, QByteArray> previous;
    for (const auto &key : keys) {
        previous.insert(key, qgetenv(key.constData()));
        qunsetenv(key.constData());
    }
    const auto restore = qScopeGuard([&] {
        for (const auto &key : keys) {
            const auto value = previous.value(key);
            if (value.isNull())
                qunsetenv(key.constData());
            else
                qputenv(key.constData(), value);
        }
    });

    FakeAssetServer server;
    QVERIFY(server.listening());
    QImage image(24, 12, QImage::Format_RGB32);
    image.fill(QColor(QStringLiteral("#C9B17A")));
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(image.save(&buffer, "JPEG"));
    server.setDownloadBytes(jpeg);

    cavo::shell::AppController app;
    app.assets()->setConfiguration(server.baseUrl(), QStringLiteral("owner-photo"));
    for (const auto *method : {"device.job.state", "device.jog.position"}) {
        const QJsonObject snapshot{{"type", "event"}, {"method", method},
            {"params", QJsonObject{{"runtime_id", "main-runtime"}, {"device_seq", 1}, {"phase", "empty"}, {"homing", "unknown"}}}};
        QVERIFY(QMetaObject::invokeMethod(app.device(), "handleMessage", Qt::DirectConnection,
            Q_ARG(QString, QString("main")), Q_ARG(QJsonObject, snapshot)));
    }
    const QJsonObject cameraState{
        {QStringLiteral("type"), QStringLiteral("event")},
        {QStringLiteral("method"), QStringLiteral("device.camera.state")},
        {QStringLiteral("params"),
         QJsonObject{{QStringLiteral("camera_id"), QStringLiteral("camera-A")},
                     {QStringLiteral("runtime_id"), QStringLiteral("camera-runtime")},
                     {QStringLiteral("device_seq"), 1},
                     {QStringLiteral("phase"), QStringLiteral("ready")},
                     {QStringLiteral("available"), true}}}};
    QVERIFY(QMetaObject::invokeMethod(app.device(), "handleMessage", Qt::DirectConnection,
                                     Q_ARG(QString, QStringLiteral("camera")),
                                     Q_ARG(QJsonObject, cameraState)));
    QSignalSpy requests(app.device(), &cavo::device::DeviceSession::cameraRequest);
    app.capturePhoto();
    QTRY_COMPARE_WITH_TIMEOUT(requests.size(), 1, 5000);
    const auto capture = requests.first().at(1).toJsonObject();
    const auto captureId = capture.value(QStringLiteral("capture_id")).toString();
    const auto imageId = capture.value(QStringLiteral("image_id")).toString();
    QVERIFY(!captureId.isEmpty());
    QVERIFY(!imageId.isEmpty());

    const auto digest = QString::fromLatin1(
        QCryptographicHash::hash(jpeg, QCryptographicHash::Sha256).toHex());
    const QJsonObject readyState{
        {QStringLiteral("type"), QStringLiteral("event")},
        {QStringLiteral("method"), QStringLiteral("device.camera.state")},
        {QStringLiteral("params"),
         QJsonObject{
             {QStringLiteral("camera_id"), QStringLiteral("camera-A")},
             {QStringLiteral("runtime_id"), QStringLiteral("camera-runtime")},
             {QStringLiteral("device_seq"), 2},
             {QStringLiteral("phase"), QStringLiteral("ready")},
             {QStringLiteral("capture_id"), captureId},
             {QStringLiteral("device_id"), QStringLiteral("A")},
             {QStringLiteral("image"),
              QJsonObject{{QStringLiteral("image_id"), imageId},
                          {QStringLiteral("content_type"), QStringLiteral("image/jpeg")},
                          {QStringLiteral("width_px"), image.width()},
                          {QStringLiteral("height_px"), image.height()},
                          {QStringLiteral("size_bytes"), jpeg.size()},
                          {QStringLiteral("sha256"), digest},
                          {QStringLiteral("captured_at"), QStringLiteral("2026-11-08T12:00:00Z")},
                          {QStringLiteral("clock_quality"), QStringLiteral("synced")}}},
             {QStringLiteral("calibration"),
              QJsonObject{{QStringLiteral("status"), QStringLiteral("valid")},
                          {QStringLiteral("workspace_id"), QStringLiteral("bed-main")}}},
             {QStringLiteral("placement_revision"), QStringLiteral("placement-1")},
             {QStringLiteral("simulated"), true}}}};
    QVERIFY(QMetaObject::invokeMethod(app.device(), "handleMessage", Qt::DirectConnection,
                                     Q_ARG(QString, QStringLiteral("camera")),
                                     Q_ARG(QJsonObject, readyState)));
    QTRY_VERIFY_WITH_TIMEOUT(app.layout()->photoAvailable(), 5000);
    QVERIFY(app.layout()->calibrationValid());
    const auto backgroundPath = QUrl(app.layout()->photoSource()).toLocalFile();
    QFile downloaded(backgroundPath);
    QVERIFY(downloaded.open(QIODevice::ReadOnly));
    QCOMPARE(downloaded.readAll(), jpeg);
    QVERIFY(!app.workflowBusy());
}

void SessionTests::appControllerInvalidatesPlacementAcrossProjects()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    cavo::shell::AppController app;
    if (!app.project()->sdkAvailable())
        QSKIP("maker-sdk release library is unavailable");

    const auto firstRoot = directory.filePath(QStringLiteral("nameplate-one"));
    QVERIFY(app.project()->createProject(firstRoot));
    QTRY_COMPARE_WITH_TIMEOUT(app.project()->projectRoot(), firstRoot, 10000);
    QTRY_COMPARE_WITH_TIMEOUT(app.project()->revision(), 1ULL, 10000);

    app.layout()->setPhoto(QStringLiteral("测试照片定位"), true);
    app.layout()->addMaterial();
    QTRY_VERIFY_WITH_TIMEOUT(app.layout()->canLock(), 10000);
    app.layout()->confirmPlacement();
    QVERIFY(app.layout()->locked());

    const auto secondRoot = directory.filePath(QStringLiteral("nameplate-two"));
    QVERIFY(app.project()->createProject(secondRoot));
    QTRY_COMPARE_WITH_TIMEOUT(app.project()->projectRoot(), secondRoot, 10000);
    QVERIFY(!app.layout()->locked());
    QVERIFY(!app.process()->canStart());
}

void SessionTests::appControllerCamRecoversAndGeneratesRoundedNameplate()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    cavo::shell::AppController app;
    if (!app.project()->sdkAvailable())
        QSKIP("maker-sdk release library is unavailable");
    QSignalSpy failures(app.project(), &cavo::project::ProjectSession::commandFailed);

    QVERIFY(app.project()->createProject(directory.filePath(QStringLiteral("cam-nameplate"))));
    QTRY_COMPARE_WITH_TIMEOUT(app.project()->revision(), 1ULL, 10000);

    // Empty content is rejected by the SDK, without inventing placement prerequisites.
    app.generateCam();
    QTRY_COMPARE_WITH_TIMEOUT(failures.size(), 1, 5000);
    QCOMPARE(app.process()->state(), QStringLiteral("unavailable"));
    QVERIFY(app.process()->statusLabel().contains(QStringLiteral("no output operations")));
    QVERIFY(!app.process()->canStart());

    // Ordinary SDK objects need neither host material tags, a photo, nor a lock.
    app.addRectangle();
    QTRY_COMPARE_WITH_TIMEOUT(app.project()->revision(), 2ULL, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(app.project()->sceneObjects().size(), 1, 5000);

    app.addMountainPattern();
    QTRY_COMPARE_WITH_TIMEOUT(app.project()->revision(), 3ULL, 5000);
    app.addText(QStringLiteral("hello maker"));
    QTRY_VERIFY_WITH_TIMEOUT(!app.project()->busy() && app.project()->sceneObjects().size() == 3, 5000);
    const auto revision = app.project()->revision();
    const auto objects = app.project()->sceneObjects();
    QCOMPARE(objects.size(), 3);
    QVERIFY(app.layout()->materialRects().isEmpty());
    QVERIFY(!app.layout()->locked());
    QVERIFY(!app.layout()->photoAvailable());
    QVERIFY(app.device()->connectionState() != QStringLiteral("connected"));
    for (const auto &value : objects)
        QVERIFY(!value.toMap().value("extensions").toMap().contains("cavoRole"));

    app.generateCam();
    QTRY_VERIFY_WITH_TIMEOUT(app.process()->state() != QStringLiteral("generating"), 5000);
    QVERIFY2(app.process()->state() == QStringLiteral("ready"),
             qPrintable(app.process()->statusLabel()));
    QCOMPARE(failures.size(), 1);
    QCOMPARE(app.project()->sceneObjects(), objects);
    QCOMPARE(app.project()->revision(), revision);
    QCOMPARE(app.process()->plan().value("sourceRevision").toULongLong(), revision);
    QVERIFY(!app.process()->physicalMachine());
    QCOMPARE(app.process()->validation(), QStringLiteral("virtual-runtime-only"));
    QVERIFY(app.process()->canStart());
    QVERIFY(!app.process()->previewSegments().isEmpty());
    const auto firstPlan = app.process()->planId();
    const auto firstJob = app.process()->jobPath();
    QVERIFY(firstPlan.startsWith(QStringLiteral("sha256:")));
    QFile job(firstJob);
    QVERIFY(job.open(QIODevice::ReadOnly));
    const auto bytes = job.readAll();
    QVERIFY(bytes.startsWith("; Cavo virtual runtime profile"));
    QCOMPARE(bytes.size(), app.process()->jobSizeBytes());
    job.close();

    // Moving a normal output object is an authoritative SDK change:
    // CAM goes stale and the previous job artifact is dropped.
    QVERIFY(app.project()->applyCommand(QStringLiteral("translateObjects"),
        {{"ids", QJsonArray{objects.first().toMap().value("id").toString()}}, {"dxMm", 1.0}, {"dyMm", 0.0}}));
    QTRY_COMPARE_WITH_TIMEOUT(app.project()->revision(), revision + 1, 5000);
    QCOMPARE(app.process()->state(), QStringLiteral("stale"));
    QVERIFY(!app.process()->canStart());
    QVERIFY(app.process()->previewSegments().isEmpty());
    QVERIFY(!QFileInfo::exists(firstJob));

    app.generateCam();
    QTRY_COMPARE_WITH_TIMEOUT(app.process()->state(), QStringLiteral("ready"), 5000);
    QVERIFY(app.process()->planId() != firstPlan);
    QVERIFY(app.process()->jobPath() != firstJob);
    QVERIFY(QFileInfo(app.process()->jobPath()).size() > 0);
    QCOMPARE(failures.size(), 1);
    app.beginProcessEdit();
    QVERIFY(!app.process()->canStart());
    QVERIFY(app.process()->jobPath().isEmpty());
}

void SessionTests::realIotCameraAndJobFlow()
{
    if (qEnvironmentVariable("CAVO_REAL_IOT_TEST") != QStringLiteral("1"))
        QSKIP("set CAVO_REAL_IOT_TEST=1 with the local maker-cloud demo environment");
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    cavo::shell::AppController app;
    QVERIFY(app.device()->configured());
    QVERIFY(app.assets()->configured());
    QVERIFY(app.project()->sdkAvailable());
    QSignalSpy rejected(app.device(), &cavo::device::DeviceSession::operationRejected);

    app.device()->connectDevice();
    QTRY_COMPARE_WITH_TIMEOUT(app.device()->connectionState(),
                              QStringLiteral("connected"), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(app.device()->cameraAvailable(), 15000);
    app.capturePhoto();
    QTRY_VERIFY_WITH_TIMEOUT(app.layout()->photoAvailable() && !app.workflowBusy(), 30000);
    QVERIFY(app.layout()->calibrationValid());
    const auto backgroundPath = QUrl(app.layout()->photoSource()).toLocalFile();
    QVERIFY(QFileInfo(backgroundPath).size() > 0);

    QVERIFY(app.project()->createProject(directory.path() + QStringLiteral("/iot-project")));
    QTRY_COMPARE_WITH_TIMEOUT(app.project()->revision(), 1ULL, 10000);
    app.addRectangle();
    QTRY_VERIFY_WITH_TIMEOUT(app.project()->revision() > 1
                             && !app.project()->sceneObjects().isEmpty(), 10000);
    app.layout()->addMaterial();
    QTRY_VERIFY_WITH_TIMEOUT(app.layout()->canLock(), 10000);
    app.layout()->confirmPlacement();
    QVERIFY(app.layout()->locked());

    app.generateCam();
    QTRY_COMPARE_WITH_TIMEOUT(app.process()->state(), QStringLiteral("ready"), 30000);
    QVERIFY(QFileInfo(app.process()->jobPath()).size() > 0);
    app.startJob();
    QTRY_COMPARE_WITH_TIMEOUT(app.device()->jobPhase(), QStringLiteral("finished"), 60000);
    QCOMPARE(app.device()->jobProgress(), 100);
    QCOMPARE(rejected.size(), 0);
    QFile::remove(backgroundPath);
}

void SessionTests::appControllerRejectsInvalidLocalArchive()
{
    cavo::shell::AppController app;
    app.openProjectArchive(QUrl(QStringLiteral("https://example.invalid/project.zip")));
    QCOMPARE(app.toast(), QStringLiteral("请选择可读取的本地 Cavo 工程归档"));
    QVERIFY(!app.workflowBusy());
}

void SessionTests::deviceJobFlowFollowsAuthoritativeStates()
{
    const QList<QByteArray> keys{QByteArrayLiteral("CAVO_IOT_APP_LIBRARY"),
                                 QByteArrayLiteral("CAVO_IOT_APP_CONFIG"),
                                 QByteArrayLiteral("CAVO_IOT_MAIN_TARGET"),
                                 QByteArrayLiteral("CAVO_IOT_CAMERA_TARGET")};
    QHash<QByteArray, QByteArray> previous;
    for (const auto &key : keys) {
        previous.insert(key, qgetenv(key.constData()));
        qunsetenv(key.constData());
    }
    const auto restore = qScopeGuard([&] {
        for (const auto &key : keys) {
            const auto value = previous.value(key);
            if (value.isNull())
                qunsetenv(key.constData());
            else
                qputenv(key.constData(), value);
        }
    });

    cavo::device::DeviceSession device;
    QSignalSpy requests(&device, &cavo::device::DeviceSession::mainRequest);
    QSignalSpy jobStates(&device, &cavo::device::DeviceSession::jobStateReceived);
    QSignalSpy cameraStates(&device, &cavo::device::DeviceSession::cameraStateReceived);
    const auto deliver = [&device](const QString &channel, const QString &method,
                                   const QJsonObject &params) {
        const QJsonObject message{{QStringLiteral("type"), QStringLiteral("event")},
                                  {QStringLiteral("method"), method},
                                  {QStringLiteral("params"), params}};
        return QMetaObject::invokeMethod(&device, "handleMessage", Qt::DirectConnection,
                                         Q_ARG(QString, channel), Q_ARG(QJsonObject, message));
    };

    QVERIFY(deliver(QStringLiteral("main"), QStringLiteral("device.job.state"),
                    {{QStringLiteral("runtime_id"), QStringLiteral("boot-1")},
                     {QStringLiteral("device_seq"), 1},
                     {QStringLiteral("phase"), QStringLiteral("empty")},
                     {QStringLiteral("progress"), QJsonObject{{QStringLiteral("mode"), QStringLiteral("indeterminate")}}},
                     {QStringLiteral("simulated"), true}}));
    QVERIFY(deliver("main", "device.jog.position", {{"runtime_id", "boot-1"}, {"device_seq", 1}, {"homing", "unknown"}}));
    QCOMPARE(device.connectionState(), QStringLiteral("connected"));
    QVERIFY(device.simulated());
    device.startJob({{QStringLiteral("file_url"), QStringLiteral("http://127.0.0.1/job.gcode")}});
    QCOMPARE(requests.size(), 1);
    QCOMPARE(requests.at(0).at(0).toString(), QStringLiteral("device.job.download"));
    const QJsonObject accepted{{QStringLiteral("type"), QStringLiteral("response")},
                               {QStringLiteral("_request_method"), QStringLiteral("device.job.download")},
                               {QStringLiteral("response"),
                                QJsonObject{{QStringLiteral("ok"), QJsonObject{{QStringLiteral("accepted"), QStringLiteral("download")},
                                            {QStringLiteral("job_id"), QStringLiteral("boot-1-job-1")}}}}}};
    const auto jobState = [&](qint64 sequence, const QString &phase, int percent = -1) {
        QJsonObject progress{{QStringLiteral("mode"), percent < 0
                                  ? QStringLiteral("indeterminate")
                                  : QStringLiteral("determinate")}};
        if (percent >= 0)
            progress.insert(QStringLiteral("percent"), percent);
        return deliver(QStringLiteral("main"), QStringLiteral("device.job.state"),
                       {{QStringLiteral("runtime_id"), QStringLiteral("boot-1")},
                        {QStringLiteral("device_seq"), sequence},
                        {QStringLiteral("job_id"), QStringLiteral("boot-1-job-1")},
                        {QStringLiteral("phase"), phase},
                        {QStringLiteral("progress"), progress},
                        {QStringLiteral("simulated"), true}});
    };
    QVERIFY(jobState(2, QStringLiteral("downloaded"), 100));
    QCOMPARE(requests.size(), 1);
    QVERIFY(QMetaObject::invokeMethod(&device, "handleMessage", Qt::DirectConnection,
                                     Q_ARG(QString, QStringLiteral("main")),
                                     Q_ARG(QJsonObject, accepted)));
    QCOMPARE(requests.size(), 2);
    QCOMPARE(requests.at(1).at(0).toString(), QStringLiteral("device.job.load"));
    QVERIFY(jobState(2, QStringLiteral("downloaded"), 100));
    QCOMPARE(requests.size(), 2);
    QVERIFY(jobState(3, QStringLiteral("loaded"), 100));
    QCOMPARE(requests.size(), 3);
    QCOMPARE(requests.at(2).at(0).toString(), QStringLiteral("device.device.home"));
    QVERIFY(deliver("main", "device.jog.position", {{"runtime_id", "boot-1"}, {"device_seq", 4}, {"homing", "homed"}}));
    QCOMPARE(requests.size(), 3);
    QVERIFY(device.confirmStart("boot-1-job-1"));
    QCOMPARE(requests.size(), 4);
    QCOMPARE(requests.at(3).at(0).toString(), QStringLiteral("device.job.start"));
    QCOMPARE(requests.at(3).at(1).toJsonObject(), QJsonObject({{"job_id", "boot-1-job-1"}}));
    QVERIFY(jobState(4, QStringLiteral("running"), 40));
    QCOMPARE(device.jobProgress(), 40);
    QVERIFY(jobState(5, QStringLiteral("finished"), 100));
    QCOMPARE(device.jobPhase(), QStringLiteral("finished"));
    QCOMPARE(jobStates.size(), 6);

    const QJsonObject camera{{QStringLiteral("camera_id"), QStringLiteral("camera-A")},
                             {QStringLiteral("runtime_id"), QStringLiteral("camera-boot-1")},
                             {QStringLiteral("device_seq"), 1},
                             {QStringLiteral("phase"), QStringLiteral("ready")}};
    QVERIFY(deliver(QStringLiteral("camera"), QStringLiteral("device.camera.state"), camera));
    QVERIFY(deliver(QStringLiteral("camera"), QStringLiteral("device.camera.state"), camera));
    QCOMPARE(cameraStates.size(), 1);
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

void SessionTests::projectSessionReplacesObjectAtomically()
{
    auto port = std::make_unique<FakeMakerSdkPort>();
    auto *fake = port.get();
    cavo::project::ProjectSession session(std::move(port));
    QVERIFY(session.createProject(QStringLiteral("/tmp/object-transform")));
    QTRY_COMPARE(session.revision(), 1ULL);

    const QJsonObject object{
        {QStringLiteral("id"), QStringLiteral("path-1")},
        {QStringLiteral("kind"), QStringLiteral("path")},
        {QStringLiteral("transform"), QJsonArray{0.9, 0.2, -0.2, 0.9, 42.0, 36.0}}};
    QVERIFY(session.applyCommand(QStringLiteral("addObject"), {{QStringLiteral("object"), object}}));
    QTRY_COMPARE(session.revision(), 2ULL);
    QTRY_VERIFY(!session.busy());
    QVERIFY(session.replaceObject(object));
    QTRY_COMPARE(session.revision(), 3ULL);
    QVERIFY(session.canUndo());
    const auto edits = fake->lastBatch.value(QStringLiteral("edits")).toArray();
    QCOMPARE(edits.size(), 2);
    QCOMPARE(edits.at(0).toObject().value(QStringLiteral("kind")).toString(),
             QStringLiteral("deleteObjects"));
    QCOMPARE(edits.at(1).toObject().value(QStringLiteral("kind")).toString(),
             QStringLiteral("addObject"));
    QCOMPARE(edits.at(1).toObject().value(QStringLiteral("object")).toObject(), object);
}

void SessionTests::artworkPreservesSelectionGeometryAndHistory()
{
    QTemporaryDir directory;
    cavo::shell::AppController app;
    if (!app.project()->sdkAvailable())
        QSKIP("maker-sdk release library is unavailable");
    QCOMPARE(app.patterns().size(), 6);
    QCOMPARE(app.borderPreviews().size(), 6);
    const auto root = directory.filePath(QStringLiteral("artwork"));
    QVERIFY(app.project()->createProject(root));
    QTRY_VERIFY_WITH_TIMEOUT(!app.project()->busy(), 5000);
    QCOMPARE(app.project()->revision(), 1ULL);
    QSignalSpy failures(app.project(), &cavo::project::ProjectSession::commandFailed);

    app.applyPattern(QStringLiteral("star"), {});
    QTRY_VERIFY_WITH_TIMEOUT(!app.project()->busy(), 5000);
    QCOMPARE(app.project()->sceneObjects().size(), 1);
    const auto id = app.selectedObjectId();
    QVERIFY(!id.isEmpty());
    QCOMPARE(app.project()->sceneObjects().first().toMap().value(QStringLiteral("laser")).toMap()
                 .value(QStringLiteral("mode")).toString(), QStringLiteral("engraveFill"));
    app.addRectangle();
    QTRY_VERIFY_WITH_TIMEOUT(!app.project()->busy(), 5000);
    QCOMPARE(app.project()->sceneObjects().size(), 2);
    auto source = QJsonObject::fromVariantMap(app.project()->sceneObjects().first().toMap());
    source.remove(QStringLiteral("pathData"));
    source.insert(QStringLiteral("d"), QStringLiteral("M-4 3 L76 3 L76 49 L-4 49 Z"));
    source.insert(QStringLiteral("transform"), QJsonArray{-0.6, 0.2, 0.1, 0.8, 100.0, 50.0});
    auto extensions = source.value(QStringLiteral("extensions")).toObject();
    extensions.insert(QStringLiteral("sourceReference"), QStringLiteral("test-source"));
    source.insert(QStringLiteral("extensions"), extensions);
    QVERIFY(app.project()->replaceObject(source));
    QTRY_VERIFY_WITH_TIMEOUT(!app.project()->busy(), 5000);
    app.selectSceneObject(id);
    cavo::canvas::BatchCanvas canvas;
    canvas.setWidth(800);
    canvas.setHeight(600);
    canvas.setSceneObjects(app.project()->sceneObjects());
    canvas.setSelectedObjectId(id);
    const auto originalCorners = canvas.selectionCorners();
    QCOMPARE(originalCorners.size(), 4);

    for (const auto &entry : app.patterns()) {
        const auto before = app.project()->sceneObjects();
        const auto revision = app.project()->revision();
        const auto pattern = entry.toMap();
        app.applyPattern(pattern.value(QStringLiteral("key")).toString(), canvas.selectionGeometry());
        QTRY_VERIFY_WITH_TIMEOUT(!app.project()->busy(), 5000);
        QCOMPARE(app.project()->revision(), revision + 1);
        QCOMPARE(app.selectedObjectId(), id);
        QCOMPARE(app.project()->sceneObjects().size(), 2);
        const auto object = app.project()->sceneObjects().first().toMap();
        QCOMPARE(object.value(QStringLiteral("id")).toString(), id);
        QCOMPARE(object.value(QStringLiteral("laser")), before.first().toMap().value(QStringLiteral("laser")));
        QCOMPARE(object.value(QStringLiteral("layerId")), before.first().toMap().value(QStringLiteral("layerId")));
        QCOMPARE(object.value(QStringLiteral("extensions")).toMap().value(QStringLiteral("sourceReference")).toString(),
                 QStringLiteral("test-source"));
        QCOMPARE(object.value(QStringLiteral("extensions")).toMap().value(QStringLiteral("cavoPattern")),
                 pattern.value(QStringLiteral("key")));
        canvas.setSceneObjects(app.project()->sceneObjects());
        const auto corners = canvas.selectionCorners();
        for (int index = 0; index < corners.size(); ++index)
            QVERIFY(QLineF(corners.at(index).toPointF(), originalCorners.at(index).toPointF()).length() < 0.00001);
        const auto after = app.project()->sceneObjects();
        app.project()->undo();
        QTRY_VERIFY_WITH_TIMEOUT(!app.project()->busy(), 5000);
        QCOMPARE(app.project()->sceneObjects(), before);
        app.project()->redo();
        QTRY_VERIFY_WITH_TIMEOUT(!app.project()->busy(), 5000);
        QCOMPARE(app.project()->sceneObjects(), after);
        canvas.setSceneObjects(after);
    }

    const auto revision = app.project()->revision();
    app.process()->markReady(QStringLiteral("test-plan"), {}, false, QStringLiteral("virtual-runtime-only"));
    app.applyPattern(QStringLiteral("circle"), canvas.selectionGeometry());
    QCOMPARE(app.project()->revision(), revision);
    QVERIFY(!app.project()->busy());
    app.beginProcessEdit();
    QCOMPARE(app.process()->state(), QStringLiteral("stale"));
    const auto jobPath = directory.filePath(QStringLiteral("pattern.gcode"));
    QVERIFY(app.project()->generateCam({{QStringLiteral("layoutLocked"), true},
        {QStringLiteral("profileId"), QStringLiteral("cavo-virtual-c-v1")},
        {QStringLiteral("profileVersion"), QStringLiteral("1")},
        {QStringLiteral("toleranceMm"), 0.05}, {QStringLiteral("jobOutputPath"), jobPath}}));
    QTRY_VERIFY_WITH_TIMEOUT(!app.project()->busy(), 5000);
    QCOMPARE(app.process()->state(), QStringLiteral("ready"));
    QVERIFY(!app.process()->previewSegments().isEmpty());
    QVERIFY(QFileInfo(jobPath).size() > 0);
    app.beginProcessEdit();
    app.applyPattern(QStringLiteral("circle"), canvas.selectionGeometry());
    QTRY_VERIFY_WITH_TIMEOUT(!app.project()->busy(), 5000);
    QCOMPARE(app.project()->revision(), revision + 1);
    QCOMPARE(app.process()->state(), QStringLiteral("stale"));
    QVERIFY(app.process()->previewSegments().isEmpty());
    const auto saved = app.project()->sceneObjects();
    QVERIFY(app.project()->saveProject());
    QTRY_VERIFY_WITH_TIMEOUT(!app.project()->busy(), 5000);
    QVERIFY(app.project()->createProject(root));
    QTRY_VERIFY_WITH_TIMEOUT(!app.project()->busy(), 5000);
    QCOMPARE(app.project()->sceneObjects(), saved);
    QCOMPARE(failures.size(), 0);
}

void SessionTests::makoHostToolsRegisterThroughRealLibrary()
{
    const QString libraryPath = QString::fromUtf8(CAVO_TEST_MAKO_LIBRARY);
    if (!QFileInfo::exists(libraryPath))
        QSKIP("mako-core debug library is not built");
    QTemporaryDir taskDirectory;
    QVERIFY(taskDirectory.isValid());
    QJsonObject tool{{QStringLiteral("name"), QStringLiteral("mako__studio__status")},
                     {QStringLiteral("description"), QStringLiteral("Read status")},
                     {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                     {QStringLiteral("effect"), QStringLiteral("read_only")},
                     {QStringLiteral("timeout_ms"), 5000}};
    QJsonObject manifest{{QStringLiteral("schema_version"), 1},
                         {QStringLiteral("provider"), QStringLiteral("mako-tools")},
                         {QStringLiteral("tools"), QJsonArray{tool}}};
    cavo::agent::AgentConfiguration configuration{QStringLiteral("http://127.0.0.1:9/v1"),
        QStringLiteral("fake-contract-model"), QByteArray("local-contract-test-key"), false};
    cavo::agent::MakoWorker worker({libraryPath, taskDirectory.path(), manifest, configuration});
    QSignalSpy ready(&worker, &cavo::agent::MakoWorker::ready);
    QSignalSpy failed(&worker, &cavo::agent::MakoWorker::failed);
    worker.initializeRuntime();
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
    auto mountain = object;
    mountain.insert(QStringLiteral("id"), QStringLiteral("mountain"));
    mountain.insert(QStringLiteral("name"), QStringLiteral("山形图案"));
    mountain.insert(QStringLiteral("d"),
                    QStringLiteral("M0 24 L15 8 L25 18 L39 0 L58 24 Z M11 24 L24 12 L31 19 L39 10 L50 24 Z"));
    mountain.insert(QStringLiteral("fillRule"), QStringLiteral("evenodd"));
    mountain.insert(QStringLiteral("laser"),
                    QJsonObject{{QStringLiteral("mode"), QStringLiteral("engraveFill")},
                                {QStringLiteral("powerPercent"), 18.0},
                                {QStringLiteral("feedMmMin"), 1200.0},
                                {QStringLiteral("repeat"), 1},
                                {QStringLiteral("airAssist"), false},
                                {QStringLiteral("lineIntervalMm"), 0.2}});
    const auto patternApplied = adapter.applyCommands(
        2, {{QStringLiteral("edits"),
             QJsonArray{QJsonObject{{QStringLiteral("kind"), QStringLiteral("addObject")},
                                    {QStringLiteral("object"), mountain}}}}});
    QVERIFY2(patternApplied.ok, qPrintable(patternApplied.message));
    QCOMPARE(patternApplied.payload.value(QStringLiteral("revision")).toInt(), 3);
    const auto jobPath = directory.path() + QStringLiteral("/job.gcode");
    const auto started = adapter.startCam(3, {{QStringLiteral("layoutLocked"), true},
                                               {QStringLiteral("profileId"), QStringLiteral("cavo-virtual-c-v1")},
                                               {QStringLiteral("profileVersion"), QStringLiteral("1")},
                                               {QStringLiteral("toleranceMm"), 0.05},
                                               {QStringLiteral("jobOutputPath"), jobPath}});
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
    QCOMPARE(polled.payload.value(QStringLiteral("jobPath")).toString(), jobPath);
    QCOMPARE(polled.payload.value(QStringLiteral("jobMime")).toString(), QStringLiteral("text/x-gcode"));
    QVERIFY(polled.payload.value(QStringLiteral("jobSizeBytes")).toInteger() > 0);
    QCOMPARE(polled.payload.value(QStringLiteral("jobSha256")).toString().size(), 64);
    const auto preview = polled.payload.value(QStringLiteral("preview")).toObject();
    QCOMPARE(preview.value(QStringLiteral("mediaType")).toString(),
             QStringLiteral("application/vnd.cavo.preview+cbor-seq;version=1"));
    QCOMPARE(preview.value(QStringLiteral("header")).toObject()
                 .value(QStringLiteral("planHash")).toString(),
             polled.payload.value(QStringLiteral("planHash")).toString());
    QVERIFY(!preview.value(QStringLiteral("segments")).toArray().isEmpty());
    QFile job(jobPath);
    QVERIFY(job.open(QIODevice::ReadOnly));
    const auto bytes = job.readAll();
    QVERIFY(bytes.startsWith("; Cavo virtual runtime profile"));
    QCOMPARE(bytes.size(), polled.payload.value(QStringLiteral("jobSizeBytes")).toInteger());
}

void SessionTests::makerSdkImportsTextAndImage()
{
    const QString libraryPath = QString::fromUtf8(CAVO_TEST_MAKER_LIBRARY);
    if (!QFileInfo::exists(libraryPath))
        QSKIP("maker-sdk release library is not built");
    const QString fontPath = QStringLiteral("/System/Library/Fonts/Supplemental/Arial Unicode.ttf");
    if (!QFileInfo::exists(fontPath))
        QSKIP("the local text integration font is unavailable");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    cavo::project::MakerSdkAdapter adapter(libraryPath);
    QVERIFY2(adapter.createProject(directory.path() + QStringLiteral("/media-project")).ok,
             qPrintable(adapter.providerName()));

    const auto text = adapter.addText(1, QStringLiteral("Cavo 铭牌"), fontPath,
                                      QStringLiteral("ArialUnicodeMS"));
    QVERIFY2(text.ok, qPrintable(text.message));
    QCOMPARE(text.payload.value(QStringLiteral("revision")).toInt(), 3);
    auto snapshot = adapter.snapshot();
    QVERIFY2(snapshot.ok, qPrintable(snapshot.message));
    auto objects = snapshot.payload.value(QStringLiteral("scene")).toObject()
                       .value(QStringLiteral("objects")).toArray();
    QCOMPARE(objects.size(), 1);
    QCOMPARE(objects.first().toObject().value(QStringLiteral("kind")).toString(),
             QStringLiteral("text"));
    QVERIFY(objects.first().toObject().value(QStringLiteral("outlineD")).toString()
                .startsWith(QStringLiteral("M")));

    const auto imagePath = directory.filePath(QStringLiteral("source.png"));
    QImage source(32, 16, QImage::Format_ARGB32_Premultiplied);
    source.fill(QColor(QStringLiteral("#202020")));
    QVERIFY(source.save(imagePath, "PNG"));
    const auto image = adapter.importImage(3, imagePath, QStringLiteral("image/png"), 40.0, 20.0);
    QVERIFY2(image.ok, qPrintable(image.message));
    QCOMPARE(image.payload.value(QStringLiteral("revision")).toInt(), 5);
    snapshot = adapter.snapshot();
    QVERIFY2(snapshot.ok, qPrintable(snapshot.message));
    objects = snapshot.payload.value(QStringLiteral("scene")).toObject()
                  .value(QStringLiteral("objects")).toArray();
    QCOMPARE(objects.size(), 2);
    QCOMPARE(objects.last().toObject().value(QStringLiteral("kind")).toString(),
             QStringLiteral("image"));
    QVERIFY(QFileInfo::exists(directory.path() + QStringLiteral("/media-project/assets/")
                              + objects.last().toObject().value(QStringLiteral("assetHash")).toString()));

    const auto jobPath = directory.filePath(QStringLiteral("media.gcode"));
    const auto started = adapter.startCam(
        5, {{QStringLiteral("profileId"), QStringLiteral("cavo-virtual-c-v1")},
            {QStringLiteral("profileVersion"), QStringLiteral("1")},
            {QStringLiteral("jobOutputPath"), jobPath}});
    QVERIFY2(started.ok, qPrintable(started.message));
    PortResult cam;
    for (int attempt = 0; attempt < 5000; ++attempt) {
        cam = adapter.pollCam();
        QVERIFY2(cam.ok, qPrintable(cam.message));
        if (cam.payload.value(QStringLiteral("state")).toString() != QStringLiteral("running"))
            break;
        QTest::qWait(1);
    }
    QCOMPARE(cam.payload.value(QStringLiteral("state")).toString(), QStringLiteral("succeeded"));
    const auto preview = cam.payload.value(QStringLiteral("preview")).toObject();
    QVERIFY(!preview.value(QStringLiteral("segments")).toArray().isEmpty());
    QVERIFY(!preview.value(QStringLiteral("rasterRows")).toArray().isEmpty());
    QVERIFY(QFileInfo(jobPath).size() > 0);
}

void SessionTests::makerSdkUpdatesTextWithoutLosingObjectProperties()
{
    const QString libraryPath = QString::fromUtf8(CAVO_TEST_MAKER_LIBRARY);
    if (!QFileInfo::exists(libraryPath))
        QSKIP("maker-sdk release library is not built");
    const auto font = QStringLiteral(CAVO_DEFAULT_EXAMPLES_ROOT)
        + QStringLiteral("/studio-nameplate/assets/bfb7bb691513f12e734dc346c03a03f784912432d7e3fa8e56efcf906fe86b3d");
    QTemporaryDir directory;
    cavo::project::MakerSdkAdapter adapter(libraryPath);
    QVERIFY(adapter.createProject(directory.filePath(QStringLiteral("text-project"))).ok);
    const auto added = adapter.addText(1, QStringLiteral("original"), font, QStringLiteral("NotoSans-Regular"));
    QVERIFY2(added.ok, qPrintable(added.message));
    auto snapshot = adapter.snapshot();
    auto original = snapshot.payload.value(QStringLiteral("scene")).toObject()
                        .value(QStringLiteral("objects")).toArray().first().toObject();
    original.insert(QStringLiteral("transform"), QJsonArray{0.0, 1.5, -1.5, 0.0, 70.0, 35.0});
    original.insert(QStringLiteral("extensions"), QJsonObject{{QStringLiteral("custom"), true}});
    const auto revision = added.payload.value(QStringLiteral("revision")).toInteger();
    const auto placed = adapter.applyCommands(revision, {{QStringLiteral("edits"), QJsonArray{
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("deleteObjects")},
                    {QStringLiteral("ids"), QJsonArray{original.value(QStringLiteral("id"))}}},
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("addObject")},
                    {QStringLiteral("object"), original}}}}});
    QVERIFY2(placed.ok, qPrintable(placed.message));
    const auto before = placed.payload.value(QStringLiteral("revision")).toInteger();
    const auto updated = adapter.updateText(before, original, QStringLiteral("new text"));
    QVERIFY2(updated.ok, qPrintable(updated.message));
    QCOMPARE(updated.payload.value(QStringLiteral("revision")).toInteger(), before + 1);
    snapshot = adapter.snapshot();
    const auto objects = snapshot.payload.value(QStringLiteral("scene")).toObject()
                             .value(QStringLiteral("objects")).toArray();
    QCOMPARE(objects.size(), 1);
    const auto edited = objects.first().toObject();
    QCOMPARE(edited.value(QStringLiteral("content")).toString(), QStringLiteral("new text"));
    QVERIFY(edited.value(QStringLiteral("outlineD")) != original.value(QStringLiteral("outlineD")));
    for (const auto *key : {"id", "layerId", "transform", "output", "fontRef", "laser", "extensions"})
        QCOMPARE(edited.value(QLatin1String(key)), original.value(QLatin1String(key)));
    const auto undone = adapter.applyCommands(before + 1, {{QStringLiteral("action"), QStringLiteral("undoRefresh")}});
    QVERIFY2(undone.ok, qPrintable(undone.message));
    snapshot = adapter.snapshot();
    QCOMPARE(snapshot.payload.value(QStringLiteral("scene")).toObject()
                 .value(QStringLiteral("objects")).toArray().first().toObject(), original);
    const auto redone = adapter.applyCommands(before + 2, {{QStringLiteral("action"), QStringLiteral("redoRefresh")}});
    QVERIFY2(redone.ok, qPrintable(redone.message));
    snapshot = adapter.snapshot();
    QCOMPARE(snapshot.payload.value(QStringLiteral("scene")).toObject()
                 .value(QStringLiteral("objects")).toArray().first().toObject(), edited);
}

void SessionTests::inlineTextPreviewUsesSdkLayoutAndOneTransaction()
{
    const auto font = QStringLiteral("/System/Library/Fonts/Supplemental/Arial Unicode.ttf");
    if (!QFileInfo::exists(font))
        QSKIP("Unicode text fixture font is unavailable");
    QTemporaryDir directory;
    cavo::project::ProjectSession session(std::make_unique<cavo::project::MakerSdkAdapter>(
        QString::fromUtf8(CAVO_TEST_MAKER_LIBRARY)));
    if (!session.sdkAvailable()) QSKIP("maker-sdk release library is unavailable");
    QVERIFY(session.createProject(directory.filePath(QStringLiteral("inline-text"))));
    QTRY_VERIFY_WITH_TIMEOUT(!session.busy(), 5000);
    QVERIFY(session.addText(QStringLiteral("A ffi"), font, QStringLiteral("ArialUnicodeMS")));
    QTRY_VERIFY_WITH_TIMEOUT(!session.busy() && session.sceneObjects().size() == 1, 5000);
    auto original = QJsonObject::fromVariantMap(session.sceneObjects().first().toMap());
    original.remove(QStringLiteral("pathData")); original.remove(QStringLiteral("fontSource"));
    const QVariantList matrix{-0.8, 0.35, 0.2, 1.15, 180.0, 110.0};
    original.insert(QStringLiteral("transform"), QJsonArray::fromVariantList(matrix));
    QVERIFY(session.replaceObject(original));
    QTRY_VERIFY_WITH_TIMEOUT(!session.busy(), 5000);
    const auto before = session.revision();
    const auto id = original.value(QStringLiteral("id")).toString();
    QQuickWindow window;
    window.resize(900, 600);
    cavo::canvas::BatchCanvas canvas(window.contentItem());
    canvas.setWidth(900); canvas.setHeight(600);
    canvas.setSceneObjects(session.sceneObjects());
    canvas.setSelectedObjectId(id);
    connect(&session, &cavo::project::ProjectSession::sceneChanged, &canvas,
            [&] { canvas.setSceneObjects(session.sceneObjects()); });
    cavo::canvas::InlineTextInput editor(&canvas);
    editor.setWidth(900); editor.setHeight(600);
    editor.setProject(&session); editor.setCanvas(&canvas); editor.setEditable(true);
    connect(&session, &cavo::project::ProjectSession::busyChanged, &editor,
            [&] { editor.setEditable(!session.busy()); });
    window.show();
    editor.begin(id);
    QVERIFY(editor.editing());
    QSignalSpy busy(&session, &cavo::project::ProjectSession::busyChanged);
    QInputMethodEvent preedit(QStringLiteral("铭牌"), {
        QInputMethodEvent::Attribute(QInputMethodEvent::Cursor, 1, 1, {})});
    QCoreApplication::sendEvent(&editor, &preedit);
    QTRY_VERIFY_WITH_TIMEOUT(editor.layoutReady(), 5000);
    QCOMPARE(editor.preeditText(), QStringLiteral("铭牌"));
    QCOMPARE(canvas.textPreview().value(QStringLiteral("content")).toString(), QStringLiteral("铭牌"));
    QCOMPARE(canvas.textPreview().value(QStringLiteral("transform")).toList(), matrix);
    QCOMPARE(canvas.textPreview().value(QStringLiteral("fontRef")), original.value(QStringLiteral("fontRef")).toVariant());
    QCOMPARE(session.revision(), before);
    QCOMPARE(busy.size(), 0);
    QCOMPARE(session.sceneObjects().first().toMap().value(QStringLiteral("content")).toString(), QStringLiteral("A ffi"));
    QVERIFY(editor.cursorRectangle().width() > 1);
    QCOMPARE(editor.inputMethodQuery(Qt::ImSurroundingText).toString(), QStringLiteral("A ffi"));
    QCOMPARE(editor.inputMethodQuery(Qt::ImCursorPosition).toInt(), 0);

    QInputMethodEvent committed;
    committed.setCommitString(QStringLiteral("铭牌A"));
    QCoreApplication::sendEvent(&editor, &committed);
    QTRY_VERIFY_WITH_TIMEOUT(editor.layoutReady(), 5000);
    QCOMPARE(editor.text(), QStringLiteral("铭牌A"));
    QVERIFY(editor.preeditText().isEmpty());
    QCOMPARE(session.revision(), before);
    const auto preview = canvas.textPreview();
    const auto corners = canvas.selectionCorners();
    editor.finish();
    QTRY_VERIFY_WITH_TIMEOUT(!session.busy() && !editor.editing(), 5000);
    QCOMPARE(session.revision(), before + 1);
    QVERIFY(canvas.textPreview().isEmpty());
    const auto result = session.sceneObjects().first().toMap();
    QCOMPARE(result.value(QStringLiteral("outlineD")), preview.value(QStringLiteral("outlineD")));
    QCOMPARE(result.value(QStringLiteral("glyphs")), preview.value(QStringLiteral("glyphs")));
    QCOMPARE(result.value(QStringLiteral("transform")).toList(), matrix);
    QCOMPARE(canvas.selectionCorners(), corners);
    session.undo();
    QTRY_VERIFY_WITH_TIMEOUT(!session.busy(), 5000);
    QCOMPARE(session.sceneObjects().first().toMap().value(QStringLiteral("content")).toString(), QStringLiteral("A ffi"));
    session.redo();
    QTRY_VERIFY_WITH_TIMEOUT(!session.busy(), 5000);
    QCOMPARE(session.sceneObjects().first().toMap().value(QStringLiteral("content")).toString(), QStringLiteral("铭牌A"));

    QSignalSpy requests(&session, &cavo::project::ProjectSession::textPreviewRequested);
    editor.begin(id);
    QInputMethodEvent pending;
    pending.setCommitString(QStringLiteral("取消的新文字"));
    QCoreApplication::sendEvent(&editor, &pending);
    QTRY_VERIFY_WITH_TIMEOUT(!requests.isEmpty(), 5000);
    const auto obsoleteRequest = requests.last().first().toULongLong();
    const auto cancelRevision = session.revision();
    editor.cancel();
    session.textPreviewFinished(obsoleteRequest, true, {}, {
        {QStringLiteral("sourceRevision"), static_cast<qint64>(cancelRevision)},
        {QStringLiteral("text"), QJsonObject::fromVariantMap(preview)}});
    QTest::qWait(150);
    QVERIFY(!editor.editing());
    QVERIFY(canvas.textPreview().isEmpty());
    QCOMPARE(session.revision(), cancelRevision);

    editor.begin(id);
    QInputMethodEvent spaces;
    spaces.setCommitString(QStringLiteral("   "));
    QCoreApplication::sendEvent(&editor, &spaces);
    QTRY_VERIFY_WITH_TIMEOUT(!editor.errorMessage().isEmpty(), 5000);
    editor.finish();
    QCOMPARE(session.revision(), cancelRevision);
    QCOMPARE(session.sceneObjects().first().toMap().value(QStringLiteral("content")).toString(), QStringLiteral("铭牌A"));
    editor.cancel();
}

void SessionTests::makerSdkReplacesObjectTransform()
{
    const QString libraryPath = QString::fromUtf8(CAVO_TEST_MAKER_LIBRARY);
    if (!QFileInfo::exists(libraryPath))
        QSKIP("maker-sdk release library is not built");
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    cavo::project::MakerSdkAdapter adapter(libraryPath);
    QVERIFY(adapter.createProject(directory.path() + QStringLiteral("/transform-project")).ok);
    QJsonObject object{
        {QStringLiteral("id"), QStringLiteral("movable")},
        {QStringLiteral("layerId"), QStringLiteral("layer-default")},
        {QStringLiteral("name"), QStringLiteral("movable")},
        {QStringLiteral("transform"), QJsonArray{1.0, 0.0, 0.0, 1.0, 20.0, 20.0}},
        {QStringLiteral("output"), true},
        {QStringLiteral("kind"), QStringLiteral("path")},
        {QStringLiteral("d"), QStringLiteral("M0 0 L20 0 L20 10 L0 10 Z")},
        {QStringLiteral("fillRule"), QStringLiteral("nonzero")},
        {QStringLiteral("laser"),
         QJsonObject{{QStringLiteral("mode"), QStringLiteral("cut")},
                     {QStringLiteral("powerPercent"), 20.0},
                     {QStringLiteral("feedMmMin"), 800.0},
                     {QStringLiteral("repeat"), 1},
                     {QStringLiteral("airAssist"), false}}},
        {QStringLiteral("extensions"), QJsonObject{}}};
    QVERIFY(adapter.applyCommands(
        1, {{QStringLiteral("edits"),
             QJsonArray{QJsonObject{{QStringLiteral("kind"), QStringLiteral("addObject")},
                                    {QStringLiteral("object"), object}}}}}).ok);

    object.insert(QStringLiteral("transform"),
                  QJsonArray{0.0, 1.1, -1.1, 0.0, 42.0, 36.0});
    auto laser = object.value(QStringLiteral("laser")).toObject();
    laser.insert(QStringLiteral("powerPercent"), 37.5);
    laser.insert(QStringLiteral("feedMmMin"), 640.0);
    laser.insert(QStringLiteral("repeat"), 2);
    object.insert(QStringLiteral("laser"), laser);
    const QJsonArray edits{
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("deleteObjects")},
                    {QStringLiteral("ids"), QJsonArray{QStringLiteral("movable")}}},
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("addObject")},
                    {QStringLiteral("object"), object}}};
    const auto replaced = adapter.applyCommands(
        2, {{QStringLiteral("edits"), edits}});
    QVERIFY2(replaced.ok, qPrintable(replaced.message));
    QCOMPARE(replaced.payload.value(QStringLiteral("revision")).toInt(), 3);
    const auto snapshot = adapter.snapshot();
    QVERIFY2(snapshot.ok, qPrintable(snapshot.message));
    const auto objects = snapshot.payload.value(QStringLiteral("scene")).toObject()
                             .value(QStringLiteral("objects")).toArray();
    QCOMPARE(objects.size(), 1);
    QCOMPARE(objects.first().toObject().value(QStringLiteral("transform")).toArray(),
             object.value(QStringLiteral("transform")).toArray());
    const auto storedLaser = objects.first().toObject().value(QStringLiteral("laser")).toObject();
    QCOMPARE(storedLaser.value(QStringLiteral("powerPercent")).toDouble(), 37.5);
    QCOMPARE(storedLaser.value(QStringLiteral("feedMmMin")).toDouble(), 640.0);
    QCOMPARE(storedLaser.value(QStringLiteral("repeat")).toInt(), 2);
}

void SessionTests::projectSessionSyncsManualAndAiScene()
{
    const QString libraryPath = QString::fromUtf8(CAVO_TEST_MAKER_LIBRARY);
    if (!QFileInfo::exists(libraryPath))
        QSKIP("maker-sdk release library is not built");
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.path() + QStringLiteral("/shared-scene");
    cavo::project::ProjectSession session(
        std::make_unique<cavo::project::MakerSdkAdapter>(libraryPath));
    QVERIFY(session.createProject(root));
    QTRY_COMPARE_WITH_TIMEOUT(session.revision(), 1ULL, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(session.sceneObjects().size(), 0, 5000);

    const auto object = [](const QString &id, double x) {
        return QJsonObject{
            {QStringLiteral("id"), id},
            {QStringLiteral("layerId"), QStringLiteral("layer-default")},
            {QStringLiteral("name"), id},
            {QStringLiteral("transform"), QJsonArray{1.0, 0.0, 0.0, 1.0, x, 20.0}},
            {QStringLiteral("output"), true},
            {QStringLiteral("kind"), QStringLiteral("path")},
            {QStringLiteral("d"), QStringLiteral("M0 0 L20 0 L20 10 L0 10 Z")},
            {QStringLiteral("fillRule"), QStringLiteral("nonzero")},
            {QStringLiteral("laser"),
             QJsonObject{{QStringLiteral("mode"), QStringLiteral("cut")},
                         {QStringLiteral("powerPercent"), 20.0},
                         {QStringLiteral("feedMmMin"), 800.0},
                         {QStringLiteral("repeat"), 1},
                         {QStringLiteral("airAssist"), false}}},
            {QStringLiteral("extensions"), QJsonObject{}}};
    };
    QVERIFY(session.applyCommand(QStringLiteral("addObject"),
                                 {{QStringLiteral("object"), object(QStringLiteral("manual"), 20.0)}}));
    QTRY_COMPARE_WITH_TIMEOUT(session.revision(), 2ULL, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(session.sceneObjects().size(), 1, 5000);

    QVERIFY(session.checkoutWorkspace());
    QTRY_COMPARE_WITH_TIMEOUT(session.workspaceState(), QStringLiteral("unchanged"), 5000);
    const auto workspaceScene = root + QStringLiteral("/workspace/scene.json");
    QFile input(workspaceScene);
    QVERIFY(input.open(QIODevice::ReadOnly));
    auto sceneDocument = QJsonDocument::fromJson(input.readAll());
    input.close();
    QVERIFY(sceneDocument.isObject());
    auto scene = sceneDocument.object();
    auto objects = scene.value(QStringLiteral("objects")).toArray();
    objects.append(object(QStringLiteral("ai-refresh"), 70.0));
    scene.insert(QStringLiteral("objects"), objects);
    QSaveFile output(workspaceScene);
    QVERIFY(output.open(QIODevice::WriteOnly));
    const auto sceneBytes = QJsonDocument(scene).toJson(QJsonDocument::Indented);
    QCOMPARE(output.write(sceneBytes), sceneBytes.size());
    QVERIFY(output.commit());

    QVERIFY(session.checkWorkspace());
    QTRY_COMPARE_WITH_TIMEOUT(session.workspaceState(), QStringLiteral("changed"), 5000);
    QVERIFY(session.refreshWorkspace());
    QTRY_COMPARE_WITH_TIMEOUT(session.revision(), 3ULL, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(session.sceneObjects().size(), 2, 5000);
    QCOMPARE(session.sceneObjects().last().toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("ai-refresh"));
    session.undo();
    QTRY_COMPARE_WITH_TIMEOUT(session.sceneObjects().size(), 1, 5000);
    QTRY_VERIFY(!session.busy());
    session.undo();
    QTRY_COMPARE_WITH_TIMEOUT(session.sceneObjects().size(), 0, 5000);
    QTRY_VERIFY(!session.busy());
    session.redo();
    QTRY_COMPARE_WITH_TIMEOUT(session.sceneObjects().size(), 1, 5000);
    QTRY_VERIFY(!session.busy());
    session.redo();
    QTRY_COMPARE_WITH_TIMEOUT(session.sceneObjects().size(), 2, 5000);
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

void SessionTests::archiveMetadataUsesCommittedFormatAndPreservesWarnings()
{
    QTemporaryDir directory;
    FakeAssetServer server;
    QVERIFY(server.listening());
    cavo::community::AssetService assets;
    assets.setConfiguration(server.baseUrl(), QStringLiteral("archive-version-test"));
    QSignalSpy uploaded(&assets, &cavo::community::AssetService::artifactUploaded);
    QSignalSpy failed(&assets, &cavo::community::AssetService::failed);
    for (const auto &scenario : {QStringLiteral("v3"), QStringLiteral("v4"), QStringLiteral("unsaved-v4")}) {
        const auto root = directory.filePath(scenario);
        cavo::project::MakerSdkAdapter adapter(QStringLiteral(CAVO_TEST_MAKER_LIBRARY));
        if (scenario == QStringLiteral("v4")) {
            QVERIFY(adapter.createProject(root).ok);
        } else {
            QVERIFY(QDir().mkpath(root));
            const auto fixture = QStringLiteral(CAVO_TEST_MAKER_SDK_ROOT "/contracts/fixtures/cavo-v3/basic-path/");
            for (const auto &file : {QStringLiteral("manifest.json"), QStringLiteral("scene.json")})
                QVERIFY(QFile::copy(fixture + file, root + "/" + file));
            QVERIFY(adapter.openProject(root).ok);
        }
        const int committedVersion = scenario == QStringLiteral("v4") ? 4 : 3;
        const auto initial = adapter.snapshot();
        QCOMPARE(initial.payload.value("formatVersion").toInt(), committedVersion);
        QVERIFY(adapter.saveProject(initial.payload.value("revision").toInteger()).ok);
        if (scenario == QStringLiteral("unsaved-v4")) {
            const auto revision = adapter.snapshot().payload.value("revision");
            QVERIFY(adapter.applyCommands(revision.toInteger(), {{"edits", QJsonArray{QJsonObject{
                {"kind", "setObjectBorder"}, {"id", "plate-a"},
                {"border", QJsonObject{{"style", QJsonObject{{"kind", "solid"}}},
                    {"paddingMm", 3}, {"output", false}, {"laser", QJsonValue::Null}}}}}}}).ok);
            const auto workspace = adapter.snapshot().payload;
            QCOMPARE(workspace.value("formatVersion").toInt(), 4);
            QVERIFY(workspace.value("dirty").toBool());
        }
        QVERIFY(QDir().mkpath(root + "/derived"));
        QFile coverPointer(root + "/derived/COVER");
        QVERIFY(coverPointer.open(QIODevice::WriteOnly));
        coverPointer.write("invalid cover pointer");
        coverPointer.close();
        const auto archive = directory.filePath(scenario + ".cavo");
        const auto started = adapter.startExportArchive(archive);
        QVERIFY2(started.ok, qPrintable(started.message));
        PortResult exported;
        for (int attempt = 0; attempt < 5000; ++attempt) {
            exported = adapter.pollArchive();
            QVERIFY2(exported.ok, qPrintable(exported.message));
            if (exported.payload.value("state").toString() == QStringLiteral("succeeded")) break;
            QTest::qWait(1);
        }
        QCOMPARE(exported.payload.value("state").toString(), QStringLiteral("succeeded"));
        QCOMPARE(exported.payload.value("formatVersion").toInt(), committedVersion);
        const auto warnings = exported.payload.value("warnings").toArray();
        QCOMPARE(warnings.size(), 1);
        QVERIFY(warnings.first().toString().contains(QStringLiteral("invalid cover pointer")));
        QVERIFY(adapter.startImportArchive(archive, root + "-imported").ok);
        PortResult imported;
        for (int attempt = 0; attempt < 5000; ++attempt) {
            imported = adapter.pollArchive();
            QVERIFY2(imported.ok, qPrintable(imported.message));
            if (imported.payload.value("state").toString() == QStringLiteral("succeeded")) break;
            QTest::qWait(1);
        }
        QCOMPARE(imported.payload.value("state").toString(), QStringLiteral("succeeded"));
        // Import reads the archive manifest, independently of the original workspace.
        QCOMPARE(adapter.snapshot().payload.value("formatVersion"), exported.payload.value("formatVersion"));
        if (scenario == QStringLiteral("unsaved-v4"))
            QVERIFY(adapter.snapshot().payload.value("scene").toObject().value("objects").toArray()
                        .first().toObject().value("border").isUndefined());
        uploaded.clear();
        assets.uploadFile(QStringLiteral("project"), archive, QStringLiteral("application/zip"),
                          exported.payload.value("formatVersion").toInt());
        QTRY_COMPARE_WITH_TIMEOUT(uploaded.size(), 1, 5000);
        QVERIFY(failed.isEmpty());
        QCOMPARE(uploaded.first().at(1).toMap().value("format_version").toInt(), committedVersion);
    }
}

QTEST_MAIN(SessionTests)
#include "session_tests.moc"
