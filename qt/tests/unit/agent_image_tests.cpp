#include "app/agent/agent_session.h"
#include "app/agent/mako_worker.h"

#include <QDataStream>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QLibrary>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using cavo::agent::AgentSession;

class AgentImageTests final : public QObject {
    Q_OBJECT
    QLibrary fixture{QString::fromUtf8(CAVO_IMAGE_FIXTURE)};
    QByteArray previousLibrary;
    QTemporaryDir settingsDirectory;
    cavo::agent::AgentSettings settings{settingsDirectory.filePath("agent.json")};
    using Reset = void (*)();
    using Reject = void (*)(bool);
    using Record = int32_t (*)(uint8_t *, size_t, size_t *);
    Reset reset = nullptr;
    Reset finish = nullptr;
    Reject reject = nullptr;
    Record readRecord = nullptr;

    QJsonObject record() {
        size_t size = 0;
        readRecord(nullptr, 0, &size);
        QByteArray bytes(size, Qt::Uninitialized);
        readRecord(reinterpret_cast<uint8_t *>(bytes.data()), bytes.size(), &size);
        return QJsonDocument::fromJson(bytes).object();
    }
    QString image(const QTemporaryDir &dir, const char *name = "reference.png", const char *format = "PNG") {
        QImage pixels(32, 24, QImage::Format_RGB32);
        pixels.fill(Qt::cyan);
        const auto path = dir.filePath(QString::fromLatin1(name));
        return pixels.save(path, format) ? path : QString{};
    }
    QByteArray bytes(const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return {};
        return file.readAll();
    }
    void checkFrame(const QByteArray &expected, const QByteArray &mime) {
        const auto frame = QByteArray::fromBase64(record().value("images").toString().toLatin1());
        QDataStream input(frame);
        input.setByteOrder(QDataStream::LittleEndian);
        quint32 count, dataLength;
        quint16 mimeLength;
        quint8 kind;
        input >> count >> kind >> mimeLength;
        QCOMPARE(count, 1U);
        QCOMPARE(kind, 1);
        QByteArray actualMime(mimeLength, Qt::Uninitialized);
        QCOMPARE(input.readRawData(actualMime.data(), mimeLength), mimeLength);
        QCOMPARE(actualMime, mime);
        input >> dataLength;
        QByteArray data(dataLength, Qt::Uninitialized);
        QCOMPARE(input.readRawData(data.data(), dataLength), dataLength);
        QCOMPARE(QByteArray::fromBase64(data), expected);
        QVERIFY(input.atEnd());
    }

private slots:
    void initTestCase() {
        previousLibrary = qgetenv("CAVO_MAKO_CORE_LIBRARY");
        QVERIFY(fixture.load());
        reset = reinterpret_cast<Reset>(fixture.resolve("cavo_fixture_reset"));
        finish = reinterpret_cast<Reset>(fixture.resolve("cavo_fixture_finish"));
        reject = reinterpret_cast<Reject>(fixture.resolve("cavo_fixture_reject"));
        readRecord = reinterpret_cast<Record>(fixture.resolve("cavo_fixture_record"));
        QVERIFY(reset && finish && reject && readRecord);
    }
    void init() {
        reset();
        QVERIFY(settings.save("http://127.0.0.1:9/v1", "fixture-model", "fixture-key-not-real", true));
        qputenv("CAVO_MAKO_CORE_LIBRARY", CAVO_IMAGE_FIXTURE);
    }
    void cleanupTestCase() {
        if (previousLibrary.isNull()) qunsetenv("CAVO_MAKO_CORE_LIBRARY");
        else qputenv("CAVO_MAKO_CORE_LIBRARY", previousLibrary);
    }
    void selectionSnapshotsWithoutSubmission() {
        QTemporaryDir dir;
        const auto path = image(dir, "misleading.jpg");
        const auto original = bytes(path);
        AgentSession session(nullptr, {}, &settings);
        QSignalSpy submissions(&session, &AgentSession::submitRequested);
        QVERIFY(session.attachImage(QUrl::fromLocalFile(path), session.inputRevision()));
        QCOMPARE(session.imageAttachment().value("mime").toString(), "image/png");
        const auto preview = session.imageAttachment().value("url").toUrl().toLocalFile();
        QVERIFY(QFile::remove(path));
        QCOMPARE(bytes(preview), original);
        QCOMPARE(submissions.size(), 0);
        QCOMPARE(record().value("engineCount").toInt(), 0);
        QVERIFY(session.messages().isEmpty());
        QVERIFY(!session.submit("   "));
        QCOMPARE(bytes(preview), original);
        const auto oldRevision = session.inputRevision();
        session.clearImage();
        QVERIFY(session.inputRevision() > oldRevision);
        QVERIFY(session.imageAttachment().isEmpty());
        QVERIFY(!QFile::exists(preview));
    }
    void invalidSelectionsRetainDraft() {
        QTemporaryDir dir;
        AgentSession session(nullptr, {}, &settings);
        QSignalSpy failures(&session, &AgentSession::submissionRejected);
        QVERIFY(session.attachImage(QUrl::fromLocalFile(image(dir)), session.inputRevision()));
        const auto draft = session.imageAttachment();
        QVERIFY(!session.attachImage(QUrl("https://example.invalid/photo.png"), session.inputRevision()));
        QFile invalid(dir.filePath("invalid.png"));
        QVERIFY(invalid.open(QIODevice::WriteOnly));
        invalid.write("not an image"); invalid.close();
        QVERIFY(!session.attachImage(QUrl::fromLocalFile(invalid.fileName()), session.inputRevision()));
        QVERIFY(invalid.resize(8 * 1024 * 1024 + 1));
        QVERIFY(!session.attachImage(QUrl::fromLocalFile(invalid.fileName()), session.inputRevision()));
        QImage tooWide(8193, 1, QImage::Format_RGB32); tooWide.fill(Qt::black);
        QVERIFY(tooWide.save(dir.filePath("wide.png")));
        QVERIFY(!session.attachImage(QUrl::fromLocalFile(dir.filePath("wide.png")), session.inputRevision()));
        QCOMPARE(session.imageAttachment(), draft);
        QCOMPARE(failures.size(), 4);
        const auto stale = session.inputRevision();
        session.clearImage();
        QVERIFY(!session.attachImage(QUrl::fromLocalFile(image(dir)), stale));
        QVERIFY(session.imageAttachment().isEmpty());
    }
    void explicitSendAcknowledgementBusyAndCancel() {
        QTemporaryDir dir;
        const auto path = image(dir);
        const auto original = bytes(path);
        AgentSession session(nullptr, {}, &settings);
        QSignalSpy started(&session, &AgentSession::submissionStarted);
        QVERIFY(session.attachImage(QUrl::fromLocalFile(path), session.inputRevision()));
        const auto preview = session.imageAttachment().value("url").toUrl().toLocalFile();
        QFile::remove(path);
        QVERIFY(session.submit("参考这张图片设计铭牌"));
        QVERIFY(!session.imageAttachment().isEmpty());
        QVERIFY(!session.submit("不能重复发送"));
        QCOMPARE(session.state(), "running");
        QTRY_COMPARE(started.size(), 1);
        QVERIFY(session.imageAttachment().isEmpty());
        QCOMPARE(session.state(), "running");
        QCOMPARE(session.messages().size(), 1);
        QCOMPARE(session.messages().first().toMap().value("image").toMap().value("url").toUrl().toLocalFile(), preview);
        checkFrame(original, "image/png");
        QCOMPARE(record().value("submitImage").toInt(), 1);
        QVERIFY(record().value("config").toObject().value("image_support").toBool());
        QVERIFY(!record().value("config").toObject().value("builtin_tools").toBool());
        session.cancel();
        QTRY_COMPARE(session.state(), "ready");
        QCOMPARE(record().value("cancelCount").toInt(), 1);
        QVERIFY(QFile::exists(preview));
        QVERIFY(session.submit("继续文字修改"));
        QTRY_COMPARE(started.size(), 2);
        QCOMPARE(record().value("continueText").toInt(), 1);
        finish();
        QTRY_COMPARE(session.state(), "ready");
        const auto jpeg = image(dir, "next.jpg", "JPEG");
        QVERIFY(session.attachImage(QUrl::fromLocalFile(jpeg), session.inputRevision()));
        QVERIFY(session.submit("再参考这张"));
        QTRY_COMPARE(started.size(), 3);
        QCOMPARE(record().value("continueImage").toInt(), 1);
        checkFrame(bytes(jpeg), "image/jpeg");
        finish();
        QTRY_COMPARE(session.state(), "ready");
        session.clearImage();
        QVERIFY(QFile::exists(preview));
    }
    void rejectedRunRetainsInputAndCanRetry() {
        QTemporaryDir dir;
        AgentSession session(nullptr, {}, &settings);
        QVERIFY(session.attachImage(QUrl::fromLocalFile(image(dir)), session.inputRevision()));
        const auto draft = session.imageAttachment();
        QSignalSpy started(&session, &AgentSession::submissionStarted);
        QSignalSpy failed(&session, &AgentSession::submissionRejected);
        reject(true);
        QVERIFY(session.submit("保留此输入"));
        QTRY_COMPARE(session.state(), "error");
        QCOMPARE(failed.size(), 1);
        QCOMPARE(started.size(), 0);
        QCOMPARE(session.imageAttachment(), draft);
        QVERIFY(session.messages().isEmpty());
        reject(false);
        QVERIFY(session.submit("保留此输入"));
        QTRY_COMPARE(started.size(), 1);
        QVERIFY(session.imageAttachment().isEmpty());
        session.cancel();
        QTRY_COMPARE(session.state(), "ready");
    }
    void immediateStopKeepsTranscriptPreview() {
        QTemporaryDir dir;
        AgentSession session(nullptr, {}, &settings);
        QVERIFY(session.attachImage(QUrl::fromLocalFile(image(dir)), session.inputRevision()));
        const auto preview = session.imageAttachment().value("url").toUrl().toLocalFile();
        QVERIFY(session.submit("发送后立即停止"));
        session.cancel();
        QTRY_COMPARE(session.state(), "ready");
        QCOMPARE(session.messages().size(), 2);
        session.clearImage();
        QVERIFY(QFile::exists(preview));
        QCOMPARE(session.messages().first().toMap().value("image").toMap().value("url").toUrl().toLocalFile(), preview);
    }
    void unavailableRuntimeRetainsLocalDraft() {
        QTemporaryDir dir;
        qputenv("CAVO_MAKO_CORE_LIBRARY", dir.filePath("missing.dylib").toUtf8());
        AgentSession session(nullptr, {}, &settings);
        QVERIFY(!session.configured());
        QVERIFY(session.attachImage(QUrl::fromLocalFile(image(dir)), session.inputRevision()));
        const auto draft = session.imageAttachment();
        QSignalSpy failed(&session, &AgentSession::submissionRejected);
        QVERIFY(!session.submit("先保留本地图片"));
        QCOMPARE(failed.size(), 1);
        QCOMPARE(failed.first().first().toString(), "agent_unavailable");
        QCOMPARE(session.imageAttachment(), draft);
        QCOMPARE(record().value("engineCount").toInt(), 0);
    }
    void olderLibraryKeepsTextAndRejectsImage() {
        qputenv("CAVO_MAKO_CORE_LIBRARY", CAVO_LEGACY_FIXTURE);
        QTemporaryDir dir;
        AgentSession session(nullptr, {}, &settings);
        QSignalSpy started(&session, &AgentSession::submissionStarted);
        QSignalSpy failed(&session, &AgentSession::submissionRejected);
        QVERIFY(session.submit("旧库文字仍可发送"));
        QTRY_COMPARE(started.size(), 1);
        session.cancel();
        QTRY_COMPARE(session.state(), "ready");
        QVERIFY(session.attachImage(QUrl::fromLocalFile(image(dir)), session.inputRevision()));
        QVERIFY(session.submit("不要丢掉图片"));
        QTRY_COMPARE(session.state(), "error");
        QCOMPARE(started.size(), 1);
        QCOMPARE(failed.last().first().toString(), "agent_images_unavailable");
        QVERIFY(!session.imageAttachment().isEmpty());
        QCOMPARE(session.messages().size(), 2);
    }
    void textOnlyCapabilityDoesNotDiscardImageHistory() {
        QTemporaryDir dir;
        AgentSession session(nullptr, {}, &settings);
        QVERIFY(session.attachImage(QUrl::fromLocalFile(image(dir)), session.inputRevision()));
        QVERIFY(session.submit("image history"));
        QTRY_COMPARE(session.messages().size(), 1);
        session.cancel(); QTRY_COMPARE(session.state(), "ready");
        const auto history = session.messages();
        QVERIFY(settings.save("http://127.0.0.1:9/v1", "text-only", "fake-text-key", false));
        session.setDraft("retain this draft");
        QSignalSpy rejected(&session, &AgentSession::submissionRejected);
        QVERIFY(!session.submit(session.draft()));
        QCOMPARE(rejected.last().first().toString(), "agent_image_history");
        QCOMPARE(session.messages(), history);
        QCOMPARE(session.draft(), "retain this draft");
        QCOMPARE(record().value("engineCount").toInt(), 1);
    }
};

QTEST_GUILESS_MAIN(AgentImageTests)
#include "agent_image_tests.moc"
