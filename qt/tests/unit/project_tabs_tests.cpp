#include "app/shell/app_controller.h"
#include "app/community/example_projects.h"
#include "app/project/surface_binding.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLibrary>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <utility>

using cavo::shell::AppController;

namespace {
bool settled(AppController &app) { return !app.projectOpening() && !app.project()->busy(); }
QJsonObject fixtureRecord(QLibrary &fixture)
{
    const auto read = reinterpret_cast<int (*)(uint8_t *, size_t, size_t *)>(fixture.resolve("cavo_fixture_record"));
    QByteArray bytes(65536, '\0'); size_t size = 0;
    if (!read || read(reinterpret_cast<uint8_t *>(bytes.data()), bytes.size(), &size)) return {};
    return QJsonDocument::fromJson(bytes.left(size)).object();
}

class JobAssetServer : public QObject {
public:
    QTcpServer server;
    QList<QPointer<QTcpSocket>> held;
    QByteArray uploaded;
    bool holdUploads = false;
    int downloadTickets = 0;
    JobAssetServer()
    {
        server.listen(QHostAddress::LocalHost);
        connect(&server, &QTcpServer::newConnection, this, [this] {
            while (auto *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                    auto bytes = socket->property("request").toByteArray() + socket->readAll();
                    socket->setProperty("request", bytes);
                    const auto end = bytes.indexOf("\r\n\r\n"); if (end < 0 || socket->property("handled").toBool()) return;
                    int length = 0;
                    for (auto header : bytes.left(end).split('\n'))
                        if (header.toLower().startsWith("content-length:")) length = header.mid(15).trimmed().toInt();
                    if (bytes.size() < end + 4 + length) return;
                    socket->setProperty("handled", true);
                    QJsonObject response;
                    if (bytes.startsWith("POST /v1/files/uploads ")) {
                        response = {{"method", "PUT"}, {"object_key", "owned-job"}, {"url", base() + "/put"}};
                        if (holdUploads) { socket->setProperty("response", response); held.append(socket); return; }
                    } else if (bytes.startsWith("PUT /put ")) uploaded = bytes.mid(end + 4, length);
                    else if (bytes.startsWith("POST /v1/files/downloads ")) {
                        ++downloadTickets; response = {{"method", "GET"}, {"url", base() + "/job"}};
                    }
                    reply(socket, response);
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }
    QString base() const { return QString("http://127.0.0.1:%1").arg(server.serverPort()); }
    static void reply(QTcpSocket *socket, const QJsonObject &response)
    {
        const auto body = QJsonDocument(response).toJson(QJsonDocument::Compact);
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
            + QByteArray::number(body.size()) + "\r\n\r\n" + body);
        socket->disconnectFromHost();
    }
    void release()
    {
        for (auto socket : std::exchange(held, {}))
            if (socket && socket->state() == QAbstractSocket::ConnectedState)
                reply(socket, socket->property("response").toJsonObject());
    }
};
}

class ProjectTabsTests : public QObject {
    Q_OBJECT
private slots:
    void appearancePreferencesKeepLightAndDarkIndependent();
    void realHandlesHistoryAndCanonicalReuse();
    void nativeCheckpointHistoryIsolatedAcrossContexts();
    void retainedCloseSaveAndExit();
    void failedCloseSaveRetainsContext();
    void agentIsolationAndSourceTools();
    void mixedScenesAndPausedPoints();
    void delayedCoverKeepsSource();
    void camAndDeviceOwnership();
    void jobPreparationAndConfirmationGuards_data();
    void jobPreparationAndConfirmationGuards();
    void jobRestartRechecksOwnerAndArtifact_data();
    void jobRestartRechecksOwnerAndArtifact();
    void cancelledPreparationIgnoresLateTransfer();
    void publishPreparationKeepsSource();
};

void ProjectTabsTests::appearancePreferencesKeepLightAndDarkIndependent()
{
    QSettings settings;
    const QStringList keys{"appearance/darkMode", "appearance/lightTheme", "appearance/darkTheme"};
    QVariantMap previous;
    for (const auto &key : keys) { previous.insert(key, settings.value(key)); settings.remove(key); }
    const auto restore = qScopeGuard([&] {
        for (const auto &key : keys) {
            if (previous.value(key).isValid()) settings.setValue(key, previous.value(key));
            else settings.remove(key);
        }
    });
    settings.setValue("appearance/darkMode", false);
    {
        AppController app;
        QCOMPARE(app.themeName(), "laser");
        for (const auto *name : {"laser", "gradient", "lavender", "tiffany", "orange", "apricot", "yellow", "cabernet", "glacier", "blue", "teal", "green", "coral"}) {
            app.setThemeName(name); QCOMPARE(app.themeName(), name);
        }
        app.setThemeName("cabernet"); app.setDarkMode(true); QCOMPARE(app.themeName(), "laser");
        app.setThemeName("glacier"); app.setDarkMode(false); QCOMPARE(app.themeName(), "cabernet");
        app.setDarkMode(true); QCOMPARE(app.themeName(), "glacier");
        app.setThemeName("invalid-theme"); QCOMPARE(app.themeName(), "glacier");
    }
    {
        AppController reopened;
        QVERIFY(reopened.darkMode()); QCOMPARE(reopened.themeName(), "glacier");
        reopened.setDarkMode(false); QCOMPARE(reopened.themeName(), "cabernet");
    }
    settings.setValue("appearance/lightTheme", "invalid-theme");
    settings.setValue("appearance/darkTheme", "pine");
    {
        AppController migrated;
        QCOMPARE(migrated.themeName(), "laser"); migrated.setDarkMode(true); QCOMPARE(migrated.themeName(), "green");
    }
    settings.setValue("appearance/lightTheme", "tiffany");
    settings.setValue("appearance/darkTheme", "tiffany");
    {
        AppController existing;
        QCOMPARE(existing.themeName(), "tiffany");
        existing.setDarkMode(false); QCOMPARE(existing.themeName(), "tiffany");
        existing.setThemeName("gradient"); existing.setDarkMode(true); existing.setThemeName("lavender");
    }
    {
        AppController reopened;
        QCOMPARE(reopened.themeName(), "lavender");
        reopened.setDarkMode(false); QCOMPARE(reopened.themeName(), "gradient");
    }
    settings.setValue("appearance/lightTheme", "invalid");
    settings.setValue("appearance/darkTheme", "invalid");
    AppController invalid;
    QCOMPARE(invalid.themeName(), "laser"); invalid.setDarkMode(true); QCOMPARE(invalid.themeName(), "laser");
}

void ProjectTabsTests::realHandlesHistoryAndCanonicalReuse()
{
    QTemporaryDir dir;
    AppController app;
    QVERIFY(app.createProject("A", dir.path()));
    // A second click while opening must not allocate another SDK handle.
    QVERIFY(!app.createProject("duplicate", dir.path()));
    QTRY_VERIFY(settled(app));
    auto *a = app.project(); const auto idA = app.activeContextId();
    QCOMPARE(app.projectTabs().size(), 1);
    app.addRectangle(); QTRY_VERIFY(!a->busy());
    QVERIFY(a->dirty() && a->canUndo());
    const auto contentA = a->sceneObjects(); const auto revisionA = a->revision();
    const auto selectedA = app.selectedObjectId();
    app.setViewState({{"inspectorTab", "process"}});
    QVERIFY(app.createProject("B", dir.path())); QTRY_VERIFY(settled(app));
    auto *b = app.project(); const auto idB = app.activeContextId();
    QVERIFY(a != b);
    // The same object ID is valid in separate real SDK projects.
    QVERIFY(b->addObject(QJsonObject::fromVariantMap(contentA[0].toMap())));
    QTRY_VERIFY(!b->busy());
    const auto contentB = b->sceneObjects(); const auto revisionB = b->revision();
    QVERIFY(app.activateProject(idA));
    QCOMPARE(app.project(), a); QCOMPARE(a->revision(), revisionA);
    QCOMPARE(a->sceneObjects(), contentA); QCOMPARE(app.selectedObjectId(), selectedA);
    QCOMPARE(app.viewState().value("inspectorTab").toString(), QString("process"));
    a->undo(); QTRY_VERIFY(!a->busy()); QVERIFY(a->sceneObjects().isEmpty());
    QCOMPARE(b->revision(), revisionB); QCOMPARE(b->sceneObjects(), contentB);
    QVERIFY(app.activateProject(idB)); b->undo(); QTRY_VERIFY(!b->busy());
    QVERIFY(b->sceneObjects().isEmpty()); QVERIFY(a->canRedo());
    QVERIFY(QFile::link(a->projectRoot(), dir.filePath("alias-A")));
    QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(dir.filePath("alias-A"))));
    QCOMPARE(app.project(), a); QCOMPARE(app.projectTabs().size(), 2);
    QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(dir.filePath("missing"))));
    QTRY_VERIFY(!app.projectOpening()); QCOMPARE(app.project(), a);
    QCOMPARE(app.projectTabs().size(), 2);
    QSignalSpy creationFailed(&app, &AppController::projectCreationFailed);
    QVERIFY(app.createProject("A", dir.path())); // Worker-side create failure must also clear pending state.
    QTRY_VERIFY(!app.projectOpening()); QCOMPARE(app.project(), a);
    QCOMPARE(creationFailed.size(), 1);
    QCOMPARE(app.projectTabs().size(), 2);
}

void ProjectTabsTests::nativeCheckpointHistoryIsolatedAcrossContexts()
{
    QTemporaryDir dir; AppController app;
    QString error;
    const auto aRoot = dir.filePath("A"), bRoot = dir.filePath("B");
    QVERIFY(cavo::community::copyExampleProject(QStringLiteral(CAVO_DEFAULT_EXAMPLES_ROOT) + "/desk-chair", aRoot, error));
    QVERIFY(cavo::community::copyExampleProject(QStringLiteral(CAVO_DEFAULT_EXAMPLES_ROOT) + "/desk-chair", bRoot, error));
    QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(aRoot))); QTRY_VERIFY(settled(app));
    auto *a = app.project(); const auto idA = app.activeContextId();
    const auto original = a->space3d();
    auto params = QJsonObject::fromVariantMap(app.scene3d()->furnitureParams());
    params.insert("tableLengthMm", 1250);
    QVERIFY(a->generateFurniture(a->revision(), params)); QTRY_VERIFY(!a->busy());
    const auto generatedA = a->space3d();
    QVERIFY(a->renameProject("A edited")); QTRY_VERIFY(!a->busy());
    const auto titleA = a->title();
    QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(bRoot))); QTRY_VERIFY(settled(app));
    auto *b = app.project(); const auto idB = app.activeContextId();
    params.insert("tableLengthMm", 1300);
    QVERIFY(b->generateFurniture(b->revision(), params)); QTRY_VERIFY(!b->busy());
    const auto generatedB = b->space3d(); const auto revisionB = b->revision();
    // Both handles start their native stack at checkpoint-1; replay must stay with its owner.
    QVERIFY(app.activateProject(idA));
    a->undo(); QTRY_VERIFY(!a->busy());
    QVERIFY(a->title() != titleA); QCOMPARE(a->space3d(), generatedA);
    a->undo(); QTRY_VERIFY(!a->busy()); QCOMPARE(a->space3d(), original);
    QCOMPARE(b->space3d(), generatedB); QCOMPARE(b->revision(), revisionB);
    QVERIFY(app.activateProject(idB));
    b->undo(); QTRY_VERIFY(!b->busy()); QCOMPARE(b->space3d(), original);
    QVERIFY(a->canRedo() && b->canRedo());
    QVERIFY(app.requestCloseProject(idA)); QVERIFY(app.confirmProjectClose("keep"));
    QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(aRoot))); QCOMPARE(app.project(), a);
    a->redo(); QTRY_VERIFY(!a->busy()); QCOMPARE(a->space3d(), generatedA);
    a->redo(); QTRY_VERIFY(!a->busy()); QCOMPARE(a->title(), titleA);
    QCOMPARE(b->space3d(), original);
    QVERIFY(app.activateProject(idB)); b->redo(); QTRY_VERIFY(!b->busy()); QCOMPARE(b->space3d(), generatedB);
}

void ProjectTabsTests::retainedCloseSaveAndExit()
{
    QTemporaryDir dir; AppController app;
    QVERIFY(app.createProject("A", dir.path())); QTRY_VERIFY(settled(app));
    auto *a = app.project(); const auto idA = app.activeContextId();
    app.addRectangle(); QTRY_VERIFY(!a->busy());
    QVERIFY(app.createProject("B", dir.path())); QTRY_VERIFY(settled(app));
    auto *b = app.project(); const auto idB = app.activeContextId();
    app.addRectangle(); QTRY_VERIFY(!b->busy());
    QVERIFY(app.requestCloseProject(idA));
    QCOMPARE(app.projectCloseRequest().value("id").toString(), idA);
    QVERIFY(!app.activateProject(idA));
    a->undo(); QTRY_VERIFY(!a->busy());
    QVERIFY(!app.confirmProjectClose("keep")); QCOMPARE(app.projectTabs().size(), 2);
    QVERIFY(app.confirmProjectClose("cancel")); QCOMPARE(app.projectTabs().size(), 2);
    a->redo(); QTRY_VERIFY(!a->busy());
    QVERIFY(app.requestCloseProject(idA)); QVERIFY(app.confirmProjectClose("keep"));
    QCOMPARE(app.project(), b); QCOMPARE(app.projectTabs().size(), 1);
    QVERIFY(a->dirty() && a->canUndo());
    QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(a->projectRoot())));
    QCOMPARE(app.project(), a); QCOMPARE(app.projectTabs().size(), 2);
    QVERIFY(app.requestCloseProject(idA));
    QVERIFY(!app.confirmProjectClose("save"));
    QTRY_VERIFY(app.projectCloseRequest().isEmpty()); QTRY_VERIFY(!a->busy());
    QVERIFY(!a->dirty()); QCOMPARE(app.project(), b);
    QVERIFY(app.requestCloseProject(idB)); QVERIFY(app.confirmProjectClose("keep"));
    QVERIFY(app.projectTabs().isEmpty());
    QVERIFY(!app.requestExit());
    QCOMPARE(app.projectCloseRequest().value("id").toString(), idB);
    QVERIFY(app.projectCloseRequest().value("exiting").toBool());
    QVERIFY(app.confirmProjectClose("cancel"));
    QVERIFY(!app.requestExit());
    QSignalSpy exit(&app, &AppController::exitApproved);
    QVERIFY(app.confirmProjectClose("discard")); QTRY_COMPARE(exit.size(), 1);
    QVERIFY(b->dirty()); // Exit choice does not mutate the retained SDK project.
}

void ProjectTabsTests::failedCloseSaveRetainsContext()
{
    QTemporaryDir dir; AppController app;
    QVERIFY(app.createProject("A", dir.path())); QTRY_VERIFY(settled(app));
    auto *a = app.project(); const auto idA = app.activeContextId();
    app.addRectangle(); QTRY_VERIFY(!a->busy());
    const auto root = a->projectRoot(), backup = root + ".backup";
    QVERIFY(QDir().rename(root, backup));
    QFile blocker(root); QVERIFY(blocker.open(QIODevice::WriteOnly)); blocker.close();
    QVERIFY(app.requestCloseProject(idA)); QVERIFY(!app.confirmProjectClose("save"));
    QTRY_VERIFY(!a->busy() && !app.projectCloseRequest().value("saving").toBool());
    QCOMPARE(app.projectTabs().size(), 1); QVERIFY(a->dirty());
    QCOMPARE(app.projectCloseRequest().value("id").toString(), idA);
    QVERIFY(blocker.remove()); QVERIFY(QDir().rename(backup, root));
    QVERIFY(app.confirmProjectClose("cancel"));
}

void ProjectTabsTests::agentIsolationAndSourceTools()
{
    QLibrary fixture(QStringLiteral(CAVO_IMAGE_FIXTURE)); QVERIFY(fixture.load());
    const auto reset = reinterpret_cast<void (*)()>(fixture.resolve("cavo_fixture_reset")); QVERIFY(reset); reset();
    QTemporaryDir dir; QImage pixels(12, 9, QImage::Format_RGB32); pixels.fill(Qt::yellow);
    const auto image = dir.filePath("input.png"); QVERIFY(pixels.save(image));
    AppController app;
    QVERIFY(app.agentSettings()->save("http://127.0.0.1:9/v1", "fake-project-model", "fake-project-key", true));
    QVERIFY(app.createProject("A", dir.path())); QTRY_VERIFY(settled(app));
    auto *a = app.agent(); auto *projectA = app.project(); const auto idA = app.activeContextId();
    a->setDraft("A draft"); QVERIFY(a->attachImage(QUrl::fromLocalFile(image), a->inputRevision()));
    const auto attachmentA = a->imageAttachment(); const auto pickerA = a->inputRevision();
    QVERIFY(a->submit(a->draft()));
    QVERIFY(!app.createProject("busy", dir.path()));
    QTRY_COMPARE(a->messages().size(), 1); a->cancel(); QTRY_COMPARE(a->state(), QString("ready"));
    a->setDraft("A retained"); QVERIFY(a->attachImage(QUrl::fromLocalFile(image), a->inputRevision()));
    const auto retainedA = a->imageAttachment();
    QVERIFY(app.createProject("B", dir.path())); QTRY_VERIFY(settled(app));
    auto *b = app.agent(); auto *projectB = app.project(); const auto idB = app.activeContextId();
    QVERIFY(a != b); QVERIFY(b->draft().isEmpty()); QVERIFY(b->imageAttachment().isEmpty());
    b->setDraft("B draft"); QVERIFY(b->submit(b->draft()));
    QTRY_COMPARE(b->messages().size(), 1); b->cancel(); QTRY_COMPARE(b->state(), QString("ready"));
    QVERIFY(app.activateProject(idA)); QCOMPARE(a->draft(), QString("A retained"));
    QCOMPARE(a->imageAttachment(), retainedA); QVERIFY(a->messages().size() >= 1);
    QVERIFY(!a->attachImage(QUrl::fromLocalFile(image), pickerA));
    QCOMPARE(a->imageAttachment(), retainedA);
    // Identical request IDs use each session's fixed source and completion route.
    QSignalSpy completionA(a, &cavo::agent::AgentSession::toolCompletionRequested);
    QSignalSpy completionB(b, &cavo::agent::AgentSession::toolCompletionRequested);
    emit a->hostToolRequested("same-id", "mako__project__scene", {});
    emit b->hostToolRequested("same-id", "mako__project__scene", {});
    QTRY_VERIFY(!projectA->busy() && !projectB->busy());
    QTRY_COMPARE(completionA.size(), 1); QTRY_COMPARE(completionB.size(), 1);
    QCOMPARE(completionA[0][0].toString(), QString("same-id"));
    QCOMPARE(completionB[0][0].toString(), QString("same-id"));
    QCOMPARE(qvariant_cast<QJsonObject>(completionA[0][1]).value("content").toObject().value("projectTitle").toString(), QString("A"));
    QCOMPARE(qvariant_cast<QJsonObject>(completionB[0][1]).value("content").toObject().value("projectTitle").toString(), QString("B"));
    QTRY_COMPARE(fixtureRecord(fixture).value("completions").toArray().size(), 2);
    const auto configs = fixtureRecord(fixture).value("configs").toArray(); QCOMPARE(configs.size(), 2);
    QVERIFY(configs[0].toObject().value("taskdir") != configs[1].toObject().value("taskdir"));
    const auto completions = fixtureRecord(fixture).value("completions").toArray();
    QVERIFY(completions[0].toObject().value("taskdir") != completions[1].toObject().value("taskdir"));
    QVERIFY(app.requestCloseProject(idA)); QVERIFY(app.confirmProjectClose("keep"));
    QCOMPARE(app.activeContextId(), idB); QVERIFY(app.activateProject(idA));
    QCOMPARE(app.agent(), a); QCOMPARE(a->imageAttachment(), retainedA);
    QVERIFY(!attachmentA.isEmpty());
}

void ProjectTabsTests::mixedScenesAndPausedPoints()
{
    QTemporaryDir dir; QString error;
    const auto examples = QStringLiteral(CAVO_DEFAULT_EXAMPLES_ROOT);
    QVERIFY2(cavo::community::copyExampleProject(examples + "/glass-engraving", dir.filePath("glass-A"), error), qPrintable(error));
    QVERIFY2(cavo::community::copyExampleProject(examples + "/glass-engraving", dir.filePath("glass-B"), error), qPrintable(error));
    QVERIFY2(cavo::community::copyExampleProject(examples + "/desk-chair", dir.filePath("table"), error), qPrintable(error));
    AppController app;
    QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(dir.filePath("glass-A"))));
    QTRY_VERIFY(settled(app) && !app.scene3d()->loading());
    auto *glassA = app.scene3d(); const auto idA = app.activeContextId();
    QVERIFY(glassA->hasPoints()); glassA->selectNode("mountain-instance");
    QVERIFY(glassA->generatePointPreview());
    QVERIFY(!app.createProject("preview-busy", dir.path()));
    QTRY_COMPARE_WITH_TIMEOUT(glassA->previewState(), QString("ready"), 15000);
    QTRY_VERIFY(!app.project()->busy());
    glassA->setPointProgress(.31); glassA->setSliceHeight(23); glassA->setSliceEnabled(true);
    glassA->setPlaying(true); QVERIFY(glassA->playing());
    QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(dir.filePath("glass-B"))));
    QTRY_VERIFY(settled(app) && !app.scene3d()->loading());
    auto *glassB = app.scene3d(); const auto idB = app.activeContextId();
    QVERIFY(!glassA->playing()); const auto pausedA = glassA->pointProgress();
    glassB->selectNode("mountain-instance"); QVERIFY(glassB->generatePointPreview());
    QTRY_COMPARE_WITH_TIMEOUT(glassB->previewState(), QString("ready"), 15000);
    QTRY_VERIFY(!app.project()->busy()); glassB->setPointProgress(.74);
    QVERIFY(app.openProjectDirectory(QUrl::fromLocalFile(dir.filePath("table"))));
    QTRY_VERIFY(settled(app) && !app.scene3d()->loading());
    auto *table = app.scene3d(); const auto idTable = app.activeContextId();
    QVERIFY(table->hasFurniture()); table->setViewMode("explode"); table->setExplosion(.65);
    QVERIFY(app.activateProject(idA)); QCOMPARE(app.scene3d(), glassA);
    QCOMPARE(glassA->selectedNodeId(), QString("mountain-instance"));
    QCOMPARE(glassA->pointProgress(), pausedA); QVERIFY(!glassA->playing());
    QVERIFY(glassA->sliceEnabled()); QCOMPARE(glassA->sliceHeight(), 23.);
    QVERIFY(app.activateProject(idB)); QCOMPARE(glassB->pointProgress(), .74);
    QVERIFY(app.activateProject(idTable)); QCOMPARE(table->viewMode(), QString("explode")); QCOMPARE(table->explosion(), .65);
    table->setAssemblyStep(1);
    for (const auto &mode : {"whole", "explode", "assembly", "layout"}) {
        table->setViewMode(mode);
        QVERIFY(app.activateProject(idA)); QVERIFY(app.activateProject(idTable));
        QCOMPARE(table->viewMode(), QString(mode)); QCOMPARE(table->assemblyStep(), 1);
    }
    for (const auto &entry : table->nodes()) {
        table->selectNode(entry.toMap().value("id").toString());
        if (table->canEditSurface()) break;
    }
    QVERIFY(table->beginSurfaceEdit()); const auto surface = table->surfaceTargetId();
    QVERIFY(app.activateProject(idA)); QVERIFY(!glassA->surfaceEditing());
    QVERIFY(app.activateProject(idTable)); QVERIFY(table->surfaceEditing()); QCOMPARE(table->surfaceTargetId(), surface);
    QVERIFY(app.createProject("2D", dir.path())); QTRY_VERIFY(settled(app));
    QVERIFY(app.scene3d()->nodes().isEmpty()); QVERIFY(!app.scene3d()->surfaceEditing());
    QCOMPARE(table->surfaceTargetId(), surface);
}

void ProjectTabsTests::delayedCoverKeepsSource()
{
    QTemporaryDir dir; AppController app;
    QVERIFY(app.createProject("A", dir.path())); QTRY_VERIFY(settled(app));
    auto *a = app.project(); const auto idA = app.activeContextId();
    app.addRectangle(); QTRY_VERIFY(!a->busy());
    QVERIFY(app.createProject("B", dir.path())); QTRY_VERIFY(settled(app));
    auto *b = app.project(); const auto tokenB = b->savedHeadToken();
    QVERIFY(app.activateProject(idA));
    QSignalSpy capture(&app, &AppController::coverCaptureRequested), ready(a, &cavo::project::ProjectSession::coverReady);
    QVERIFY(a->saveProject()); QTRY_VERIFY(!a->busy());
    QTRY_COMPARE(capture.size(), 1);
    const auto request = capture[0]; QCOMPARE(qvariant_cast<cavo::project::ProjectSession *>(request[0]), a);
    QVERIFY(app.activateProject(app.projectTabs()[1].toMap().value("id").toString())); QCOMPARE(app.project(), b);
    QImage image(96, 64, QImage::Format_RGB32); image.fill(Qt::blue);
    QVERIFY(image.save(request[3].toString()));
    a->completeCoverCapture(request[1].toULongLong(), true); QTRY_COMPARE(ready.size(), 1);
    QCOMPARE(app.project(), b); QCOMPARE(b->savedHeadToken(), tokenB); QVERIFY(!b->coverPending());
}

void ProjectTabsTests::camAndDeviceOwnership()
{
    QTemporaryDir dir; AppController app;
    QVERIFY(app.createProject("A", dir.path())); QTRY_VERIFY(settled(app));
    auto *a = app.project(); auto *processA = app.process(); const auto idA = app.activeContextId();
    app.addRectangle(); QTRY_VERIFY(!a->busy());
    QVERIFY(app.createProject("B", dir.path())); QTRY_VERIFY(settled(app));
    auto *b = app.project(); auto *processB = app.process(); const auto idB = app.activeContextId();
    app.addRectangle(); QTRY_VERIFY(!b->busy());
    auto *device = app.device();
    const auto deliver = [device](const QJsonObject &message) {
        return QMetaObject::invokeMethod(device, "handleMessage", Qt::DirectConnection,
            Q_ARG(QString, QString("main")), Q_ARG(QJsonObject, message));
    };
    const auto state = [&](int seq, const QString &phase, const QString &jobId) {
        return deliver({{"type", "event"}, {"method", "device.job.state"},
            {"params", QJsonObject{{"runtime_id", "tabs-fixture"},
                {"device_seq", seq}, {"phase", phase}, {"job_id", jobId}, {"simulated", true}}}});
    };
    QVERIFY(state(1, "empty", ""));
    QVERIFY(deliver({{"type", "event"}, {"method", "device.jog.position"},
        {"params", QJsonObject{{"runtime_id", "tabs-fixture"}, {"device_seq", 1}, {"homing", "unknown"}}}}));
    QVERIFY(app.activateProject(idA));
    const auto context = [&](const QString &name) {
        return QJsonObject{{"profileId", "cavo-virtual-c-v1"}, {"profileVersion", "1"},
            {"toleranceMm", .05}, {"jobOutputPath", dir.filePath(name + ".gcode")}};
    };
    // Use the real CAM entry and its actual pending state; no fabricated ready signal.
    QVERIFY(a->generateCam(context("A")));
    QVERIFY(!app.activateProject(idB)); QVERIFY(!app.requestCloseProject(idA));
    QVERIFY(!app.createProject("CAM busy", dir.path()));
    QTRY_VERIFY_WITH_TIMEOUT(!a->busy(), 10000);
    QCOMPARE(processA->state(), QString("ready")); const auto planA = processA->planId();
    QVERIFY(app.activateProject(idB)); QVERIFY(b->generateCam(context("B")));
    QTRY_VERIFY_WITH_TIMEOUT(!b->busy(), 10000);
    QCOMPARE(processB->state(), QString("ready")); const auto planB = processB->planId();
    QVERIFY(app.activateProject(idA)); QCOMPARE(processA->planId(), planA); QVERIFY(processA->canStart());

    QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto base = QString("http://127.0.0.1:%1").arg(server.serverPort());
    QByteArray uploaded;
    bool changeDuringUpload = false;
    connect(&server, &QTcpServer::newConnection, this, [&] {
        while (auto *socket = server.nextPendingConnection()) {
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                auto bytes = socket->property("request").toByteArray() + socket->readAll();
                socket->setProperty("request", bytes);
                const auto end = bytes.indexOf("\r\n\r\n"); if (end < 0) return;
                int length = 0;
                for (auto header : bytes.left(end).split('\n'))
                    if (header.toLower().startsWith("content-length:")) length = header.mid(15).trimmed().toInt();
                if (bytes.size() < end + 4 + length) return;
                QJsonObject response;
                if (bytes.startsWith("POST /v1/files/uploads "))
                    response = {{"method", "PUT"}, {"object_key", "tabs-job"}, {"url", base + "/put"}};
                else if (bytes.startsWith("PUT /put ")) {
                    uploaded = bytes.mid(end + 4, length);
                    if (changeDuringUpload)
                        deliver({{"type", "event"}, {"method", "device.job.state"},
                            {"params", QJsonObject{{"runtime_id", "tabs-fixture"}, {"device_seq", 6},
                                {"device_id", "A"}, {"phase", "empty"}, {"simulated", true}, {"capability_revision", 2}}}});
                }
                else if (bytes.startsWith("POST /v1/files/downloads "))
                    response = {{"method", "GET"}, {"url", base + "/job"}};
                const auto body = QJsonDocument(response).toJson(QJsonDocument::Compact);
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
                    + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        }
    });
    app.assets()->setConfiguration(base, "tabs-fixture");
    QList<QVariantList> requests;
    int syncs = 0;
    connect(device, &cavo::device::DeviceSession::mainRequest, this, [&](const QString &method, const QJsonObject &params) {
        if (method != "device.device.get_status") { requests.append({method, params}); return; }
        ++syncs;
        QVERIFY(state(1, "empty", ""));
        QVERIFY(deliver({{"type", "event"}, {"method", "device.jog.position"},
            {"params", QJsonObject{{"runtime_id", "tabs-fixture"}, {"device_seq", 1}, {"homing", "unknown"}}}}));
    });
    app.startJob(); QVERIFY(app.workflowBusy());
    QVERIFY(!app.activateProject(idB)); QVERIFY(!app.requestExit());
    QTRY_COMPARE(requests.size(), 1);
    QCOMPARE(syncs, 1);
    QCOMPARE(requests[0][0].toString(), QString("device.job.download"));
    QVERIFY(!uploaded.isEmpty()); QCOMPARE(uploaded.size(), processA->jobSizeBytes());
    QVERIFY(deliver({{"type", "response"}, {"_request_method", "device.job.download"},
        {"response", QJsonObject{{"ok", QJsonObject{{"accepted", "download"}, {"job_id", "owned-A"}}}}}}));
    QVERIFY(state(2, "running", "owned-A"));
    QCOMPARE(processA->state(), QString("ready")); QCOMPARE(processB->state(), QString("ready"));
    QVERIFY(!app.activateProject(idB));
    QVERIFY(deliver({{"type", "failed"}, {"reason", "fixture connection lost"}}));
    QVERIFY(device->jobDispatchPending()); QVERIFY(app.workflowBusy());
    QCOMPARE(app.project(), a); QVERIFY(!app.activateProject(idB));
    QVERIFY(state(1, "finished", "other-job")); QVERIFY(app.workflowBusy());
    QVERIFY(state(4, "finished", "owned-A")); QVERIFY(!app.workflowBusy());
    QVERIFY(!device->jobDispatchPending());
    QVERIFY(QMetaObject::invokeMethod(device, "handleConnected", Qt::DirectConnection));
    QVERIFY(state(4, "finished", "owned-A"));
    QVERIFY(deliver({{"type", "event"}, {"method", "device.jog.position"},
        {"params", QJsonObject{{"runtime_id", "tabs-fixture"}, {"device_seq", 4}, {"homing", "homed"}}}}));
    QVERIFY(app.activateProject(idB)); QCOMPARE(app.project(), b);
    QVERIFY(processB->stale()); QCOMPARE(processB->planId(), planB);
    QVERIFY(state(5, "finished", "owned-A")); QCOMPARE(app.project(), b);
    QVERIFY(b->generateCam(context("B-again"))); QTRY_VERIFY(!b->busy());
    QVERIFY(processB->canStart());
    changeDuringUpload = true; const auto before = requests.size();
    app.startJob(); QVERIFY(app.workflowBusy());
    QSignalSpy blockedTool(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
    emit app.agent()->hostToolRequested("late-write", "mako__project__apply", {});
    QCOMPARE(blockedTool.size(), 1);
    QCOMPARE(qvariant_cast<QJsonObject>(blockedTool[0][1]).value("error").toObject().value("code").toString(), QString("process_read_only"));
    QTRY_VERIFY(!app.workflowBusy());
    QCOMPARE(requests.size(), before); QVERIFY(processB->stale());
}

void ProjectTabsTests::jobPreparationAndConfirmationGuards_data()
{
    QTest::addColumn<QString>("change");
    for (const auto *name : {"confirm", "revision", "plan", "disconnect", "artifact"})
        QTest::newRow(name) << QString::fromLatin1(name);
    for (const auto *name : {"confirm", "revision", "panel", "scope", "surface", "physical", "file", "nonsim"})
        QTest::newRow(qPrintable("box-" + QString::fromLatin1(name))) << "box-" + QString::fromLatin1(name);
    for (const auto *name : {"confirm", "stop", "replace-sheet", "revision", "scope", "surface", "placement", "metadata", "file", "nonsim"})
        QTest::newRow(qPrintable("front-" + QString::fromLatin1(name))) << "front-" + QString::fromLatin1(name);
    QTest::newRow("lid-confirm") << QString("lid-confirm");
}

void ProjectTabsTests::jobPreparationAndConfirmationGuards()
{
    QFETCH(QString, change);
    const bool surface = change.startsWith("front-") || change.startsWith("lid-");
    const auto role = change.startsWith("lid-") ? QString("lid") : QString("front");
    const bool box = change.startsWith("box-") || surface;
    if (box) change = change.mid(change.indexOf('-')+1);
    QTemporaryDir dir; AppController app; JobAssetServer server;
    QVERIFY(server.server.isListening()); app.assets()->setConfiguration(server.base(), "fixture");
    QVERIFY(app.createProject("Owned preparation", dir.path())); QTRY_VERIFY(settled(app));
    if (box) {
        QFile fixture(QStringLiteral(CAVO_TEST_MAKER_SDK_ROOT) + "/contracts/fixtures/control-v1/generate-finger-joint-box.json");
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        auto design = QJsonDocument::fromJson(fixture.readAll()).object().value("design").toObject();
        if (surface) design.insert("lid", QJsonObject{{"kind", "removable"}, {"clearanceMm", 0.2}});
        QVERIFY(app.project()->generateFurnitureDesign(app.project()->revision(), design));
        QTRY_VERIFY(!app.project()->busy());
        QCOMPARE(app.scene3d()->furnitureKind(), "finger-joint-box");
        QVERIFY(!app.layout()->locked());
        if (surface) {
            for (const auto &node : app.scene3d()->renderNodes())
                if (node.furnitureRole == role) app.scene3d()->selectNode(node.id);
            QVERIFY(app.scene3d()->beginSurfaceEdit());
            app.addText("MY MAKER BOX"); QTRY_VERIFY(!app.project()->busy());
            QCOMPARE(app.scene3d()->surfaceObjects().size(), 1);
        }
    } else {
        app.addRectangle(); QTRY_VERIFY(!app.project()->busy());
        app.addMountainPattern(); QTRY_VERIFY(!app.project()->busy());
        QVERIFY(!app.layout()->photoAvailable()); QVERIFY(!app.layout()->locked());
        QVERIFY(app.layout()->materialRects().isEmpty());
    }
    const auto objects = app.project()->sceneObjects();
    const auto revision = app.project()->revision();
    if (surface && change == "replace-sheet") {
        const auto node = app.scene3d()->surfaceTargetId();
        app.scene3d()->endSurfaceEdit(); app.scene3d()->selectNode({});
        QVERIFY(app.generatePanelPreview()); QTRY_VERIFY(!app.project()->busy());
        QCOMPARE(app.process()->plan().value("coordinateSpace"), "sheet-layout");
        app.scene3d()->selectNode(node); QVERIFY(app.scene3d()->beginSurfaceEdit());
    }
    auto *device = app.device();
    const auto event = [&](const QString &method, const QJsonObject &params) {
        return QMetaObject::invokeMethod(device, "handleMessage", Qt::DirectConnection,
            Q_ARG(QString, QString("main")), Q_ARG(QJsonObject, (QJsonObject{{"type", "event"}, {"method", method}, {"params", params}})));
    };
    const auto state = [&](int seq, const QString &phase, const QString &id = "owned-job") {
        return event("device.job.state", {{"runtime_id", "host-boot"}, {"device_seq", seq}, {"phase", phase}, {"job_id", id}, {"simulated", change != "nonsim"}});
    };
    const auto position = [&](int seq, const QString &homing) {
        return event("device.jog.position", {{"runtime_id", "host-boot"}, {"device_seq", seq}, {"homing", homing}});
    };
    QVERIFY(state(1, "empty", "")); QVERIFY(position(1, "unknown"));
    QList<QVariantList> requests;
    int syncs = 0;
    connect(device, &cavo::device::DeviceSession::mainRequest, this, [&](const QString &method, const QJsonObject &params) {
        if (method != "device.device.get_status") { requests.append({method, params}); return; }
        ++syncs; QVERIFY(state(1, "empty", "")); QVERIFY(position(1, "unknown"));
    });
    QSignalSpy prompts(&app, &AppController::jobStartConfirmationRequested);
    app.prepareJob(); QVERIFY(app.workflowBusy());
    if (change == "nonsim") {
        QTRY_VERIFY_WITH_TIMEOUT(!app.workflowBusy(), 10000);
        QCOMPARE(requests.size(), 0); QVERIFY(server.uploaded.isEmpty());
        QCOMPARE(app.process()->state(), "ready");
        return;
    }
    QTRY_COMPARE_WITH_TIMEOUT(requests.size(), 1, 10000);
    QCOMPARE(syncs, 1);
    QCOMPARE(requests[0][0].toString(), "device.job.download");
    QCOMPARE(server.uploaded.size(), app.process()->jobSizeBytes());
    QVERIFY(!app.process()->jobSha256().isEmpty());
    QCOMPARE(app.project()->sceneObjects(), objects);
    QCOMPARE(app.project()->revision(), revision);
    QCOMPARE(app.process()->plan().value("sourceRevision").toULongLong(), revision);
    if (surface) {
        const auto plan = QJsonObject::fromVariantMap(app.process()->plan());
        QCOMPARE(plan.value("schemaVersion"), 2); QCOMPARE(plan.value("coordinateSpace"), "surface-local");
        QCOMPARE(plan.value("surfaceBinding").toObject().value("id"), app.scene3d()->surfaceContext().value("id"));
        QVERIFY(cavo::project::surfacePlacementMatches(plan, {{"space3d", app.project()->space3d()}, {"layers", app.project()->sceneLayers()}}));
        const auto metadata = app.process()->jobMetadata();
        QVERIFY(metadata.value("sdkDigestVerified").toBool());
        QCOMPARE(metadata.value("jobSha256").toString(), QString::fromLatin1(QCryptographicHash::hash(server.uploaded,QCryptographicHash::Sha256).toHex()));
        QCOMPARE(metadata.value("jobProfile"), plan.value("machineProfile"));
        for (const auto &op : plan.value("operations").toArray()) QVERIFY(op.toObject().value("mode") != "cut");
    } else if (box) {
        QCOMPARE(app.process()->plan().value("schemaVersion").toInt(), 3);
        QCOMPARE(app.process()->plan().value("panelLayoutId"), app.scene3d()->furnitureLayoutAudit().value("layoutId"));
        QCOMPARE(app.process()->plan().value("coordinateSpace"), "sheet-layout");
        QVERIFY(!app.process()->physicalMachine());
    }
    QVERIFY(QMetaObject::invokeMethod(device, "handleMessage", Qt::DirectConnection,
        Q_ARG(QString, QString("main")), Q_ARG(QJsonObject, (QJsonObject{{"type", "response"}, {"_request_method", "device.job.download"},
            {"response", QJsonObject{{"ok", QJsonObject{{"accepted", "download"}, {"job_id", "owned-job"}}}}}}))));
    QVERIFY(state(2, "downloaded")); QVERIFY(state(3, "loaded")); QVERIFY(position(4, "homed"));
    QCOMPARE(requests.size(), 3); QCOMPARE(prompts.size(), 1);
    QCOMPARE(app.jobStartConfirmation().value("jobId").toString(), "owned-job");
    if (surface) QVERIFY(app.jobStartConfirmation().value("scopeLabel").toString().contains("板面雕刻"));
    QVERIFY(!app.createProject("blocked context", dir.path()));
    app.cancelJobStartConfirmation(); QCOMPARE(device->dispatchStage(), "ready_to_start");
    QVERIFY(position(5, "homed")); QCOMPARE(prompts.size(), 1); QCOMPARE(requests.size(), 3);
    QVERIFY(app.requestJobStartConfirmation()); QCOMPARE(prompts.size(), 2);
    if (change == "revision") {
        QVERIFY(app.project()->renameProject("Changed revision")); QTRY_VERIFY(!app.project()->busy());
    } else if (change == "plan" || change == "artifact") {
        auto *process = app.process();
        process->markReady(change == "plan" ? "changed-plan" : process->planId(), process->artifactHash(),
            process->physicalMachine(), process->validation(), process->jobPath(), process->jobMime(),
            process->jobSizeBytes(), {}, {}, change == "artifact" ? QString(64, 'a') : process->jobSha256());
    } else if (change == "disconnect") device->disconnectDevice();
    else if (change == "file") {
        QFile artifact(app.process()->jobPath()); QVERIFY(artifact.open(QIODevice::Append)); artifact.write("; changed after upload\n"); artifact.close();
    } else if (box && change != "confirm") {
        auto *process = app.process(); auto plan = process->plan(); auto metadata = process->jobMetadata();
        if (change == "panel") plan.insert("panelLayoutId", "other-layout");
        else if (change == "scope") plan.insert("operations", QVariantList{});
        else if (change == "surface") plan.insert("surfaceBinding", QVariantMap{{"id", "mixed-binding"}});
        else if (change == "placement") {
            auto placement = plan.value("surfacePlacement").toMap(); placement.insert("targetDefinitionId", "wrong-definition");
            plan.insert("surfacePlacement", placement);
        } else if (change == "metadata") metadata.insert("jobCoordinateSpace", "sheet-layout");
        process->markReady(process->planId(), process->artifactHash(), change == "physical", process->validation(),
            process->jobPath(), process->jobMime(), process->jobSizeBytes(), {}, QJsonObject::fromVariantMap(plan), process->jobSha256(), metadata);
    }
    if (change == "confirm" || change == "stop" || change == "replace-sheet") {
        QVERIFY(app.confirmJobStart("owned-job")); QVERIFY(!app.confirmJobStart("owned-job"));
        QCOMPARE(requests.size(), 4); QCOMPARE(requests[3][0].toString(), "device.job.start");
        QCOMPARE(requests[3][1].toJsonObject(), QJsonObject({{"job_id", "owned-job"}}));
        QVERIFY(state(6, "running"));
        if (change == "stop") {
            app.cancelJobPreparation(); QCOMPARE(requests.size(),5); QCOMPARE(requests[4][0].toString(),"device.job.cancel");
            QVERIFY(app.workflowBusy()); QVERIFY(state(7,"cancelled"));
        } else QVERIFY(state(7, "finished"));
        QVERIFY(!app.workflowBusy());
    } else {
        QVERIFY(app.jobStartConfirmation().isEmpty()); QVERIFY(!app.confirmJobStart("owned-job"));
        QCOMPARE(requests.size(), 3); QVERIFY(device->jobDispatchPending());
        QVERIFY(state(6, "cancelled")); QVERIFY(!app.workflowBusy());
    }
}

void ProjectTabsTests::jobRestartRechecksOwnerAndArtifact_data()
{
    QTest::addColumn<QString>("change");
    for (const auto *change : {"restart", "revision", "plan", "artifact", "physical", "snapshot-timeout"})
        QTest::newRow(change) << QString(change);
}

void ProjectTabsTests::jobRestartRechecksOwnerAndArtifact()
{
    QFETCH(QString, change);
    QTemporaryDir dir; AppController app; JobAssetServer server;
    QVERIFY(server.server.isListening()); app.assets()->setConfiguration(server.base(), "fixture");
    QVERIFY(app.createProject("Restart owner", dir.path())); QTRY_VERIFY(settled(app));
    app.layout()->addMaterial(); QTRY_VERIFY(!app.project()->busy());
    app.addRectangle(); QTRY_VERIFY(!app.project()->busy()); app.layout()->confirmPlacement();
    auto *device = app.device();
    const auto event = [&](const QString &method, const QJsonObject &params) {
        return QMetaObject::invokeMethod(device, "handleMessage", Qt::DirectConnection,
            Q_ARG(QString, QString("main")), Q_ARG(QJsonObject, (QJsonObject{{"type", "event"}, {"method", method}, {"params", params}})));
    };
    const auto snapshot = [&](const QString &runtime, bool simulated = true) {
        QVERIFY(event("device.job.state", {{"runtime_id", runtime}, {"device_seq", 1}, {"phase", "downloaded"}, {"job_id", "observed"}, {"simulated", simulated}}));
        QVERIFY(event("device.jog.position", {{"runtime_id", runtime}, {"device_seq", 1}, {"homing", "unknown"}}));
    };
    snapshot("before-preflight");
    QSignalSpy requests(device, &cavo::device::DeviceSession::mainRequest);
    app.prepareJob(); QTRY_COMPARE_WITH_TIMEOUT(requests.size(), 1, 10000);
    QCOMPARE(requests[0][0].toString(), "device.device.get_status");
    QCOMPARE(device->connectionState(), "recovering"); QVERIFY(!device->jobDispatchPending());
    if (change == "snapshot-timeout") {
        QVERIFY(QMetaObject::invokeMethod(device, "snapshotTimedOut", Qt::DirectConnection));
        QTRY_VERIFY(!app.workflowBusy()); QCOMPARE(requests.size(), 1); return;
    }
    // The runtime changes before the one-shot preflight completes: freeze the new snapshot, not the cached connection.
    snapshot("preflight-runtime"); QTRY_COMPARE(requests.size(), 2);
    QCOMPARE(requests[1][0].toString(), "device.job.download");
    QVERIFY(QMetaObject::invokeMethod(device, "handleMessage", Qt::DirectConnection,
        Q_ARG(QString, QString("main")), Q_ARG(QJsonObject, (QJsonObject{{"type", "response"}, {"_request_method", "device.job.download"},
            {"response", QJsonObject{{"ok", QJsonObject{{"accepted", "download"}, {"job_id", "owned-job"}}}}}}))));
    snapshot("restarted-runtime", change != "physical");
    QCOMPARE(device->dispatchStage(), "terminal_unknown");
    QCOMPARE(app.canRestartJobPreparation(), change != "physical");
    if (change == "revision") {
        QVERIFY(app.project()->renameProject("Changed restart owner")); QTRY_VERIFY(!app.project()->busy());
    } else if (change == "plan" || change == "artifact") {
        auto *process = app.process();
        process->markReady(change == "plan" ? "changed-plan" : process->planId(), process->artifactHash(),
            process->physicalMachine(), process->validation(), process->jobPath(), process->jobMime(), process->jobSizeBytes(), {}, {},
            change == "artifact" ? QString(64, 'a') : process->jobSha256());
    }
    if (change == "restart") {
        QVERIFY(app.restartJobPreparation());
        QTRY_COMPARE(requests.size(), 3); QCOMPARE(requests[2][0].toString(), "device.device.get_status");
        QCOMPARE(server.downloadTickets, 2);
        snapshot("restarted-runtime"); QTRY_COMPARE(requests.size(), 4);
        QCOMPARE(requests[3][0].toString(), "device.job.download");
        QCOMPARE(device->dispatchStage(), "awaiting_download_acceptance");
        QVERIFY(app.jobStartConfirmation().isEmpty());
    } else {
        QVERIFY(!app.canRestartJobPreparation()); QVERIFY(!app.restartJobPreparation());
        QCOMPARE(requests.size(), 2); QVERIFY(app.workflowBusy()); QVERIFY(device->jobDispatchPending());
    }
}

void ProjectTabsTests::cancelledPreparationIgnoresLateTransfer()
{
    QTemporaryDir dir; AppController app; JobAssetServer server;
    QVERIFY(server.server.isListening()); app.assets()->setConfiguration(server.base(), "fixture");
    QVERIFY(app.createProject("Cancellation", dir.path())); QTRY_VERIFY(settled(app));
    app.layout()->addMaterial(); QTRY_VERIFY(!app.project()->busy());
    app.addRectangle(); QTRY_VERIFY(!app.project()->busy()); app.layout()->confirmPlacement();
    auto *device = app.device();
    const auto event = [&](const QString &method) {
        return QMetaObject::invokeMethod(device, "handleMessage", Qt::DirectConnection,
            Q_ARG(QString, QString("main")), Q_ARG(QJsonObject, (QJsonObject{{"type", "event"}, {"method", method},
                {"params", QJsonObject{{"runtime_id", "cancel-boot"}, {"device_seq", 1}, {"phase", "empty"}, {"simulated", true}}}})));
    };
    QVERIFY(event("device.job.state")); QVERIFY(event("device.jog.position"));
    QSignalSpy requests(device, &cavo::device::DeviceSession::mainRequest), uploaded(app.assets(), &cavo::community::AssetService::artifactUploaded);
    app.prepareJob(); app.cancelJobPreparation(); QVERIFY(!app.workflowBusy());
    QTRY_VERIFY(!app.project()->busy()); QCOMPARE(requests.size(), 0);
    server.holdUploads = true;
    app.prepareJob(); QTRY_VERIFY(!server.held.isEmpty());
    app.cancelJobPreparation(); QVERIFY(!app.workflowBusy()); server.release(); QTest::qWait(50);
    QCOMPARE(requests.size(), 0); QCOMPARE(uploaded.size(), 0); QCOMPARE(server.downloadTickets, 0);
    QVERIFY(app.jobPreparationSteps().isEmpty());
    // A generated file changed before upload must never become a device download.
    if (!app.process()->canStart()) {
        app.generateCam(); QTRY_VERIFY(!app.project()->busy()); QVERIFY(app.process()->canStart());
    }
    QFile file(app.process()->jobPath()); QVERIFY(file.open(QIODevice::Append)); file.write("; tampered\n"); file.close();
    server.holdUploads = false; app.startJob(); QTRY_VERIFY(!app.workflowBusy());
    QCOMPARE(requests.size(), 0); QCOMPARE(server.downloadTickets, 0);
    QVERIFY(app.toast().contains("SDK"));
}

void ProjectTabsTests::publishPreparationKeepsSource()
{
    QTemporaryDir dir; AppController app;
    QVERIFY(app.createProject("A", dir.path())); QTRY_VERIFY(settled(app));
    const auto idA = app.activeContextId();
    QVERIFY(app.createProject("B", dir.path())); QTRY_VERIFY(settled(app));
    const auto idB = app.activeContextId(); QVERIFY(app.activateProject(idA));
    app.community()->setEndpoint("http://127.0.0.1:1"); app.community()->setAccessToken("fixture");
    app.assets()->setConfiguration("http://127.0.0.1:1", "fixture");
    const auto path = app.preparePublishThumbnail(); QVERIFY(!path.isEmpty());
    QVERIFY(app.workflowBusy()); QVERIFY(!app.activateProject(idB));
    QVERIFY(!app.requestCloseProject(idA)); QVERIFY(!app.requestExit());
    app.publishThumbnailFailed(); QVERIFY(!app.workflowBusy());
    QCOMPARE(app.activeContextId(), idA); QVERIFY(app.activateProject(idB));
}

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    qputenv("CAVO_MAKER_SDK_LIBRARY", CAVO_TEST_MAKER_LIBRARY);
    qputenv("CAVO_MAKO_CORE_LIBRARY", CAVO_IMAGE_FIXTURE);
    qunsetenv("CAVO_IOT_APP_LIBRARY");
    ProjectTabsTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "project_tabs_tests.moc"
