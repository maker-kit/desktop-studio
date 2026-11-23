// Actual production Main, resources, custom SceneViewport and SDK; never shows a window.
#include "app/shell/app_controller.h"
#include "app/canvas/batch_canvas.h"
#include "app/scene3d/scene_viewport.h"
#include "app/project/maker_sdk_adapter.h"
#include "agent_tool_provider.h"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QTest>
#include <QUuid>

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    QCoreApplication::setOrganizationName("CavoHiddenHomeTest");
    QCoreApplication::setApplicationName("home-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir isolated;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, isolated.path());
    QQuickStyle::setStyle("Basic");
    for (const auto *key : {"CAVO_USER_MCP_URL", "CAVO_DEVICE_API_ORIGIN", "CAVO_COMMUNITY_MCP_URL", "CAVO_IOT_HTTP_URL"})
        qputenv(key, "");
    const auto config = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const auto data = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    int failures = 0, checks = 0;
    QString adoptedRoot;
    const auto cleanup = qScopeGuard([&] {
        if (!adoptedRoot.isEmpty()) QDir(adoptedRoot).removeRecursively();
        QDir(config).removeRecursively(); if (data != config) QDir(data).removeRecursively();
    });
    const auto check = [&](bool ok, const char *name) {
        ++checks; if (!ok) ++failures;
        qInfo() << (ok ? "PASS" : "FAIL") << name;
        return ok;
    };
    {
        cavo::test::ToolProvider provider;
        if (!check(provider.listen(QHostAddress::LocalHost), "isolated localhost provider")) return 2;
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        QObject::connect(&engine, &QQmlEngine::warnings, [&](const QList<QQmlError> &items) { warnings.append(items); });
        engine.addImportPath("qrc:/qt/qml");
        engine.setInitialProperties({{"visible", false}});
        engine.loadFromModule("Cavo.Studio", "Main");
        if (!check(!engine.rootObjects().isEmpty(), "production Main loads")) return 3;
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        auto *app = window->findChild<cavo::shell::AppController *>("studioController");
        if (!check(app, "actual production controller")) return 4;
        std::function<QQuickItem *(QQuickItem *, const QString &)> find = [&](QQuickItem *parent, const QString &name) -> QQuickItem * {
            if (parent->objectName() == name) return parent;
            for (auto *child : parent->childItems()) if (auto *hit = find(child, name)) return hit;
            return nullptr;
        };
        std::function<void(QQuickItem *)> polish = [&](QQuickItem *item) {
            item->ensurePolished(); for (auto *child : item->childItems()) polish(child);
        };
        const auto settle = [&] { for (int i = 0; i < 4; ++i) { polish(window->contentItem()); QTest::qWait(5); } };
        const auto wait = [&](auto predicate) {
            for (int i = 0; i < 3000 && !predicate(); ++i) QTest::qWait(5);
            settle(); return predicate();
        };
        check(app->agentSettings()->save(provider.endpoint(), "fake-tool-model", "fake-tool-key", false), "fixture configuration");
        QFile input(qEnvironmentVariable("CAVO_HOME_TEST_DESIGN"));
        if (!input.open(QIODevice::ReadOnly)) return 5;
        auto design = QJsonDocument::fromJson(input.readAll()).object().value("design").toObject();
        design.insert("heightMm", 120); design.insert("fingerWidthMm", 15);
        design.insert("lid", QJsonObject{{"kind", "removable"}, {"clearanceMm", 0.2}});
        provider.beforeToolReply = [&] { provider.arguments = {{"expected_revision", qint64(app->project()->revision())},
            {"scope", "whole_project"}, {"action", "proposal"}, {"design", design}}; };
        auto *home = find(window->contentItem(), "homePageView");
        auto *prompt = find(window->contentItem(), "homePrompt");
        if (!check(home && prompt, "real homepage input")) return 6;
        prompt->setProperty("text", QStringLiteral("从零生成活动盖收纳盒独立方案"));
        check(QMetaObject::invokeMethod(home, "submit"), "real homepage submit handler");
        check(window->property("page") == "workspace" && window->property("assistantOpen").toBool(), "immediate workspace and same side Chat");
        check(app->projectOpening(), "navigation precedes SDK creation completion");
        check(!window->findChild<QObject *>("newProjectDialog")->property("visible").toBool(), "no new-project dialog");
        auto *source = app->project(); auto *session = app->agent();
        QSignalSpy sends(session, &cavo::agent::AgentSession::submissionStarted);
        const bool candidateFinished = wait([&] { return session->state() == "error"
            || (!app->projectOpening() && session->state() == "ready" && !app->furnitureProposals().isEmpty()); });
        if (!check(candidateFinished && session->state() == "ready", "fixture Core and real SDK finish candidate")) {
            qWarning() << session->state() << session->outcome() << "fixture requests" << provider.requests.size();
            return 7;
        }
        check(sends.size() == 1 && provider.requests.size() == 2 + provider.summaryRequests, "one submitted prompt and one generation call");
        check(session->messages().first().toMap().value("text") == prompt->property("text"), "input is first side-Chat message");
        auto *viewport = qobject_cast<cavo::scene3d::SceneViewport *>(find(window->contentItem(), "workspaceSceneViewport"));
        if (!check(viewport, "production custom 3D viewport")) return 8;
        if (!check(app->proposalScene(), "generated candidate automatically enters independent preview")) return 8;
        check(find(window->contentItem(), "proposalPreviewLabel")->property("text").toString().contains(QStringLiteral("尚未应用")), "preview prominently marked as not applied");
        const auto sourceRevision = source->revision(); const auto originalScene = source->space3d();
        const auto rejectedId = app->furnitureProposals().first().toMap().value("id").toString();
        auto *reject = find(window->contentItem(), "rejectPreviewProposal");
        if (!check(reject && reject->isVisible() && QMetaObject::invokeMethod(reject, "clicked"), "canvas Reject action")) return 8;
        settle();
        check(!app->proposalScene() && !viewport->isVisible() && viewport->session() == app->scene3d()
            && source->revision() == sourceRevision && source->space3d() == originalScene, "Reject restores original canvas and revision");
        check(app->furnitureProposals().first().toMap().value("state") == "discarded"
            && !app->openFurnitureProposal(rejectedId), "rejected card retained and cannot Apply");
        check(session->outcome().value("execution") == "candidate_rejected", "rejection recorded as a decision, not a write");
        provider.callTool = false;
        provider.pendingTools.append({"mako__furniture__generate", {{"expected_revision", qint64(sourceRevision)},
            {"scope", "whole_project"}, {"action", "proposal"}, {"design", design}}});
        check(session->submit(QStringLiteral("重新生成一个独立收纳盒候选")), "regenerate after rejection in same Chat");
        if (!check(wait([&] { return session->state() == "ready" && app->proposalScene() && app->furnitureProposals().size() == 2; }), "new independent preview after rejection")) return 8;
        const auto card = app->furnitureProposals().last().toMap(); const auto id = card.value("id").toString();
        check(viewport->isVisible() && viewport->session() == app->proposalScene() && !viewport->editable(), "candidate preview uses independent read-only session");
        check(wait([&] { return !app->proposalScene()->loading(); }), "actual candidate mesh assets loaded");
        check(app->proposalScene()->renderNodes().size() >= 6 && app->scene3d()->nodes().isEmpty() && source->sceneObjects().isEmpty(), "real geometry before adoption, source isolated");
        check(window->property("candidateReadOnly").toBool() && !window->property("editingEnabled").toBool()
            && !window->findChild<QObject *>("saveProjectShortcut")->property("enabled").toBool()
            && !find(window->contentItem(), "saveProjectButton")->isEnabled(), "authoring and save shortcuts are read-only");
        check(!find(window->contentItem(), "workspaceInspector")->isVisible(), "source inspector hidden during candidate preview");
        auto *apply = find(window->contentItem(), "openFurnitureProposal_" + id);
        if (!check(apply && apply->isVisible() && apply->isEnabled(), "Apply action reachable under candidate bubble")) return 9;
        check(apply->property("text") == QStringLiteral("应用到画布"), "localized Apply label");
        bool underMessage = false;
        for (auto *item = apply->parentItem(); item; item = item->parentItem())
            underMessage |= item->objectName() == "agentAssistantMessage";
        check(underMessage && card.value("turnId").toString() == session->turnId(), "card attached to originating assistant turn");
        viewport->setView("front"); const auto before = viewport->camera().view();
        viewport->setView("iso");
        check(before != viewport->camera().view(), "read-only candidate camera can change");
        auto *canvasApply = find(window->contentItem(), "applyPreviewProposal");
        check(canvasApply && canvasApply->isVisible() && canvasApply->isEnabled()
            && QMetaObject::invokeMethod(canvasApply, "clicked"), "actual canvas Apply handler");
        check(!app->openFurnitureProposal(id, isolated.path()), "second click while applying cannot duplicate");
        if (!check(wait([&] { return !app->projectOpening() && !app->project()->busy() && !app->scene3d()->loading(); }), "adoption finishes")) return 10;
        adoptedRoot = app->project()->projectRoot();
        check(window->property("page") == "workspace" && window->property("assistantOpen").toBool() && app->agent() == session, "same workspace and actual conversation after Apply");
        check(session->messages().size() >= 4 && app->furnitureProposals().last().toMap().value("state") == "opened"
            && app->furnitureProposals().first().toMap().value("state") == "discarded", "prompt replies rejected and applied cards retained");
        check(viewport->session() == app->scene3d() && viewport->editable() && !app->proposalScene(), "viewport now edits authoritative project");
        check(session->outcome().value("execution") == "candidate_applied", "Apply has its own authoritative outcome");
        auto *applied = find(window->contentItem(), "openFurnitureProposal_" + id);
        check(applied && applied->isVisible() && !applied->isEnabled(), "applied action stays visible and disabled");
        check(app->openFurnitureProposal(id) && app->projectTabs().size() == 1, "Apply remains idempotent");
        provider.callTool = false;
        auto edited = design; edited.insert("widthMm", 320);
        provider.pendingTools.append({"mako__furniture__generate", {{"expected_revision", qint64(app->project()->revision())},
            {"scope", "whole_project"}, {"action", "edit"}, {"design", edited}}});
        check(session->submit("同一个盒子宽度改为320毫米"), "same-chat parameter edit submitted");
        check(wait([&] { return session->state() != "running"; }) && app->scene3d()->furnitureParams().value("widthMm").toInt() == 320, "same authoritative box edited");
        QString front;
        for (const auto &node : app->scene3d()->renderNodes()) if (node.furnitureRole == "front") front = node.id;
        app->scene3d()->selectNode(front); check(app->scene3d()->beginSurfaceEdit(), "selected front enters 2D"); settle();
        auto *canvas = qobject_cast<cavo::canvas::BatchCanvas *>(find(window->contentItem(), "workspaceCanvas"));
        check(canvas && canvas->isVisible() && !canvas->referenceOutline().isEmpty(), "real front outline in production canvas");
        app->addText("MAKE ROOM"); check(wait([&] { return !app->project()->busy() && app->scene3d()->surfaceObjects().size() == 1; }), "real editable front text");
        const auto textId = app->scene3d()->surfaceObjects().first().toMap().value("id").toString();
        app->updateText(textId, "MY MAKER BOX"); check(wait([&] { return !app->project()->busy(); }), "same text updated");
        check(canvas->sceneObjects().size() == 1 && canvas->selectionCorners().size() == 4, "same text has production selection feedback");
        const auto styleRevision = app->project()->revision();
        const auto originalText = app->scene3d()->surfaceObjects().first().toMap();
        // Reproduce the actual malformed edit, followed only by a successful read.
        provider.pendingTools.append({"mako__project__apply", {{"expected_revision", qint64(styleRevision)},
            {"edits", QJsonArray{QJsonObject{{"object_id", textId}, {"sizeMm", 40}}}}}});
        provider.pendingTools.append({"mako__project__check", QJsonObject{}});
        check(session->submit("文字放大一倍"), "malformed style attempt fixture submitted");
        check(wait([&] { return session->state() != "running"; }) && app->project()->revision() == styleRevision
            && session->outcome().value("execution") == "unresolved", "check success cannot launder failed edit");
        const auto failedTurn = session->turnId(); const auto failedMessage = session->messages().last().toMap();
        const auto firstStep = session->toolSteps().first().toMap();
        check(firstStep.value("errorDetail").toString().contains("invalid_argument")
            && firstStep.value("errorDetail").toString().contains("text_style"), "format error precedes scope and gives real text parameters");
        std::function<QQuickItem *(QQuickItem *, const QString &)> bubbleForTurn = [&](QQuickItem *parent, const QString &turn) -> QQuickItem * {
            if (parent->objectName() == "agentAssistantMessage" && parent->property("message").toMap().value("turnId") == turn) return parent;
            for (auto *child : parent->childItems()) if (auto *hit = bubbleForTurn(child, turn)) return hit;
            return nullptr;
        };
        auto *failedBubble = bubbleForTurn(window->contentItem(), failedTurn);
        check(failedBubble && !failedBubble->property("detailsExpanded").toBool()
            && failedBubble->property("terminalLabel").toString().contains(QStringLiteral("未完成")), "failed turn shows outcome with diagnostics collapsed");
        auto *details = failedBubble ? find(failedBubble, "agentExecutionDetailsToggle") : nullptr;
        check(details && QMetaObject::invokeMethod(details, "clicked"), "user can expand execution diagnostics"); settle();
        auto *raw = failedBubble ? find(failedBubble, "agentExecutionRawDetail") : nullptr;
        check(raw && raw->property("text").toString().contains("invalid_argument"), "raw error retained and selectable in expanded details");
        const double doubled = originalText.value("sizeMm").toDouble()*2;
        const QJsonArray transform{1,0,0,1,30,70};
        provider.pendingTools.append({"mako__project__apply", {{"expected_revision", qint64(styleRevision)}, {"object_id", textId},
            {"text_style", QJsonObject{{"sizeMm", doubled}}}, {"transform", transform}}});
        check(session->submit("将这同一文字放大一倍并移动"), "supported same-text style and placement submitted");
        check(wait([&] { return session->state() != "running"; }) && session->outcome().value("execution") == "modified", "SDK confirms text style and position update");
        const auto updatedText = app->scene3d()->surfaceObjects().first().toMap();
        check(updatedText.value("id") == textId && updatedText.value("content") == "MY MAKER BOX"
            && updatedText.value("sizeMm").toDouble() == doubled && updatedText.value("outlineD") != originalText.value("outlineD")
            && QJsonArray::fromVariantList(updatedText.value("transform").toList()) == transform
            && app->scene3d()->surfaceObjects().size() == 1, "same bound object reshaped and placed without duplication");
        bool historyRetained = false;
        for (const auto &value : session->messages()) if (value.toMap().value("id") == failedMessage.value("id")) historyRetained = value.toMap() == failedMessage;
        failedBubble = bubbleForTurn(window->contentItem(), failedTurn);
        check(historyRetained && failedBubble && failedBubble->property("toolSteps").toList().size() == 2
            && failedBubble->property("terminalLabel").toString().contains(QStringLiteral("未完成")), "next turn preserves historical failure facts and UI");
        auto *back = find(window->contentItem(), "returnFromSurface"); check(back && QMetaObject::invokeMethod(back, "clicked"), "production return-to-3D handler"); settle();
        bool bound = false; for (const auto &art : app->scene3d()->surfaceArtworks()) bound |= art.nodeId == front && !art.texture.isNull();
        check(bound && viewport->isVisible() && app->project()->projectRoot() == adoptedRoot, "same text returns to same 3D front");
        // The app's cover-grab service is intentionally not used in this hidden test.
        QObject::disconnect(app, &cavo::shell::AppController::coverCaptureRequested, nullptr, nullptr);
        check(app->project()->saveProject() && wait([&] { return !app->project()->busy(); }), "adopted project saves");
        cavo::project::ProjectSession reopened(std::make_unique<cavo::project::MakerSdkAdapter>(qEnvironmentVariable("CAVO_MAKER_SDK_LIBRARY")));
        cavo::scene3d::Scene3dSession reopenedScene(&reopened);
        check(reopened.openProject(adoptedRoot) && wait([&] { return !reopened.busy() && !reopenedScene.loading(); }), "saved adopted project reopens through SDK");
        reopenedScene.selectNode(front);
        check(reopenedScene.beginSurfaceEdit() && reopenedScene.surfaceObjects().size() == 1
            && reopenedScene.surfaceObjects().first().toMap().value("content") == "MY MAKER BOX", "same front text and binding survive reopening");
        check(reopenedScene.surfaceObjects().first().toMap().value("sizeMm").toDouble() == doubled
            && QJsonArray::fromVariantList(reopenedScene.surfaceObjects().first().toMap().value("transform").toList()) == transform,
            "SDK text size and placement survive saving and reopening");
        app->scene3d()->setViewMode("explode"); settle();
        check(viewport->isVisible() && app->scene3d()->viewMode() == "explode", "adopted box explosion in same viewport");
        app->scene3d()->setViewMode("assembly"); settle();
        check(viewport->isVisible() && !app->scene3d()->assemblySteps().isEmpty(), "same box assembly steps available");
        app->scene3d()->selectNode({}); app->selectSceneObject({});
        app->scene3d()->setViewMode("layout"); settle();
        check(canvas->isVisible() && !viewport->isVisible() && window->property("tableLayout").toBool(), "whole-box 2D sheet layout in same canvas");
        check(app->generatePanelPreview() && wait([&] { return !app->project()->busy() && app->process()->state() != "generating"; })
            && app->process()->state() == "ready" && QFile::exists(app->process()->jobPath())
            && !app->process()->physicalMachine(), "real SDK whole-box virtual cut CAM, no device dispatch");
        check(!window->isVisible(), "user window never opened");
        for (const auto &warning : warnings) qWarning().noquote() << warning.toString();
        check(warnings.isEmpty(), "zero production QML warnings");
        check(adoptedRoot.startsWith(app->defaultProjectDirectory() + "/"), "Apply uses existing default project directory");
    }
    qInfo() << "HOME_PROPOSAL_MAIN" << checks << "checks" << failures << "failures";
    return failures ? 1 : 0;
}
