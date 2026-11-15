#include "app/community/community_service.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

namespace {

class CommunityServer final : public QObject {
public:
    CommunityServer()
    {
        connect(&server, &QTcpServer::newConnection, this, [this] {
            while (auto *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] { receive(socket); });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        server.listen(QHostAddress::LocalHost, 0);
    }

    QString url(const QString &path = {}) const
    {
        return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()) + path;
    }

    QVariantMap cover(const QByteArray &bytes, const QString &mime = "image/png")
    {
        const auto hash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        const auto key = "owners/" + QString(64, 'a') + "/" + hash.left(32);
        objects.insert(key, bytes);
        return {{"kind", "thumbnail"}, {"url", "cavo-object:" + key}, {"mime_type", mime},
                {"sha256", hash}, {"size_bytes", bytes.size()}};
    }

    static QJsonObject work(const QString &id, const QVariantList &artifacts = {})
    {
        return {{"work_id", id}, {"title", "Community work"}, {"description", "A real artifact reference"},
                {"artifacts", QJsonArray::fromVariantList(artifacts)}};
    }

    void release()
    {
        if (held) send(held, heldBytes, "image/png");
        held.clear();
    }

    void releaseReplies()
    {
        for (const auto &entry : heldReplies)
            if (entry.first) send(entry.first, entry.second, "application/json");
        heldReplies.clear();
    }

    QTcpServer server;
    QJsonArray works;
    QJsonObject detail;
    QHash<QString, QJsonObject> details;
    QHash<QString, QByteArray> objects;
    int tickets = 0;
    int lists = 0;
    bool holdDownloads = false;
    bool holdLists = false;
    bool holdDetails = false;
    bool ignoreOffset = false;
    QList<int> offsets;
    QList<QPair<QPointer<QTcpSocket>, QByteArray>> heldReplies;
    QPointer<QTcpSocket> held;

private:
    static void send(QTcpSocket *socket, const QByteArray &bytes, const QByteArray &type,
                     const QByteArray &headers = {})
    {
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: " + type + "\r\nContent-Length: "
                      + QByteArray::number(bytes.size()) + "\r\n" + headers + "Connection: close\r\n\r\n" + bytes);
        socket->disconnectFromHost();
    }

    void receive(QTcpSocket *socket)
    {
        auto &bytes = buffers[socket];
        bytes += socket->readAll();
        const auto end = bytes.indexOf("\r\n\r\n");
        if (end < 0) return;
        const auto lines = bytes.left(end).split('\n');
        qint64 length = 0;
        for (const auto &line : lines)
            if (line.toLower().startsWith("content-length:")) length = line.mid(15).trimmed().toLongLong();
        if (bytes.size() < end + 4 + length) return;
        const auto path = lines.first().split(' ').value(1);
        const auto request = QJsonDocument::fromJson(bytes.mid(end + 4, length)).object();
        buffers.remove(socket);
        if (path.startsWith("/object/")) {
            const auto payload = objects.value(QString::fromUtf8(path.mid(8)));
            if (holdDownloads) { held = socket; heldBytes = payload; }
            else send(socket, payload, "image/png");
            return;
        }
        QJsonObject response;
        QByteArray headers;
        bool holdReply = false;
        if (path == "/v1/files/downloads") {
            ++tickets;
            response = {{"method", "GET"}, {"url", url("/object/" + request.value("object_key").toString())}};
        } else {
            const auto method = request.value("method").toString();
            if (method == "notifications/initialized") {
                send(socket, {}, "application/json"); return;
            }
            QJsonObject result;
            if (method == "initialize") {
                result = {{"protocolVersion", "2025-11-25"}};
                headers = "Mcp-Session-Id: cover-test\r\n";
            } else {
                const auto tool = request.value("params").toObject().value("name").toString();
                const auto args = request.value("params").toObject().value("arguments").toObject();
                QJsonArray summaries;
                if (tool == "work.list") {
                    ++lists;
                    const auto offset = args.value("offset").toInt();
                    const auto limit = args.value("limit").toInt();
                    offsets.append(offset);
                    const auto start = ignoreOffset ? 0 : offset;
                    for (int i = start; i < qMin(start + limit, int(works.size())); ++i) {
                        const auto value = works.at(i);
                        auto summary = value.toObject();
                        for (const auto &artifact : summary.value("artifacts").toArray())
                            if (artifact.toObject().value("kind") == "thumbnail") summary.insert("thumbnail", artifact);
                        summary.remove("artifacts");
                        summaries.append(summary);
                    }
                }
                holdReply = (tool == "work.list" && holdLists) || (tool == "work.get" && holdDetails);
                const auto selected = details.value(args.value("work_id").toString(), detail);
                result = {{"structuredContent", tool == "work.list" ? QJsonObject{{"items", summaries}} : selected}};
            }
            response = {{"jsonrpc", "2.0"}, {"id", request.value("id")}, {"result", result}};
        }
        const auto encoded = QJsonDocument(response).toJson(QJsonDocument::Compact);
        if (holdReply) heldReplies.append({socket, encoded});
        else send(socket, encoded, "application/json", headers);
    }

    QHash<QTcpSocket *, QByteArray> buffers;
    QByteArray heldBytes;
};

QByteArray imageBytes(const char *format = "PNG", QSize size = {12, 16})
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(Qt::cyan);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, format);
    return bytes;
}

QByteArray png() { return imageBytes(); }

QString coverState(const cavo::community::CommunityService &service, int index = 0)
{
    return service.works().value(index).toMap().value("coverState").toString();
}

} // namespace

class CommunityTests final : public QObject {
    Q_OBJECT
private slots:
    void verifiedDownloadAndCache();
    void missingInvalidAndCorruptCovers();
    void lateCoverDoesNotRestoreOldList();
    void projectOpenability();
    void modelOpenability();
    void jpegAndDescriptorIsolation();
    void paginationAccumulates();
    void paginationMustProgress();
    void staleListAndEndpointReplies();
    void latestDetailWins();
    void mismatchedDetailRejected();
    void coverRetryAfterRefresh();
};

void CommunityTests::verifiedDownloadAndCache()
{
    CommunityServer server;
    QVERIFY(server.server.isListening());
    QTemporaryDir cache;
    const auto artifact = server.cover(png());
    server.works = {CommunityServer::work("one", {artifact}), CommunityServer::work("two", {artifact})};
    {
        cavo::community::CommunityService service;
        service.setEndpoint(server.url("/mcp"));
        service.setCoverConfiguration(server.url(), "test-owner", cache.path());
        service.listWorks();
        QTRY_COMPARE(coverState(service), "ready");
        QCOMPARE(coverState(service, 1), "ready");
        QCOMPARE(server.tickets, 1);
        QCOMPARE(server.lists, 1);
        const auto source = service.works().first().toMap().value("coverSource").toUrl();
        QVERIFY(source.isLocalFile());
        QFile file(source.toLocalFile());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), png());
        server.detail = CommunityServer::work("one", {artifact});
        service.getWork("one");
        QTRY_COMPARE(service.workDetail().value("coverState").toString(), "ready");
        QCOMPARE(server.tickets, 1);
        QSignalSpy changed(&service, &cavo::community::CommunityService::worksChanged);
        service.setCoverConfiguration({}, {}, cache.path());
        QCOMPARE(coverState(service), "unconfigured");
        QVERIFY(service.works().first().toMap().value("coverSource").toUrl().isEmpty());
        QVERIFY(changed.count() > 0);
    }
    cavo::community::CommunityService reopened;
    reopened.setEndpoint(server.url("/mcp"));
    reopened.setCoverConfiguration(server.url(), "test-owner", cache.path());
    reopened.listWorks();
    QTRY_COMPARE(coverState(reopened), "ready");
    QCOMPARE(server.tickets, 1);
}

void CommunityTests::missingInvalidAndCorruptCovers()
{
    CommunityServer server;
    QVERIFY(server.server.isListening());
    QTemporaryDir cache;
    auto badHash = server.cover(png());
    badHash.insert("sha256", QString(64, 'b'));
    const auto corruptPng = server.cover("not a PNG");
    auto oversized = server.cover(png());
    oversized.insert("size_bytes", 9 * 1024 * 1024);
    server.works = {CommunityServer::work("missing"), CommunityServer::work("digest", {badHash}),
                    CommunityServer::work("decode", {corruptPng}), CommunityServer::work("oversize", {oversized})};
    cavo::community::CommunityService service;
    service.setEndpoint(server.url("/mcp"));
    service.setCoverConfiguration(server.url(), "test-owner", cache.path());
    service.listWorks();
    QTRY_COMPARE(service.works().size(), 4);
    QCOMPARE(coverState(service), "missing");
    QTRY_COMPARE(coverState(service, 1), "error");
    QTRY_COMPARE(coverState(service, 2), "error");
    QCOMPARE(coverState(service, 3), "error");
    QCOMPARE(server.tickets, 2);
    QCOMPARE(service.state(), "ready");
    for (const auto &work : service.works()) QVERIFY(work.toMap().value("coverSource").toUrl().isEmpty());
}

void CommunityTests::lateCoverDoesNotRestoreOldList()
{
    CommunityServer server;
    QVERIFY(server.server.isListening());
    QTemporaryDir cache;
    const auto artifact = server.cover(png());
    server.works = {CommunityServer::work("old", {artifact})};
    server.holdDownloads = true;
    cavo::community::CommunityService service;
    service.setEndpoint(server.url("/mcp"));
    service.setCoverConfiguration(server.url(), "test-owner", cache.path());
    service.listWorks();
    QTRY_VERIFY(!server.held.isNull());
    server.works = {CommunityServer::work("new")};
    service.listWorks();
    QTRY_COMPARE(service.works().first().toMap().value("work_id").toString(), "new");
    QSignalSpy changed(&service, &cavo::community::CommunityService::worksChanged);
    server.release();
    QTest::qWait(80);
    QCOMPARE(service.works().size(), 1);
    QCOMPARE(service.works().first().toMap().value("work_id").toString(), "new");
    QCOMPARE(coverState(service), "missing");
    QCOMPARE(changed.count(), 0);
}

void CommunityTests::projectOpenability()
{
    CommunityServer server;
    QVERIFY(server.server.isListening());
    auto project = server.cover("project bytes");
    project.insert("kind", "project");
    project.insert("mime_type", "application/zip");
    project.insert("format_version", 4);
    cavo::community::CommunityService service;
    service.setEndpoint(server.url("/mcp"));
    auto get = [&](const QString &id, const QVariantList &artifacts) {
        server.detail = CommunityServer::work(id, artifacts);
        service.getWork(id);
        QTRY_COMPARE(service.workDetail().value("work_id").toString(), id);
    };
    get("image-only", {});
    QVERIFY(!service.workDetailOpenable());
    get("valid", {project});
    QVERIFY(service.workDetailOpenable());
    get("duplicate", {project, project});
    QVERIFY(!service.workDetailOpenable());
    project.insert("format_version", 0);
    get("unversioned", {project});
    QVERIFY(!service.workDetailOpenable());
    project.insert("format_version", 4);
    project.insert("sha256", "bad-digest");
    get("invalid", {project});
    QVERIFY(!service.workDetailOpenable());
}

void CommunityTests::modelOpenability()
{
    CommunityServer server;
    auto model = server.cover("GLB bytes", "model/gltf-binary");
    model.insert("kind", "model");
    const auto thumbnail = server.cover(png());
    cavo::community::CommunityService service;
    service.setEndpoint(server.url("/mcp"));
    int serial = 0;
    auto get = [&](QVariantList artifacts, QString support = "asset") {
        const auto id = QString::number(++serial);
        server.detail = CommunityServer::work(id, artifacts);
        server.detail.insert("support", support);
        service.getWork(id);
        QTRY_COMPARE(service.workDetail().value("work_id").toString(), id);
    };
    get({model, thumbnail});
    QVERIFY(service.workDetailOpenable());
    QCOMPARE(service.workDetailImportArtifact(), model);
    get({model}); QVERIFY(!service.workDetailOpenable());
    get({model, model, thumbnail}); QVERIFY(!service.workDetailOpenable());
    get({model, thumbnail}, "inspiration"); QVERIFY(!service.workDetailOpenable());
    model.insert("format_version", 4);
    get({model, thumbnail}); QVERIFY(!service.workDetailOpenable());
    model.remove("format_version");
    model.insert("size_bytes", 10.5);
    get({model, thumbnail}); QVERIFY(!service.workDetailOpenable());
    model.insert("size_bytes", "10");
    get({model, thumbnail}); QVERIFY(!service.workDetailOpenable());
    model.insert("size_bytes", 256LL * 1024 * 1024 + 1);
    get({model, thumbnail}); QVERIFY(!service.workDetailOpenable());
    model.insert("size_bytes", 10); model.insert("url", "https://example.invalid/model.glb");
    get({model, thumbnail}); QVERIFY(!service.workDetailOpenable());
}

void CommunityTests::jpegAndDescriptorIsolation()
{
    CommunityServer server;
    QVERIFY(server.server.isListening());
    QTemporaryDir cache;
    const auto jpeg = imageBytes("JPEG");
    QVERIFY(!jpeg.isEmpty());
    const auto validJpeg = server.cover(jpeg, "image/jpeg");
    auto fakePng = validJpeg;
    fakePng.insert("mime_type", "image/png");
    auto wrongSize = validJpeg;
    wrongSize.insert("size_bytes", jpeg.size() + 1);
    const auto validPng = server.cover(png());
    auto fakeJpeg = validPng;
    fakeJpeg.insert("mime_type", "image/jpeg");
    const auto tooWide = server.cover(imageBytes("PNG", {8193, 1}));
    server.works = {CommunityServer::work("jpeg", {validJpeg}), CommunityServer::work("png", {validPng}),
        CommunityServer::work("fake-png", {fakePng}), CommunityServer::work("size", {wrongSize}),
        CommunityServer::work("fake-jpeg", {fakeJpeg}), CommunityServer::work("wide", {tooWide})};
    cavo::community::CommunityService service;
    service.setEndpoint(server.url("/mcp"));
    service.setCoverConfiguration(server.url(), "test-owner", cache.path());
    service.listWorks();
    QTRY_COMPARE(coverState(service), "ready");
    QTRY_COMPARE(coverState(service, 1), "ready");
    for (int i = 2; i < 6; ++i) {
        QTRY_COMPARE(coverState(service, i), "error");
        QVERIFY(service.works().at(i).toMap().value("coverSource").toUrl().isEmpty());
    }
    const auto path = service.works().first().toMap().value("coverSource").toUrl().toLocalFile();
    QVERIFY(path.endsWith(".jpg"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), jpeg);
    QVERIFY(service.works().at(1).toMap().value("coverSource").toUrl().toLocalFile().endsWith(".png"));
    QVERIFY(!QFile::exists(cache.filePath(validJpeg.value("sha256").toString() + ".png")));
    QVERIFY(!QFile::exists(cache.filePath(validPng.value("sha256").toString() + ".jpg")));
    QVERIFY(!QFile::exists(cache.filePath(tooWide.value("sha256").toString() + ".png")));
    const auto tickets = server.tickets;
    cavo::community::CommunityService reopened;
    reopened.setEndpoint(server.url("/mcp"));
    reopened.setCoverConfiguration(server.url(), "test-owner", cache.path());
    server.works = {CommunityServer::work("jpeg", {validJpeg}), CommunityServer::work("png", {validPng})};
    reopened.listWorks();
    QTRY_COMPARE(coverState(reopened), "ready");
    QTRY_COMPARE(coverState(reopened, 1), "ready");
    QCOMPARE(server.tickets, tickets);
}

void CommunityTests::paginationAccumulates()
{
    CommunityServer server;
    QVERIFY(server.server.isListening());
    for (int i = 0; i < 40; ++i) server.works.append(CommunityServer::work(QString::number(i)));
    cavo::community::CommunityService service;
    service.setEndpoint(server.url("/mcp"));
    QList<int> sizes;
    connect(&service, &cavo::community::CommunityService::worksChanged, this, [&] { sizes.append(service.works().size()); });
    service.listWorks();
    QTRY_COMPARE(service.state(), "ready");
    QCOMPARE(service.works().size(), 40);
    QCOMPARE(service.totalWorks(), 40);
    QCOMPARE(server.offsets, (QList<int>{0, 12, 24, 36}));
    QCOMPARE(sizes, (QList<int>{12, 24, 36, 40}));
    for (int i = 0; i < 40; ++i) QCOMPARE(service.works().at(i).toMap().value("work_id").toString(), QString::number(i));
    server.works = {CommunityServer::work("replacement")};
    service.listWorks();
    QTRY_COMPARE(service.totalWorks(), 1);
    QCOMPARE(service.works().first().toMap().value("work_id").toString(), "replacement");
    server.works = {CommunityServer::work("a"), CommunityServer::work("b")};
    service.listWorks(0, 2);
    QTRY_COMPARE(service.totalWorks(), 2);
    QCOMPARE(server.offsets.last(), 2); // An exact page needs the terminal empty page.
}

void CommunityTests::paginationMustProgress()
{
    CommunityServer server;
    QVERIFY(server.server.isListening());
    server.ignoreOffset = true;
    server.works = {CommunityServer::work("same")};
    cavo::community::CommunityService service;
    service.setEndpoint(server.url("/mcp"));
    service.listWorks(0, 1);
    QTRY_COMPARE(service.state(), "error");
    QCOMPARE(server.lists, 2);
    QCOMPARE(service.works().size(), 1);
    QCOMPARE(service.totalWorks(), -1);
}

void CommunityTests::staleListAndEndpointReplies()
{
    CommunityServer server;
    CommunityServer next;
    QVERIFY(server.server.isListening() && next.server.isListening());
    server.works = {CommunityServer::work("old")};
    server.holdLists = true;
    cavo::community::CommunityService service;
    service.setEndpoint(server.url("/mcp"));
    service.listWorks();
    QTRY_COMPARE(server.heldReplies.size(), 1);
    server.holdLists = false;
    server.works = {CommunityServer::work("new")};
    service.listWorks();
    QTRY_COMPARE(service.state(), "ready");
    server.releaseReplies();
    QTest::qWait(80);
    QCOMPARE(service.works().first().toMap().value("work_id").toString(), "new");
    server.holdLists = true;
    service.listWorks();
    QTRY_COMPARE(server.heldReplies.size(), 1);
    next.works = {CommunityServer::work("other-endpoint")};
    service.setEndpoint(next.url("/mcp"));
    service.listWorks();
    QTRY_COMPARE(service.state(), "ready");
    QSignalSpy changed(&service, &cavo::community::CommunityService::worksChanged);
    server.releaseReplies();
    QTest::qWait(80);
    QCOMPARE(service.works().first().toMap().value("work_id").toString(), "other-endpoint");
    QCOMPARE(changed.count(), 0);
}

void CommunityTests::latestDetailWins()
{
    CommunityServer server;
    QVERIFY(server.server.isListening());
    auto project = server.cover("project bytes");
    project.insert("kind", "project");
    project.insert("mime_type", "application/zip");
    project.insert("format_version", 4);
    server.details.insert("a", CommunityServer::work("a", {project}));
    server.details.insert("b", CommunityServer::work("b"));
    cavo::community::CommunityService service;
    service.setEndpoint(server.url("/mcp"));
    service.getWork("a");
    QTRY_VERIFY(service.workDetailOpenable());
    server.holdDetails = true;
    service.getWork("a");
    QVERIFY(!service.workDetailOpenable());
    QTRY_COMPARE(server.heldReplies.size(), 1);
    server.holdDetails = false;
    service.getWork("b");
    QVERIFY(service.workDetail().isEmpty());
    QTRY_COMPARE(service.workDetail().value("work_id").toString(), "b");
    QVERIFY(!service.workDetailOpenable());
    QSignalSpy changed(&service, &cavo::community::CommunityService::workDetailChanged);
    server.releaseReplies();
    QTest::qWait(80);
    QCOMPARE(service.workDetail().value("work_id").toString(), "b");
    QVERIFY(!service.workDetailOpenable());
    QCOMPARE(changed.count(), 0);
}

void CommunityTests::mismatchedDetailRejected()
{
    CommunityServer server;
    QVERIFY(server.server.isListening());
    server.detail = CommunityServer::work("unexpected");
    cavo::community::CommunityService service;
    service.setEndpoint(server.url("/mcp"));
    service.getWork("requested");
    QTRY_COMPARE(service.state(), "error");
    QVERIFY(service.workDetail().isEmpty());
    QVERIFY(!service.workDetailOpenable());
}

void CommunityTests::coverRetryAfterRefresh()
{
    CommunityServer server;
    QVERIFY(server.server.isListening());
    QTemporaryDir cache;
    const auto artifact = server.cover(png());
    server.works = {CommunityServer::work("retry", {artifact})};
    server.objects.clear();
    cavo::community::CommunityService service;
    service.setEndpoint(server.url("/mcp"));
    service.setCoverConfiguration(server.url(), "test-owner", cache.path());
    service.listWorks();
    QTRY_COMPARE(coverState(service), "error");
    server.cover(png());
    service.listWorks();
    QTRY_COMPARE(coverState(service), "ready");
    QCOMPARE(server.tickets, 2);
}

QTEST_GUILESS_MAIN(CommunityTests)
#include "community_tests.moc"
