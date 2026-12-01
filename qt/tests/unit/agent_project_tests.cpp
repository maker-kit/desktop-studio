#include "app/shell/app_controller.h"
#include "app/project/maker_sdk_adapter.h"
#include "agent_tool_provider.h"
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
#include <utility>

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
bool retainsFurnitureToolFact(const QJsonObject &message, const QString &detail)
{
    if (message.value("role") != "system") return false;
    auto fact = message.value("content").toString();
    for (const auto &part : message.value("content").toArray()) fact += part.toObject().value("text").toString();
    return fact.contains("Succeeded mako__furniture__generate (")
        && fact.contains("/call-table); do not repeat.") && fact.contains(detail);
}
using ToolProvider = cavo::test::ToolProvider;
}

class AgentProjectTests : public QObject {
    Q_OBJECT
private slots:
    void generationRecoveryAndBoundTextStyleUseAuthoritativeResults() {
        ToolProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost)); provider.callTool = false;
        QTemporaryDir dir; AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "fake-tool-model", "fake-tool-key", false));
        QVERIFY(app.createProject("execution facts", dir.path()));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        auto design = readObject(QStringLiteral(CAVO_TEST_MAKER_SDK_ROOT)
            + "/contracts/fixtures/control-v1/generate-finger-joint-box.json").value("design").toObject();
        design.insert("lid", QJsonObject{{"kind", "removable"}});
        const auto revision = app.project()->revision();
        QJsonObject args{{"expected_revision", qint64(revision)}, {"scope", "whole_project"}, {"action", "proposal"}, {"design", design}};
        provider.pendingTools.append({"mako__furniture__generate", args});
        design.insert("lid", QJsonObject{{"kind", "removable"}, {"clearanceMm", 0.2}}); args.insert("design", design);
        provider.pendingTools.append({"mako__furniture__generate", args});
        auto *session = app.agent(); QSignalSpy completions(session, &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(session->submit("生成活动盖盒候选"));
        QTRY_VERIFY_WITH_TIMEOUT(session->state() != "running", 15000);
        QVERIFY2(session->state() == "ready", qPrintable(session->statusLabel()));
        QCOMPARE(completions.size(), 2); QCOMPARE(session->toolSteps().size(), 2);
        QVERIFY(!completions.first()[1].toJsonObject().value("ok").toBool());
        QCOMPARE(completions.first()[1].toJsonObject().value("error").toObject().value("code"), "invalid_argument");
        QCOMPARE(session->outcome().value("execution"), "candidate_ready");
        QCOMPARE(session->outcome().value("recovered_count"), 1); QCOMPARE(session->outcome().value("unresolved_count"), 0);
        QVERIFY(!session->toolSteps().first().toMap().value("recoveredBy").toString().isEmpty());
        QCOMPARE(app.project()->revision(), revision); QVERIFY(app.scene3d()->nodes().isEmpty());
        const auto id = app.furnitureProposals().last().toMap().value("id").toString();
        QVERIFY(app.openFurnitureProposal(id, dir.path()));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy() && !app.scene3d()->loading());
        QCOMPARE(session->outcome().value("execution"), "candidate_applied");
        QString front, lid;
        for (const auto &node : app.scene3d()->renderNodes()) {
            if (node.furnitureRole == "front") front = node.id;
            if (node.furnitureRole == "lid") lid = node.id;
        }
        app.scene3d()->selectNode(front); QVERIFY(app.scene3d()->beginSurfaceEdit());
        app.addText("MAKE ROOM"); QTRY_VERIFY(!app.project()->busy() && app.scene3d()->surfaceObjects().size() == 1);
        const auto before = app.scene3d()->surfaceObjects().first().toMap(); const auto textId = before.value("id").toString();
        const auto styleRevision = app.project()->revision();
        // Compact model metadata does not weaken host-side field validation.
        const auto previousCount = completions.size();
        emit session->hostToolRequested("invalid-style", "mako__project__apply", {{"expected_revision", qint64(styleRevision)},
            {"object_id", textId}, {"text_style", QJsonObject{{"sizeMm", -1}}}});
        QCOMPARE(completions.size(), previousCount + 1);
        QCOMPARE(completions.last()[1].toJsonObject().value("error").toObject().value("code"), "invalid_argument");
        QCOMPARE(app.project()->revision(), styleRevision);
        const QJsonArray placement{1,0,0,1,30,70};
        provider.pendingTools.append({"mako__project__apply", {{"expected_revision", qint64(styleRevision)}, {"object_id", textId},
            {"text_style", QJsonObject{{"sizeMm", before.value("sizeMm").toDouble()*2}, {"letterSpacingMm", 1}}}, {"transform", placement}}});
        QVERIFY(session->submit("同一文字放大一倍并调整位置"));
        QTRY_VERIFY_WITH_TIMEOUT(session->state() != "running", 15000);
        QVERIFY2(session->state() == "ready", qPrintable(session->statusLabel()));
        QCOMPARE(session->outcome().value("execution"), "modified");
        const auto enlarged = app.scene3d()->surfaceObjects().first().toMap();
        QCOMPARE(enlarged.value("id"), textId); QCOMPARE(enlarged.value("content"), "MAKE ROOM");
        QCOMPARE(enlarged.value("sizeMm").toDouble(), before.value("sizeMm").toDouble()*2);
        QCOMPARE(QJsonArray::fromVariantList(enlarged.value("transform").toList()), placement);
        QVERIFY(enlarged.value("outlineD") != before.value("outlineD"));
        QCOMPARE(app.scene3d()->surfaceObjects().size(), 1);
        // An unselected object on a different plate must still be refused.
        app.selectSceneObject({}); app.scene3d()->endSurfaceEdit(); app.scene3d()->selectNode(lid);
        QVERIFY(app.scene3d()->beginSurfaceEdit()); const auto unchanged = app.project()->revision();
        provider.pendingTools.append({"mako__project__apply", {{"expected_revision", qint64(unchanged)}, {"object_id", textId},
            {"text_style", QJsonObject{{"sizeMm", 48}}}}});
        provider.pendingTools.append({"mako__project__check", QJsonObject{}});
        QVERIFY(session->submit("尝试改其他板面的文字"));
        QTRY_VERIFY_WITH_TIMEOUT(session->state() != "running", 15000);
        QCOMPARE(session->outcome().value("execution"), "unresolved");
        QCOMPARE(app.project()->revision(), unchanged); QVERIFY(app.scene3d()->surfaceObjects().isEmpty());
        QVERIFY(session->messages().last().toMap().value("toolSteps").toList().size() == 2);
        app.scene3d()->endSurfaceEdit(); app.scene3d()->selectNode(front); QVERIFY(app.scene3d()->beginSurfaceEdit());
        QCOMPARE(app.scene3d()->surfaceObjects().first().toMap(), enlarged);
    }
    void homePromptWithoutModelKeepsDraftAndManualCreation() {
        AppController app; QTemporaryDir dir;
        QVERIFY(app.agentSettings()->save("http://127.0.0.1:1/v1", "", "fake-unconfigured-key", false));
        const auto prompt = QStringLiteral("生成活动盖收纳盒独立方案");
        QVERIFY(app.startFromPrompt(prompt));
        QCOMPARE(app.startupPrompt(), prompt);
        QSignalSpy sends(app.agent(), &cavo::agent::AgentSession::submissionStarted);
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        QCOMPARE(app.agent()->draft(), prompt); QCOMPARE(sends.size(), 0);
        QVERIFY(!app.agentSettings()->configured()); QVERIFY(app.furnitureProposals().isEmpty());
        QVERIFY(app.project()->sceneObjects().isEmpty()); QVERIFY(app.scene3d()->nodes().isEmpty());
        QVERIFY(app.createProject("Manual 2D creation", dir.path()));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        QVERIFY(!app.aiDraft()); app.addRectangle(); QTRY_VERIFY(!app.project()->busy());
        QCOMPARE(app.project()->sceneObjects().size(), 1);
    }
    void homeGenerationFailureAndCancelDoNotRetryOrModifySource() {
        ToolProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        provider.failureRequest = 1;
        AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "fake-tool-model", "fake-tool-key", false));
        QVERIFY(app.startFromPrompt("生成独立收纳盒方案"));
        auto *source = app.project(); auto *session = app.agent();
        QTRY_VERIFY_WITH_TIMEOUT(session->state() == "error", 15000);
        QCOMPARE(provider.requests.size(), 1); QVERIFY(app.furnitureProposals().isEmpty());
        const auto revision = source->revision(); const auto scene = source->space3d();
        provider.failureRequest = 0; provider.callTool = false;
        provider.beforeToolReply = [session] { session->cancel(); };
        auto design = readObject(QStringLiteral(CAVO_TEST_MAKER_SDK_ROOT)
            + "/contracts/fixtures/control-v1/generate-finger-joint-box.json").value("design").toObject();
        provider.pendingTools.append({"mako__furniture__generate", {{"expected_revision", qint64(revision)},
            {"scope", "whole_project"}, {"action", "proposal"}, {"design", design}}});
        QVERIFY(session->submit("重新生成独立方案"));
        QTRY_VERIFY_WITH_TIMEOUT(session->state() != "running", 15000);
        QTest::qWait(80);
        QCOMPARE(source->revision(), revision); QCOMPARE(source->space3d(), scene);
        QVERIFY(!app.proposalScene()); QVERIFY(source->sceneObjects().isEmpty());
        for (const auto &candidate : app.furnitureProposals()) QVERIFY(candidate.toMap().value("state") != "ready");
        QCOMPARE(provider.requests.size(), 2 + provider.summaryRequests);
    }
    void homePromptPreviewApplyRetainsConversationAndEditableBox() {
        ToolProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir; AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "fake-tool-model", "fake-tool-key", false));
        auto design = readObject(QStringLiteral(CAVO_TEST_MAKER_SDK_ROOT)
            + "/contracts/fixtures/control-v1/generate-finger-joint-box.json").value("design").toObject();
        design.insert("heightMm", 120); design.insert("fingerWidthMm", 15);
        design.insert("lid", QJsonObject{{"kind", "removable"}, {"clearanceMm", 0.2}});
        provider.beforeToolReply = [&] {
            provider.arguments = {{"expected_revision", qint64(app.project()->revision())},
                {"scope", "whole_project"}, {"action", "proposal"}, {"design", design}};
        };
        QSignalSpy view(&app, &AppController::projectViewRequested);
        QVERIFY(app.startFromPrompt(QStringLiteral("从零生成活动盖收纳盒独立方案。")));
        // Navigation and Chat expansion are synchronous, before the SDK opening finishes.
        QCOMPARE(view.size(), 1); QVERIFY(app.projectOpening()); QVERIFY(app.aiDraft());
        QVERIFY(app.viewState().value("assistantOpen").toBool());
        auto *source = app.project(); auto *session = app.agent();
        const auto sourceId = app.activeContextId();
        QSignalSpy sends(session, &cavo::agent::AgentSession::submissionStarted);
        QSignalSpy tools(session, &cavo::agent::AgentSession::toolCompletionRequested);
        QTRY_VERIFY_WITH_TIMEOUT(!app.projectOpening() && session->state() == "ready" && !app.furnitureProposals().isEmpty(), 15000);
        QCOMPARE(sends.size(), 1); QCOMPARE(tools.size(), 1);
        QCOMPARE(provider.requests.size(), 2 + provider.summaryRequests);
        const auto sourceRevision = source->revision(); const auto original = source->space3d();
        QVERIFY(source->sceneObjects().isEmpty()); QVERIFY(app.scene3d()->nodes().isEmpty());
        const auto card = app.furnitureProposals().first().toMap();
        const auto proposalId = card.value("id").toString();
        auto *preview = app.proposalScene(); QVERIFY(preview); QVERIFY(preview != app.scene3d());
        QTRY_VERIFY(!preview->loading()); QVERIFY(preview->error().isEmpty());
        int meshes = 0;
        for (const auto &node : preview->renderNodes()) if (node.geometryKind == "mesh") {
            ++meshes; const auto mesh = preview->mesh(node.assetHash); QVERIFY(mesh); QVERIFY(!mesh->positions.isEmpty());
        }
        QCOMPARE(meshes, 6);
        QCOMPARE(card.value("turnId").toString(), session->turnId());
        QCOMPARE(card.value("turnId"), session->messages().last().toMap().value("turnId"));
        QCOMPARE(card.value("id"), app.previewProposal().value("id"));
        // All routes must keep the unadopted source unchanged.
        app.addText("must not write"); app.addRectangle();
        emit session->hostToolRequested("preview-write", "mako__project__apply",
            {{"expected_revision", qint64(sourceRevision)}, {"text", "must not write"}});
        QCOMPARE(tools.size(), 2); QVERIFY(!tools.last()[1].toJsonObject().value("ok").toBool());
        QCOMPARE(tools.last()[1].toJsonObject().value("error").toObject().value("code"), "proposal_not_applied");
        QCOMPARE(source->revision(), sourceRevision); QCOMPARE(source->space3d(), original);
        // A second turn gets its own card; applying the first must never use the last candidate.
        provider.callTool = false;
        auto alternative = design; alternative.insert("widthMm", 310);
        provider.pendingTools.append({"mako__furniture__generate", {{"expected_revision", qint64(sourceRevision)},
            {"scope", "whole_project"}, {"action", "proposal"}, {"design", alternative}}});
        QVERIFY(session->submit("另生成310毫米宽的独立候选。"));
        QTRY_VERIFY_WITH_TIMEOUT(session->state() == "ready" || session->state() == "error", 15000);
        QCOMPARE(app.furnitureProposals().size(), 2);
        const auto second = app.furnitureProposals().last().toMap();
        QVERIFY(second.value("turnId") != card.value("turnId"));
        QCOMPARE(second.value("turnId").toString(), session->turnId());
        QCOMPARE(app.previewProposal().value("id"), second.value("id"));
        QCOMPARE(source->revision(), sourceRevision);
        const auto secondId = second.value("id").toString();
        app.discardFurnitureProposal(secondId); QVERIFY(!app.proposalScene());
        QCOMPARE(app.furnitureProposals().last().toMap().value("state"), "discarded");
        QCOMPARE(app.furnitureProposals().first().toMap().value("state"), "ready");
        QCOMPARE(source->revision(), sourceRevision); QCOMPARE(source->space3d(), original);
        QVERIFY(app.previewFurnitureProposal(proposalId));
        app.discardFurnitureProposal(secondId); // Repeated rejection cannot clear another candidate's preview.
        QCOMPARE(app.previewProposal().value("id"), card.value("id"));
        const auto transcript = session->messages();
        QVERIFY(app.openFurnitureProposal(proposalId, dir.path()));
        QVERIFY(!app.openFurnitureProposal(proposalId, dir.path())); // Already applying; no second project.
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy() && !app.scene3d()->loading());
        QVERIFY(!app.aiDraft()); QVERIFY(!app.proposalScene()); QVERIFY(app.project() != source);
        QCOMPARE(app.agent(), session); QCOMPARE(session->messages().size(), transcript.size());
        for (int i = 0; i < transcript.size(); ++i) {
            auto before = transcript[i].toMap(), after = session->messages()[i].toMap();
            before.remove("outcome"); after.remove("outcome");
            before.remove("toolSteps"); after.remove("toolSteps");
            QCOMPARE(after, before); // Apply preserves IDs, roles, text and turn association.
        }
        QCOMPARE(session->messages()[1].toMap().value("outcome").toMap().value("execution"), "candidate_applied");
        QCOMPARE(session->messages().last().toMap().value("outcome").toMap().value("execution"), "candidate_rejected");
        QCOMPARE(app.projectTabs().size(), 1); QCOMPARE(app.furnitureProposals().size(), 2);
        QCOMPARE(app.furnitureProposals().first().toMap().value("state"), "opened");
        QCOMPARE(app.furnitureProposals().last().toMap().value("state"), "discarded");
        QCOMPARE(app.scene3d()->furnitureParams().value("widthMm").toInt(), 300);
        QVERIFY(app.openFurnitureProposal(proposalId, dir.path())); QCOMPARE(app.projectTabs().size(), 1);
        const auto adoptedId = app.activeContextId(), adoptedRoot = app.project()->projectRoot();
        QCOMPARE(source->revision(), sourceRevision); QCOMPARE(source->space3d(), original);
        // The SAME Core engine now executes normal direct edits on the adopted project.
        provider.callTool = false;
        auto changed = design; changed.insert("widthMm", 320);
        provider.pendingTools.append({"mako__furniture__generate", {{"expected_revision", qint64(app.project()->revision())},
            {"scope", "whole_project"}, {"action", "edit"}, {"design", changed}}});
        QVERIFY(session->submit("把同一盒子宽度改为320毫米。"));
        QTRY_VERIFY_WITH_TIMEOUT(session->state() == "ready" || session->state() == "error", 15000);
        QVERIFY2(session->state() == "ready", qPrintable(session->statusLabel()));
        QCOMPARE(app.scene3d()->furnitureParams().value("widthMm").toInt(), 320);
        QString front;
        for (const auto &node : app.scene3d()->renderNodes()) if (node.furnitureRole == "front") front = node.id;
        QVERIFY(!front.isEmpty()); app.scene3d()->selectNode(front);
        const auto run = [&](const QString &name, QJsonObject args, const QString &prompt) {
            args.insert("expected_revision", qint64(app.project()->revision()));
            provider.pendingTools.append({name, args}); return session->submit(prompt);
        };
        QVERIFY(run("mako__scene__view", {{"mode", "surface"}}, "进入所选前板的二维表面。"));
        QTRY_VERIFY_WITH_TIMEOUT(session->state() != "running", 15000);
        QVERIFY2(app.scene3d()->surfaceEditing(), qPrintable(session->statusLabel()));
        QVERIFY(run("mako__project__apply", {{"text", "MAKE ROOM"}}, "在选中的板面加文字MAKE ROOM。"));
        QTRY_VERIFY_WITH_TIMEOUT(session->state() != "running", 15000);
        QCOMPARE(app.scene3d()->surfaceObjects().size(), 1);
        const auto textId = app.scene3d()->surfaceObjects().first().toMap().value("id").toString();
        QVERIFY(!textId.isEmpty()); app.selectSceneObject(textId);
        QVERIFY(run("mako__project__apply", {{"text", "MY MAKER BOX"}, {"object_id", textId}}, "修改同一文字为MY MAKER BOX。"));
        QTRY_VERIFY_WITH_TIMEOUT(session->state() != "running", 15000);
        QCOMPARE(app.scene3d()->surfaceObjects().size(), 1);
        QCOMPARE(app.scene3d()->surfaceObjects().first().toMap().value("content"), "MY MAKER BOX");
        app.scene3d()->endSurfaceEdit();
        bool bound = false;
        for (const auto &art : app.scene3d()->surfaceArtworks()) bound |= art.nodeId == front && !art.texture.isNull();
        QVERIFY(bound); QCOMPARE(app.activeContextId(), adoptedId); QCOMPARE(app.project()->projectRoot(), adoptedRoot);
        QCOMPARE(app.furnitureProposals().size(), 2); QCOMPARE(source->revision(), sourceRevision);
        // Returning to / closing the old source cannot own or cancel the transferred engine.
        QVERIFY(app.activateProject(sourceId)); QVERIFY(app.agent() != session); QVERIFY(app.furnitureProposals().isEmpty());
        QVERIFY(app.requestCloseProject(sourceId)); QVERIFY(app.confirmProjectClose("discard"));
        QCOMPARE(app.activeContextId(), adoptedId); QCOMPARE(app.agent(), session);
        QVERIFY(session->messages().size() >= 10);
        QSignalSpy adoptedCompletions(session, &cavo::agent::AgentSession::toolCompletionRequested);
        emit source->hostOperationFinished("late-old-source", true, {}, {}, {});
        QCOMPARE(adoptedCompletions.size(), 0);
    }
    void releasedCore503AfterSuccessfulWriteRecoversWithoutReplay() {
        ToolProvider provider;
        provider.failureAdvanceRequest = 2;
        QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir;
        qputenv("CAVO_USER_MCP_URL", ""); qputenv("CAVO_DEVICE_API_ORIGIN", "");
        qputenv("CAVO_COMMUNITY_MCP_URL", ""); qputenv("CAVO_IOT_HTTP_URL", "");
        AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "fake-release-model", "private-fixture-key", false));
        QVERIFY(app.createProject("503 recovery", dir.path()));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        auto *session = app.agent();
        const auto initialRevision = app.project()->revision();
        auto params = tableParams(); params.insert("tableLengthMm", 1250);
        provider.arguments = {{"expected_revision", qint64(initialRevision)}, {"scope", "whole_project"},
            {"action", "edit"}, {"params", params}};
        QSignalSpy dispatched(session, &cavo::agent::AgentSession::hostToolRequested);
        QSignalSpy completed(session, &cavo::agent::AgentSession::toolCompletionRequested);
        QStringList stages;
        connect(session, &cavo::agent::AgentSession::activityChanged, this, [&] { stages.append(session->activityLabel()); });
        QVERIFY(session->submit("Generate the whole table using the supplied dimensions."));
        QTRY_VERIFY_WITH_TIMEOUT(session->state() == "error" || session->state() == "ready", 15000);
        QCOMPARE(session->state(), "error");
        QCOMPARE(provider.advanceRequests, 2); // A service error must not trigger immediate nonstream replay.
        QVERIFY(provider.requests.last().value("stream").toBool());
        QCOMPARE(session->outcome().value("code"), "service_unavailable");
        QCOMPARE(session->outcome().value("runtime_code"), "endpoint_unreachable");
        QCOMPARE(session->outcome().value("http_status").toInt(), 503);
        QVERIFY(session->outcome().value("retryable").toBool());
        QVERIFY(session->statusLabel().contains(QString::fromUtf8("模型服务暂时不可用")));
        QVERIFY(session->statusLabel().contains("HTTP 503"));
        QVERIFY(!session->statusLabel().contains("private-fixture"));
        QVERIFY(stages.contains(QString::fromUtf8("等待模型回复…")));
        QVERIFY(session->activityLabel().isEmpty());
        QCOMPARE(dispatched.size(), 1); QCOMPARE(completed.size(), 1);
        QVERIFY(completed.first().at(1).toJsonObject().value("ok").toBool());
        QCOMPARE(session->toolSteps().first().toMap().value("state").toString(), "done");
        QCOMPARE(session->outcome().value("execution"), "modified");
        QVERIFY(session->outcome().value("execution_summary").toString().contains(QStringLiteral("修改已确认")));
        const auto summariesAtFailure = provider.summaryRequests;
        QVERIFY(summariesAtFailure <= 1);
        const auto writtenRevision = app.project()->revision();
        QVERIFY(writtenRevision > initialRevision);
        const auto writtenScene = app.project()->space3d();
        const auto writtenObjects = app.project()->sceneObjects();
        QCOMPARE(app.scene3d()->furnitureParams().value("tableLengthMm").toInt(), 1250);
        QTest::qWait(80);
        QCOMPARE(provider.advanceRequests, 2); QCOMPARE(dispatched.size(), 1);
        QVERIFY(session->submit(session->lastPrompt()));
        QTRY_VERIFY_WITH_TIMEOUT(session->state() == "ready" || session->state() == "error", 15000);
        QVERIFY2(session->state() == "ready", qPrintable(session->statusLabel()));
        QCOMPARE(provider.advanceRequests, 3);
        QVERIFY(provider.summaryRequests - summariesAtFailure <= 1);
        if (provider.summaryRequests) QVERIFY(stages.contains(QString::fromUtf8("整理上下文…")));
        QCOMPARE(dispatched.size(), 1); QCOMPARE(completed.size(), 1);
        QCOMPARE(app.project()->revision(), writtenRevision);
        QCOMPARE(app.project()->space3d(), writtenScene);
        QCOMPARE(app.project()->sceneObjects(), writtenObjects);
        QCOMPARE(session->turnContext().value("revision").toInteger(), qint64(writtenRevision));
        QCOMPARE(session->messages().last().toMap().value("text").toString(), provider.answer);
        bool retainedResult = false;
        // A tight view can replace a closed pair with Core's durable succeeded
        // fact. Both forms must retain the actual operation/call and revision.
        QJsonObject failedAdvance;
        int advanceIndex = 0;
        for (const auto &request : provider.requests)
            if (request.contains("tools") && ++advanceIndex == 2) { failedAdvance = request; break; }
        QVERIFY(!failedAdvance.isEmpty());
        for (const auto &value : failedAdvance.value("messages").toArray()) {
            const auto message = value.toObject();
            if (message.value("role") == "tool" && message.value("tool_call_id") == "call-table") retainedResult = true;
            if (message.value("role") == "system") {
                auto fact = message.value("content").toString();
                for (const auto &part : message.value("content").toArray()) fact += part.toObject().value("text").toString();
                retainedResult |= fact.contains("Succeeded mako__furniture__generate (")
                    && fact.contains("/call-table); do not repeat.")
                    && fact.contains(QStringLiteral("\"revision\":%1").arg(writtenRevision));
            }
        }
        QVERIFY(retainedResult);
        QVERIFY(session->activityLabel().isEmpty());
    }
    void greetingWithPopulatedProjectAndFullManifest() {
        ToolProvider provider; provider.callTool = false;
        provider.answer = QStringLiteral("你好，这是隔离模型服务返回的问候。");
        QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir;
        AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "fake-tool-model", "fake-tool-key", false));
        QVERIFY(app.createProject("Chat table", dir.path()));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        QVERIFY(app.project()->generateFurniture(app.project()->revision(), tableParams()));
        QTRY_VERIFY(!app.project()->busy());
        QSignalSpy dispatched(app.agent(), &cavo::agent::AgentSession::hostToolRequested);
        QVERIFY(app.agent()->submit(QStringLiteral("你好")));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 15000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(provider.requests.size(), 1);
        QCOMPARE(dispatched.size(), 0);
        QCOMPARE(app.agent()->messages().last().toMap().value("text").toString(), provider.answer);
        const auto tools = provider.requests.first().value("tools").toArray();
        const auto sdkSchema = app.project()->furnitureRequestSchema();
        QJsonObject modelSchema;
        for (const auto &tool : tools) {
            const auto function = tool.toObject().value("function").toObject();
            if (function.value("name") == "mako__furniture__generate") modelSchema = function.value("parameters").toObject();
        }
        QVERIFY(tools.size() >= 13);
        if (app.project()->furnitureDiscoverySchema().isEmpty()) {
            QVERIFY(modelSchema.isEmpty());
            QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
            emit app.agent()->hostToolRequested("old-sdk", "mako__furniture__generate",
                {{"expected_revision", qint64(app.project()->revision())}, {"scope", "whole_project"}, {"params", QJsonObject{}}});
            QCOMPARE(results.size(), 1);
            QCOMPARE(results.first()[1].toJsonObject().value("error").toObject().value("code"), "unsupported");
            QVERIFY(app.furnitureProposals().isEmpty());
        } else {
            const auto properties = modelSchema.value("properties").toObject();
            for (const auto &name : {"expected_revision", "scope", "action", "node_id"})
                QVERIFY(!properties.value(name).toObject().isEmpty());
            QCOMPARE(modelSchema.value("oneOf"), sdkSchema.value("oneOf"));
            const auto sdkProperties = sdkSchema.value("properties").toObject();
            const auto variants = sdkProperties.value("design").toObject().value("oneOf").toArray();
            const auto advertisedKinds = properties.value("design").toObject().value("properties").toObject()
                .value("kind").toObject().value("enum").toArray();
            QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
            const auto read = [&](const QString &kind) {
                emit app.agent()->hostToolRequested(kind, "mako__project__scene", {{"furniture_schema", kind}});
                return results.last()[1].toJsonObject().value("content").toObject();
            };
            const auto tableSchema = read("params");
            QCOMPARE(tableSchema, sdkProperties.value("params").toObject());
            for (const auto &field : tableSchema.value("properties").toObject())
                QVERIFY(field.toObject().contains("default"));
            QCOMPARE(advertisedKinds.size(), variants.size());
            for (const auto &variant : variants) {
                const auto kind = variant.toObject().value("properties").toObject().value("kind").toObject().value("const");
                QVERIFY(advertisedKinds.contains(kind));
                QCOMPARE(read(kind.toString()), variant.toObject());
            }
        }
    }
    void compositionProposalAndEditKeepSdkDesignIdentity() {
        QTemporaryDir dir;
        AppController app;
        QVERIFY(app.createProject("Panel composition source", dir.path()));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        auto design = readObject(QStringLiteral(CAVO_TEST_MAKER_SDK_ROOT)
            + "/contracts/fixtures/control-v1/generate-panel-composition.json").value("design").toObject();
        QCOMPARE(design.value("kind"), "panelComposition");
        auto *source = app.agent();
        QSignalSpy sourceResults(source, &cavo::agent::AgentSession::toolCompletionRequested);
        const auto revision = app.project()->revision();
        emit source->hostToolRequested("composition", "mako__furniture__generate", {
            {"expected_revision", qint64(revision)}, {"scope", "whole_project"}, {"design", design}});
        QTRY_COMPARE_WITH_TIMEOUT(sourceResults.size(), 1, 15000);
        QVERIFY2(sourceResults.first()[1].toJsonObject().value("ok").toBool(),
            QJsonDocument(sourceResults.first()[1].toJsonObject()).toJson().constData());
        QCOMPARE(app.project()->revision(), revision);
        QVERIFY(app.project()->space3d().value("definitions").toArray().isEmpty());
        const auto proposal = app.furnitureProposals().last().toMap();
        QCOMPARE(proposal.value("kind"), "composition");
        QVERIFY(app.openFurnitureProposal(proposal.value("id").toString(), dir.path()));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy() && !app.scene3d()->loading());
        const auto original = app.project()->currentFurnitureRequest().value("design").toObject();
        QCOMPARE(original.value("kind"), "panelComposition");
        QCOMPARE(original.value("id"), design.value("id"));
        const auto newRevision = app.project()->revision();
        QSignalSpy editResults(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        emit app.agent()->hostToolRequested("change-family", "mako__furniture__generate", {
            {"expected_revision", qint64(newRevision)}, {"scope", "whole_project"}, {"action", "edit"}, {"params", QJsonObject{}}});
        QTRY_COMPARE(editResults.size(), 1);
        QCOMPARE(editResults.last()[1].toJsonObject().value("error").toObject().value("code"), "unsupported_scope");
        QCOMPARE(app.project()->revision(), newRevision);
        auto edited = original;
        edited.insert("sheetLengthMm", original.value("sheetLengthMm").toDouble() + 100);
        emit app.agent()->hostToolRequested("edit-composition", "mako__furniture__generate", {
            {"expected_revision", qint64(newRevision)}, {"scope", "whole_project"}, {"action", "edit"}, {"design", edited}});
        QTRY_COMPARE_WITH_TIMEOUT(editResults.size(), 2, 15000);
        QVERIFY2(editResults.last()[1].toJsonObject().value("ok").toBool(),
            QJsonDocument(editResults.last()[1].toJsonObject()).toJson().constData());
        const auto actual = app.project()->currentFurnitureRequest().value("design").toObject();
        QCOMPARE(actual.value("id"), original.value("id"));
        QCOMPARE(actual.value("sheetLengthMm"), edited.value("sheetLengthMm"));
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
        provider.arguments = {{"expected_revision", qint64(app.project()->revision())}, {"scope", "whole_project"}, {"action", "edit"}, {"params", params}};
        QSignalSpy tools(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(app.agent()->submit("Generate the whole table using these supplied dimensions."));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 15000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(provider.advanceRequests, 2);
        QCOMPARE(tools.size(), 1);
        QVERIFY(tools.first().at(1).toJsonObject().value("ok").toBool());
        const auto result = tools.first().at(1).toJsonObject().value("content").toObject();
        QCOMPARE(result.value("revision"), result.value("scene_revision"));
        QCOMPARE(app.scene3d()->furnitureParams().value("tableLengthMm").toInt(), 1250);
        QCOMPARE(app.project()->sceneObjects().size(), 5);
        QCOMPARE(app.agent()->messages().last().toMap().value("text").toString(), "SDK table completed");
        bool sawResult = false;
        bool sawCall = false;
        bool sawCompactedResult = false;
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
            sawCompactedResult |= retainsFurnitureToolFact(message, QStringLiteral("\"revision\":%1")
                .arg(result.value("revision").toInteger()));
        }
        QVERIFY((sawCall && sawResult) || sawCompactedResult);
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
        call("mako__furniture__generate", {{"scope", "whole_project"}, {"action", "edit"}, {"params", tableParams()}});
        QTRY_COMPARE(results.size(), 1); QVERIFY(results.last().at(1).toJsonObject().value("ok").toBool());
        const auto original = app.scene3d()->furnitureParams();
        const auto revision = project->revision();
        call("mako__furniture__generate", {{"scope", "selected_part"}, {"params", QJsonObject{{"tableLengthMm", 1250}}}});
        QTRY_COMPARE(results.size(), 2); QVERIFY(!results.last().at(1).toJsonObject().value("ok").toBool());
        QCOMPARE(project->revision(), revision);
        emit agent->hostToolRequested("stale", "mako__furniture__generate", {{"expected_revision", qint64(revision - 1)}, {"scope", "whole_project"}, {"action", "edit"}, {"params", tableParams()}});
        QTRY_COMPARE(results.size(), 3); QCOMPARE(results.last().at(1).toJsonObject().value("error").toObject().value("code"), "revision_conflict");
        call("mako__furniture__generate", {{"scope", "whole_project"}, {"action", "edit"}, {"params", QJsonObject{{"tableLengthMm", 1250}}}});
        QTRY_COMPARE(results.size(), 4); QCOMPARE(app.scene3d()->furnitureParams().value("tableLengthMm").toInt(), 1250);
        call("mako__project__history", {{"action", "undo"}}); QTRY_COMPARE(results.size(), 5); QCOMPARE(app.scene3d()->furnitureParams(), original);
        call("mako__project__history", {{"action", "redo"}}); QTRY_COMPARE(results.size(), 6); QCOMPARE(app.scene3d()->furnitureParams().value("tableLengthMm").toInt(), 1250);
        call("mako__scene__view", {{"mode", "layout"}}); QTRY_COMPARE(results.size(), 7); QCOMPARE(app.scene3d()->viewMode(), "layout");
        call("mako__cam__generate", {{"kind", "table_router"}, {"scope", "whole_project"}});
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 8, 15000);
        QVERIFY2(results.last().at(1).toJsonObject().value("ok").toBool(), QJsonDocument(results.last().at(1).toJsonObject()).toJson().constData());
        QCOMPARE(app.process()->state(), "ready"); QVERIFY(app.process()->jobPath().isEmpty()); QVERIFY(!app.process()->physicalMachine());
        call("mako__cam__edit", {{"action", "return_to_edit"}}); QTRY_COMPARE(results.size(), 9); QVERIFY(app.process()->stale());
        call("mako__furniture__generate", {{"scope", "whole_project"}, {"action", "edit"}, {"params", QJsonObject{{"tableLengthMm", 1260}}}});
        QTRY_COMPARE(results.size(), 10); QVERIFY(app.process()->stale());
        const auto oldRevision = project->revision();
        QVERIFY(app.createProject("Other context", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        const auto otherRevision = app.project()->revision();
        call("mako__project__history", {{"action", "undo"}}); QTRY_COMPARE(results.size(), 11);
        QCOMPARE(results.last().at(1).toJsonObject().value("error").toObject().value("code"), "inactive_context");
        QCOMPARE(project->revision(), oldRevision); QCOMPARE(app.project()->revision(), otherRevision);
    }
    void realCoreBoxProposalPreservesSource() {
        ToolProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir;
        AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "fake-tool-model", "fake-tool-key", false));
        QVERIFY(app.createProject("Proposal chat", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        QVERIFY(app.project()->generateFurniture(app.project()->revision(), tableParams())); QTRY_VERIFY(!app.project()->busy());
        const auto revision = app.project()->revision(); const auto original = app.project()->space3d();
        const auto design = readObject(QStringLiteral(CAVO_TEST_MAKER_SDK_ROOT) + "/contracts/fixtures/control-v1/generate-finger-joint-box.json").value("design");
        provider.arguments = {{"expected_revision", qint64(revision)}, {"scope", "whole_project"}, {"design", design}};
        app.agent()->quoteMessage("welcome", QString(4000, QChar(0x56fe)));
        QVERIFY(app.agent()->submit("Generate a new box proposal and keep this table."));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 15000);
        QVERIFY2(app.agent()->state() == "ready", qPrintable(app.agent()->statusLabel()));
        QCOMPARE(app.project()->space3d(), original); QCOMPARE(app.project()->revision(), revision);
        QCOMPARE(app.furnitureProposals().size(), 1); QCOMPARE(app.furnitureProposals().first().toMap().value("state").toString(), "ready");
        QCOMPARE(provider.advanceRequests, 2); bool sawProposal = false;
        for (const auto &value : provider.requests.last().value("messages").toArray()) {
            const auto message = value.toObject();
            if (message.value("role") == "tool" && message.value("tool_call_id") == "call-table"
                && QJsonDocument(message).toJson(QJsonDocument::Compact).contains("proposal_id")) sawProposal = true;
            sawProposal |= retainsFurnitureToolFact(message, app.furnitureProposals().first().toMap().value("id").toString());
        }
        QVERIFY(sawProposal);
    }
    void realCoreBlankProjectLiddedBoxProposalOpensEditableProject() {
        ToolProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        provider.answer = QStringLiteral("活动盖盒方案已准备好，请打开此方案。");
        QTemporaryDir dir; AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "fake-tool-model", "fake-tool-key", false));
        QVERIFY(app.createProject("Blank box source", dir.path()));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        auto *source = app.project(); auto *agent = app.agent();
        const auto sourceId = app.activeContextId(), sourceRoot = source->projectRoot();
        const auto revision = source->revision(); const auto original3d = source->space3d();
        QVERIFY(source->sceneObjects().isEmpty());
        QVERIFY(original3d.value("nodes").toArray().isEmpty());
        QVERIFY(original3d.value("definitions").toArray().isEmpty());
        auto design = readObject(QStringLiteral(CAVO_TEST_MAKER_SDK_ROOT)
            + "/contracts/fixtures/control-v1/generate-finger-joint-box.json").value("design").toObject();
        QVERIFY(!design.isEmpty());
        design.insert("heightMm", 120); design.insert("fingerWidthMm", 15);
        design.insert("lid", QJsonObject{{"kind", "removable"}, {"clearanceMm", 0.2}});
        provider.arguments = {{"expected_revision", qint64(revision)}, {"scope", "whole_project"},
            {"action", "proposal"}, {"design", design}};
        QSignalSpy results(agent, &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(agent->submit(QStringLiteral("从空白工程生成300×200×120mm活动盖榫卯盒独立方案。")));
        QTRY_VERIFY_WITH_TIMEOUT(agent->state() == "ready" || agent->state() == "error", 15000);
        QVERIFY2(agent->state() == "ready", qPrintable(agent->statusLabel()));
        QVERIFY(!agent->turnContext().contains("panel_design"));
        QCOMPARE(results.size(), 1);
        QVERIFY2(results.first()[1].toJsonObject().value("ok").toBool(),
            QJsonDocument(results.first()[1].toJsonObject()).toJson().constData());
        QCOMPARE(agent->messages().last().toMap().value("text").toString(), provider.answer);
        QCOMPARE(app.activeContextId(), sourceId); QCOMPARE(source->revision(), revision);
        QCOMPARE(source->space3d(), original3d); QVERIFY(source->sceneObjects().isEmpty());
        QCOMPARE(app.furnitureProposals().size(), 1);
        const auto proposal = app.furnitureProposals().first().toMap();
        QCOMPARE(proposal.value("state").toString(), "ready");
        QCOMPARE(proposal.value("partCount").toInt(), 6);
        QCOMPARE(proposal.value("widthMm").toInt(), 300);
        QCOMPARE(proposal.value("depthMm").toInt(), 200);
        QCOMPARE(proposal.value("heightMm").toInt(), 120);
        QVERIFY(app.openFurnitureProposal(proposal.value("id").toString(), dir.path()));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy() && !app.scene3d()->loading());
        QVERIFY(app.activeContextId() != sourceId); QVERIFY(app.project() != source);
        const auto acceptedRoot = app.project()->projectRoot();
        QVERIFY(acceptedRoot != sourceRoot); QVERIFY(!app.project()->dirty());
        QCOMPARE(app.projectTabs().size(), 2);
        QCOMPARE(app.scene3d()->furnitureKind(), "finger-joint-box");
        QCOMPARE(app.project()->space3d().value("definitions").toArray().size(), 6);
        const auto params = QJsonObject::fromVariantMap(app.scene3d()->furnitureParams());
        for (auto it = design.begin(); it != design.end(); ++it)
            if (it.key() != "kind") QCOMPARE(params.value(it.key()), it.value());
        const auto layout = app.scene3d()->furnitureLayoutAudit();
        QCOMPARE(layout.value("parts").toList().size(), 6);
        QVERIFY(app.project()->furnitureDiagnostics().isEmpty());
        // Exercise the existing whole-project edit contract before adding artwork.
        auto edited = design; edited.insert("widthMm", 320);
        QSignalSpy edits(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        emit app.agent()->hostToolRequested("edit-accepted-box", "mako__furniture__generate",
            {{"expected_revision", qint64(app.project()->revision())}, {"scope", "whole_project"},
                {"action", "edit"}, {"design", edited}});
        QTRY_COMPARE(edits.size(), 1);
        QVERIFY2(edits.first()[1].toJsonObject().value("ok").toBool(),
            QJsonDocument(edits.first()[1].toJsonObject()).toJson().constData());
        QCOMPARE(app.project()->projectRoot(), acceptedRoot);
        QCOMPARE(app.scene3d()->furnitureParams().value("id").toString(), design.value("id").toString());
        QCOMPARE(app.scene3d()->furnitureParams().value("widthMm").toInt(), 320);
        QCOMPARE(source->revision(), revision); QCOMPARE(source->space3d(), original3d);
        QVERIFY(source->sceneObjects().isEmpty());
    }
    void proposalsStayIsolatedAndOpenNewProjects() {
        QTemporaryDir dir;
        AppController app;
        QVERIFY(app.createProject("Source table", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        auto *source = app.project(); auto *agent = app.agent(); const auto sourceId = app.activeContextId();
        QVERIFY(source->generateFurniture(source->revision(), tableParams())); QTRY_VERIFY(!source->busy());
        const auto original = source->space3d(); const auto revision = source->revision(); const auto root = source->projectRoot();
        const auto design = readObject(QStringLiteral(CAVO_TEST_MAKER_SDK_ROOT) + "/contracts/fixtures/control-v1/generate-finger-joint-box.json").value("design");
        QSignalSpy results(agent, &cavo::agent::AgentSession::toolCompletionRequested);
        const auto generate = [&](const QString &id) { emit agent->hostToolRequested(id, "mako__furniture__generate",
            {{"expected_revision", qint64(source->revision())}, {"scope", "whole_project"}, {"design", design}}); };
        generate("proposal"); QTRY_COMPARE(results.size(), 1);
        QVERIFY2(results.last().at(1).toJsonObject().value("ok").toBool(), QJsonDocument(results.last().at(1).toJsonObject()).toJson().constData());
        QCOMPARE(source->space3d(), original); QCOMPARE(source->revision(), revision); QCOMPARE(app.projectTabs().size(), 1);
        QCOMPARE(app.furnitureProposals().size(), 1); const auto candidate = app.furnitureProposals().first().toMap();
        QCOMPARE(candidate.value("state").toString(), "ready"); QCOMPARE(candidate.value("partCount").toInt(), 5);
        QCOMPARE(candidate.value("widthMm").toInt(), 300);
        QVERIFY(app.openFurnitureProposal(candidate.value("id").toString(), dir.path()));
        QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        QVERIFY(app.project() != source); QCOMPARE(app.projectTabs().size(), 2); QVERIFY(app.project()->projectRoot() != root);
        QCOMPARE(app.scene3d()->furnitureKind(), "finger-joint-box"); QVERIFY(!app.project()->dirty());
        QVERIFY(QDir(app.project()->projectRoot()).exists());
        QTRY_VERIFY(!app.scene3d()->loading());
        for (const auto &node : app.scene3d()->renderNodes())
            if (node.geometryKind == "mesh") QVERIFY(app.scene3d()->mesh(node.assetHash));
        QCOMPARE(source->space3d(), original); QCOMPARE(source->revision(), revision);
        auto *adoptedAgent = app.agent();
        QVERIFY(app.activateProject(sourceId)); QVERIFY(app.furnitureProposals().isEmpty());
        agent = app.agent(); QVERIFY(agent != adoptedAgent);
        QSignalSpy sourceResults(agent, &cavo::agent::AgentSession::toolCompletionRequested);
        generate("stale"); QTRY_COMPARE(sourceResults.size(), 1);
        const auto staleId = app.furnitureProposals().last().toMap().value("id").toString();
        QVERIFY(app.scene3d()->setFurnitureParameter("tableLengthMm", 1250, source->revision())); QTRY_VERIFY(!source->busy());
        QCOMPARE(app.furnitureProposals().last().toMap().value("state").toString(), "expired");
        source->undo(); QTRY_VERIFY(!source->busy()); QCOMPARE(source->space3d(), original);
        QVERIFY(!app.openFurnitureProposal(staleId, dir.path())); QCOMPARE(app.projectTabs().size(), 2);
        generate("discard"); QTRY_COMPARE(sourceResults.size(), 2);
        const auto discardId = app.furnitureProposals().last().toMap().value("id").toString();
        app.discardFurnitureProposal(discardId); QCOMPARE(app.furnitureProposals().last().toMap().value("state").toString(), "discarded");
        QVERIFY(!app.openFurnitureProposal(discardId, dir.path())); QCOMPARE(source->space3d(), original);
        generate("cancel"); emit agent->hostToolCancelled("cancel");
        QTest::qWait(100); QCOMPARE(sourceResults.size(), 2); QCOMPARE(results.size(), 1); QCOMPARE(source->space3d(), original);
        QCOMPARE(app.furnitureProposals().last().toMap().value("state").toString(), "discarded");
    }
    void proposalExpiresWhileGeneratingAndDuringOpen() {
        QTemporaryDir dir;
        AppController app;
        QVERIFY(app.createProject("Proposal source", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        auto *source = app.project(); auto *agent = app.agent(); const auto sourceId = app.activeContextId();
        QVERIFY(source->generateFurniture(source->revision(), tableParams())); QTRY_VERIFY(!source->busy());
        QSignalSpy results(agent, &cavo::agent::AgentSession::toolCompletionRequested);
        const auto generate = [&](const QString &id) { emit agent->hostToolRequested(id, "mako__furniture__generate",
            {{"expected_revision", qint64(source->revision())}, {"scope", "whole_project"}, {"params", tableParams()}}); };
        generate("inflight");
        QVERIFY(app.scene3d()->setFurnitureParameter("tableLengthMm", 1250, source->revision()));
        QTRY_VERIFY(!source->busy()); QTRY_COMPARE(results.size(), 1);
        QCOMPARE(results.last().at(1).toJsonObject().value("error").toObject().value("code"), "revision_conflict");
        QCOMPARE(app.furnitureProposals().last().toMap().value("state").toString(), "expired");
        generate("before-open"); QTRY_COMPARE(results.size(), 2);
        QVERIFY(results.last().at(1).toJsonObject().value("ok").toBool());
        const auto candidate = app.furnitureProposals().last().toMap(); bool flushed = false;
        connect(&app, &AppController::activeContextChanging, &app, [&] {
            if (!std::exchange(flushed, true)) app.scene3d()->setFurnitureParameter("tableLengthMm", 1260, source->revision());
        });
        app.openFurnitureProposal(candidate.value("id").toString(), dir.path());
        QTRY_VERIFY(!source->busy()); QTest::qWait(50);
        QCOMPARE(app.activeContextId(), sourceId); QCOMPARE(app.projectTabs().size(), 1);
        QCOMPARE(app.furnitureProposals().last().toMap().value("state").toString(), "expired");
        QVERIFY(!app.projectOpening());
    }
    void boxFrontHolesTextAndSurfaceJobAreReal() {
        const QString font = "/System/Library/Fonts/Supplemental/Arial Unicode.ttf";
        if (!QFile::exists(font)) QSKIP("Test font is unavailable");
        QTemporaryDir dir; AppController app;
        QVERIFY(app.createProject("Front panel", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        auto *project = app.project(); auto *scene = app.scene3d();
        auto design = readObject(QStringLiteral(CAVO_TEST_MAKER_SDK_ROOT) + "/contracts/fixtures/control-v1/generate-finger-joint-box.json").value("design").toObject();
        QVERIFY(project->generateFurnitureDesign(project->revision(), design)); QTRY_VERIFY(!project->busy() && !scene->loading());
        const auto original = project->space3d(); const auto originalObjects = project->sceneObjects();
        const QString front = "furniture-demo-box-part-front", back = "furniture-demo-box-part-back";
        scene->selectNode(front); QCOMPARE(scene->selectedPanelRole(), "front");
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        const auto call = [&](const QString &tool, QJsonObject args) {
            args.insert("expected_revision", qint64(project->revision()));
            emit app.agent()->hostToolRequested(QString::number(results.size()), tool, args);
        };
        const QJsonObject holes{{"id", "front-vents"}, {"partRole", "front"}, {"rows", 2}, {"columns", 3},
            {"holeDiameterMm", 6}, {"rowSpacingMm", 20}, {"columnSpacingMm", 20}, {"originXMm", 40}, {"originYMm", 40}, {"edgeMarginMm", 10}};
        design = QJsonObject::fromVariantMap(scene->furnitureParams()); design.insert("kind", "fingerJointBox");
        design.insert("holeArrays", QJsonArray{holes});
        auto changesDimensions = design; changesDimensions.insert("widthMm", 320);
        call("mako__furniture__generate", {{"scope", "selected_part"}, {"node_id", front}, {"action", "edit"}, {"design", changesDimensions}});
        QTRY_COMPARE(results.size(), 1); QVERIFY(!results.last().at(1).toJsonObject().value("ok").toBool()); QCOMPARE(project->space3d(), original);
        call("mako__furniture__generate", {{"scope", "selected_part"}, {"node_id", front}, {"action", "edit"}, {"design", design}});
        QTRY_COMPARE(results.size(), 2); QVERIFY2(results.last().at(1).toJsonObject().value("ok").toBool(), qPrintable(project->statusMessage()));
        QCOMPARE(QJsonArray::fromVariantList(scene->frontHoleArrays()), QJsonArray{holes}); QCOMPARE(scene->selectedNodeId(), front);
        const auto generated = project->space3d();
        for (int i = 0; i < generated.value("definitions").toArray().size(); ++i) {
            const auto old = original.value("definitions").toArray()[i].toObject(), now = generated.value("definitions").toArray()[i].toObject();
            const bool isFront = old.value("extensions").toObject().value("generator").toObject().value("role") == "front";
            QCOMPARE(old.value("id"), now.value("id"));
            if (isFront) QVERIFY(old.value("assetHash") != now.value("assetHash"));
            else { QCOMPARE(old.value("assetHash"), now.value("assetHash")); QCOMPARE(old.value("boundsMm"), now.value("boundsMm")); }
        }
        for (int i = 0; i < originalObjects.size(); ++i) {
            const auto old = originalObjects[i].toMap(), now = project->sceneObjects()[i].toMap();
            QCOMPARE(old.value("id"), now.value("id")); QCOMPARE(old.value("transform"), now.value("transform"));
            if (old.value("extensions").toMap().value("furnitureRole") == "front") QVERIFY(old.value("d") != now.value("d"));
            else QCOMPARE(old.value("d"), now.value("d"));
        }
        call("mako__cam__generate", {{"scope", "whole_project"}, {"kind", "box_virtual"}});
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 3, 15000); QVERIFY(results.last().at(1).toJsonObject().value("ok").toBool());
        bool cutHoles = false;
        for (const auto &value : app.process()->plan().value("operations").toList()) {
            const auto operation = value.toMap();
            if (operation.value("sourceObjectId") == "furniture-demo-box-layout-front")
                cutHoles = operation.value("paths").toList().size() >= 7;
        }
        QVERIFY(cutHoles); QVERIFY(!app.process()->physicalMachine());
        app.beginProcessEdit();
        const auto revision = project->revision(); QSignalSpy errors(project, &cavo::project::ProjectSession::commandFailed);
        auto invalid = holes; invalid.insert("originXMm", 0);
        QVERIFY(scene->setFrontHoleArrays(front, revision, {invalid.toVariantMap()})); QTRY_VERIFY(!project->busy());
        QCOMPARE(errors.size(), 1); QCOMPARE(project->revision(), revision); QCOMPARE(project->space3d(), generated);
        QVERIFY(!scene->setFrontHoleArrays(front, revision - 1, {}));
        scene->selectNode(back); QVERIFY(!scene->canEditSurface()); QVERIFY(!scene->setFrontHoleArrays(back, revision, {}));
        scene->selectNode(front);
        call("mako__scene__view", {{"mode", "surface"}, {"node_id", front}}); QTRY_COMPARE(results.size(), 4);
        QVERIFY(scene->surfaceEditing()); const auto context = scene->surfaceContext(); const auto binding = context.value("binding").toObject();
        QCOMPARE(binding.value("surface"), "bottom"); QCOMPARE(binding.value("scope"), "instance"); QCOMPARE(binding.value("nodeId"), front);
        QCOMPARE(binding.value("applyToAllInstances"), false);
        QCOMPARE(binding.value("planeToDefinition").toArray(), QJsonArray({-1,0,0,0,0,1,0,0,0,0,-1,0,300,0,0,1}));
        call("mako__project__apply", {{"text", "Front"}}); QTRY_COMPARE_WITH_TIMEOUT(results.size(), 5, 15000);
        QVERIFY2(results.last().at(1).toJsonObject().value("ok").toBool(), qPrintable(project->statusMessage()));
        QCOMPARE(scene->surfaceObjects().size(), 1); const auto text = scene->surfaceObjects().first().toMap(); const auto textId = text.value("id").toString();
        QCOMPARE(text.value("kind").toString(), "text"); QCOMPARE(text.value("content").toString(), "Front"); QVERIFY(text.value("output").toBool());
        QVERIFY(!scene->surfaceArtworks().isEmpty()); QCOMPARE(scene->surfaceArtworks().first().nodeId, front);
        const auto engravingRevision = project->revision();
        call("mako__cam__generate", {{"scope", "selected_surface"}, {"kind", "selected_surface"}});
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 6, 15000); QVERIFY2(results.last().at(1).toJsonObject().value("ok").toBool(), qPrintable(app.process()->statusLabel()));
        const auto plan = QJsonObject::fromVariantMap(app.process()->plan());
        QCOMPARE(plan.value("schemaVersion").toInt(), 2); QCOMPARE(plan.value("coordinateSpace"), "surface-local");
        QCOMPARE(plan.value("sourceRevision").toInteger(), qint64(engravingRevision)); QCOMPARE(plan.value("surfaceBinding").toObject().value("id"), context.value("id"));
        QVERIFY(!plan.contains("panelProcess")); QVERIFY(QFile::exists(app.process()->jobPath())); QVERIFY(!app.process()->physicalMachine());
        QVERIFY(!plan.value("operations").toArray().isEmpty());
        for (const auto &value : plan.value("operations").toArray()) QCOMPARE(value.toObject().value("sourceObjectId"), textId);
        const auto outputObjects = project->sceneObjects();
        const auto outputScene = project->space3d();
        app.beginProcessEdit(); scene->endSurfaceEdit();
        call("mako__cam__generate", {{"scope", "whole_project"}, {"kind", "box_virtual"}});
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 7, 15000);
        QVERIFY2(results.last().at(1).toJsonObject().value("ok").toBool(), qPrintable(app.process()->statusLabel()));
        const auto cutting = QJsonObject::fromVariantMap(app.process()->plan());
        QCOMPARE(cutting.value("schemaVersion"), 3); QCOMPARE(cutting.value("coordinateSpace"), "sheet-layout");
        QCOMPARE(cutting.value("sourceRevision"), plan.value("sourceRevision"));
        QCOMPARE(cutting.value("panelLayoutId"), QJsonValue::fromVariant(scene->furnitureLayoutAudit().value("layoutId")));
        QVERIFY(!cutting.contains("surfaceBinding")); QVERIFY(cutting.contains("panelProcess"));
        QVERIFY(!app.process()->physicalMachine()); QCOMPARE(app.process()->validation(), "virtual-runtime-only");
        QVERIFY(QFile::exists(app.process()->jobPath()));
        QSet<QString> expectedParts, cuttingParts;
        for (const auto &part : scene->furnitureLayoutAudit().value("parts").toList()) expectedParts.insert(part.toMap().value("layoutObjectId").toString());
        for (const auto &operation : cutting.value("operations").toArray()) cuttingParts.insert(operation.toObject().value("sourceObjectId").toString());
        QCOMPARE(cuttingParts, expectedParts); QVERIFY(!cuttingParts.contains(textId));
        QCOMPARE(project->revision(), engravingRevision); QCOMPARE(project->sceneObjects(), outputObjects); QCOMPARE(project->space3d(), outputScene);
        app.beginProcessEdit(); QVERIFY(project->saveProject()); QTRY_VERIFY(!project->busy());
        const auto root = project->projectRoot(); QVERIFY(project->openProject(root)); QTRY_VERIFY(!project->busy() && !scene->loading());
        scene->selectNode(front); QVERIFY(scene->beginSurfaceEdit());
        QCOMPARE(scene->surfaceContext().value("id"), context.value("id")); QCOMPARE(scene->surfaceObjects().size(), 1);
        QCOMPARE(QJsonArray::fromVariantList(scene->frontHoleArrays()), QJsonArray{holes});
    }
    void frozenSelectionCannotBeWidenedToAnotherPanel() {
        ToolProvider provider; QVERIFY(provider.listen(QHostAddress::LocalHost));
        QTemporaryDir dir; AppController app;
        QVERIFY(app.agentSettings()->save(provider.endpoint(), "fake-tool-model", "fake-tool-key", false));
        QVERIFY(app.createProject("Frozen scope", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        auto design = readObject(QStringLiteral(CAVO_TEST_MAKER_SDK_ROOT) + "/contracts/fixtures/control-v1/generate-finger-joint-box.json").value("design").toObject();
        QVERIFY(app.project()->generateFurnitureDesign(app.project()->revision(), design)); QTRY_VERIFY(!app.project()->busy());
        const QString front = "furniture-demo-box-part-front", back = "furniture-demo-box-part-back";
        app.scene3d()->selectNode(back); const auto original = app.project()->space3d(); const auto revision = app.project()->revision();
        provider.arguments = {{"expected_revision", qint64(revision)}, {"scope", "selected_part"}, {"action", "edit"}, {"node_id", front}, {"design", design}};
        provider.beforeToolReply = [&] { app.scene3d()->selectNode(front); };
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        QVERIFY(app.agent()->submit("Edit only the selected panel."));
        QTRY_VERIFY_WITH_TIMEOUT(app.agent()->state() == "ready" || app.agent()->state() == "error", 15000);
        QCOMPARE(app.agent()->turnContext().value("selected_node_id"), back); QCOMPARE(app.scene3d()->selectedNodeId(), front);
        QCOMPARE(results.size(), 1); QCOMPARE(results.last().at(1).toJsonObject().value("error").toObject().value("code"), "unsupported_scope");
        QCOMPARE(app.project()->space3d(), original); QCOMPARE(app.project()->revision(), revision);
    }
    void structuredBoxUsesSdkAndVirtualJob() {
        QTemporaryDir dir;
        AppController app;
        QVERIFY(app.createProject("SDK box", dir.path())); QTRY_VERIFY(!app.projectOpening() && !app.project()->busy());
        const auto request = readObject(QStringLiteral(CAVO_TEST_MAKER_SDK_ROOT) + "/contracts/fixtures/control-v1/generate-finger-joint-box.json");
        QVERIFY(request.value("design").isObject());
        QSignalSpy results(app.agent(), &cavo::agent::AgentSession::toolCompletionRequested);
        emit app.agent()->hostToolRequested("box", "mako__furniture__generate", {{"expected_revision", qint64(app.project()->revision())}, {"scope", "whole_project"}, {"action", "edit"}, {"design", request.value("design")}});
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
