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

    QVariantMap cover(const QByteArray &bytes)
    {
        const auto hash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        const auto key = "owners/" + QString(64, 'a') + "/" + hash.left(32);
        objects.insert(key, bytes);
        return {{"kind", "thumbnail"}, {"url", "cavo-object:" + key}, {"mime_type", "image/png"},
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

    QTcpServer server;
    QJsonArray works;
    QJsonObject detail;
    QHash<QString, QByteArray> objects;
    int tickets = 0;
    int lists = 0;
    bool holdDownloads = false;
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
                QJsonArray summaries;
                if (tool == "work.list") {
                    ++lists;
                    for (const auto &value : works) {
                        auto summary = value.toObject();
                        for (const auto &artifact : summary.value("artifacts").toArray())
                            if (artifact.toObject().value("kind") == "thumbnail") summary.insert("thumbnail", artifact);
                        summary.remove("artifacts");
                        summaries.append(summary);
                    }
                }
                result = {{"structuredContent", tool == "work.list" ? QJsonObject{{"items", summaries}} : detail}};
            }
            response = {{"jsonrpc", "2.0"}, {"id", request.value("id")}, {"result", result}};
        }
        send(socket, QJsonDocument(response).toJson(QJsonDocument::Compact), "application/json", headers);
    }

    QHash<QTcpSocket *, QByteArray> buffers;
    QByteArray heldBytes;
};

QByteArray png()
{
    QImage image(12, 16, QImage::Format_RGB32);
    image.fill(Qt::cyan);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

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

QTEST_GUILESS_MAIN(CommunityTests)
#include "community_tests.moc"
