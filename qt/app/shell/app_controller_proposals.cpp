#include "app/shell/app_controller.h"
#include "app/shell/furniture_proposal.h"
#include <QDir>

namespace cavo::shell {

QVariantList AppController::furnitureProposals() const
{
    QVariantList result;
    for (const auto *proposal : m_furnitureProposals)
        if (proposal->conversationId == projectContext().conversationId) result.append(proposal->data());
    return result;
}

scene3d::Scene3dSession *AppController::proposalScene() const
{
    auto *proposal = findFurnitureProposal(projectContext().previewProposalId);
    if (!proposal || proposal->sourceId != activeContextId() || !proposal->current()
        || (proposal->state() != "ready" && proposal->state() != "opening")) return nullptr;
    return proposal->scene();
}

QVariantMap AppController::previewProposal() const
{
    return proposalScene() ? findFurnitureProposal(projectContext().previewProposalId)->data() : QVariantMap{};
}

bool AppController::previewFurnitureProposal(const QString &id)
{
    auto *proposal = findFurnitureProposal(id);
    if (!proposal || proposal->sourceId != activeContextId() || !proposal->sourceSettled()
        || proposal->state() != "ready" || projectOpening() || workflowBusy()) return false;
    projectContext().scene3d.cancelNodeMove();
    projectContext().previewProposalId = id;
    emit furnitureProposalsChanged();
    return true;
}

void AppController::endFurnitureProposalPreview()
{
    projectContext().previewProposalId.clear();
    emit furnitureProposalsChanged();
}

bool AppController::startFromPrompt(const QString &text)
{
    const auto prompt = text.trimmed();
    if (prompt.isEmpty() || m_closeTarget || !switchAllowed()) return false;
    m_activationCancelled = false;
    emit activeContextChanging();
    if (m_activationCancelled || projectContext().project.busy()) return false;
    auto storage = std::make_unique<QTemporaryDir>(QDir::tempPath() + "/cavo-ai-source-XXXXXX");
    if (!storage->isValid()) { showToast(QStringLiteral("无法创建创作工作区，请重试")); return false; }
    auto *source = makeContext();
    source->draftStorage = std::move(storage);
    source->initialPrompt = prompt;
    source->agent->setDraft(prompt);
    source->viewState = {{"assistantOpen", true}};
    m_opening = source;
    // Enter immediately; the one pending send is consumed only after SDK projectOpened.
    activateContext(source);
    if (source->project.createNewProject(source->draftStorage->path(), QStringLiteral("AI 创作"))) return true;
    source->initialPrompt.clear();
    m_opening.clear();
    source->agent->setDraft(prompt);
    showToast(QStringLiteral("工作区创建失败，需求已保留，可重新发送"));
    emit projectTabsChanged();
    return false;
}

void AppController::adoptProposalConversation(ProjectContext *target, FurnitureProposal *proposal)
{
    // Adoption is allowed only after this exact source conversation has settled.
    auto *source = m_current;
    Q_ASSERT(source && source->id == proposal->sourceId);
    for (const auto &connection : source->agentConnections) disconnect(connection);
    for (const auto &connection : target->agentConnections) disconnect(connection);
    source->agentConnections.clear(); target->agentConnections.clear();
    std::swap(source->agent, target->agent);
    std::swap(source->conversationId, target->conversationId);
    source->agent->setParent(source); target->agent->setParent(target);
    bindAgent(source); bindAgent(target);
    target->viewState = source->viewState;
    target->viewState.insert("assistantOpen", true);
    source->previewProposalId.clear();
    source->selectedObjectId.clear(); source->pendingSelectionId.clear();
    source->scene3d.selectNode({});
    // Sibling candidates must never be applied against the newly adopted project.
    for (auto *other : m_furnitureProposals)
        if (other != proposal && other->conversationId == target->conversationId)
            other->expire(QStringLiteral("已应用另一方案，请按当前工程重新生成"));
    if (source->draftStorage) source->visibleTab = false;
}

FurnitureProposal *AppController::findFurnitureProposal(const QString &id) const
{
    for (auto *proposal : m_furnitureProposals) if (proposal->id == id) return proposal;
    return nullptr;
}

void AppController::startFurnitureProposal(ProjectContext *source, const QString &requestId, const QJsonObject &args)
{
    QJsonObject request;
    if (args.contains("design")) request.insert("design", args.value("design"));
    else {
        auto params = source->scene3d.furnitureKind() == "single-sheet-table"
            ? QJsonObject::fromVariantMap(source->scene3d.furnitureParams()) : QJsonObject{};
        const auto changes = args.value("params").toObject();
        for (auto it = changes.begin(); it != changes.end(); ++it) params.insert(it.key(), it.value());
        request.insert("params", params);
    }
    auto *proposal = new FurnitureProposal(source->id, source->conversationId, source->agent->turnId(),
        &source->project, m_sdkLibraryPath, request, this);
    m_furnitureProposals.append(proposal);
    const auto hostCancelled = std::make_shared<bool>(false);
    QPointer<ProjectContext> sourceGuard(source);
    connect(proposal, &FurnitureProposal::changed, this, [this, sourceGuard, proposal] {
        if (sourceGuard && proposal->state() == "ready" && sourceGuard == m_current
            && sourceGuard->conversationId == proposal->conversationId)
            sourceGuard->previewProposalId = proposal->id;
        emit furnitureProposalsChanged();
    });
    connect(source->agent.get(), &agent::AgentSession::hostToolCancelled, proposal,
        [proposal, requestId, hostCancelled](const QString &cancelled) {
            if (requestId == cancelled) { *hostCancelled = true; proposal->cancel(); }
        });
    QPointer<agent::AgentSession> owner(source->agent.get());
    connect(proposal, &FurnitureProposal::finished, source,
        [owner, requestId, proposal, hostCancelled, args](bool ok, const QString &code, const QString &message) {
            if (*hostCancelled || !owner) return;
            if (ok) owner->completeHostTool(requestId, {{"ok", true},
                {"content", QJsonObject{{"proposal_id", proposal->id}, {"state", "ready"},
                    {"source_revision", qint64(proposal->sourceRevision)}, {"opens_new_project", true},
                    {"requires_user_apply", true}, {"preview_only", true}}},
                {"summary", "SDK candidate ready; source unchanged. User chooses Reject/Apply on canvas. Only Apply adopts an editable project; generation complete."}});
            else {
                auto explanation = message;
                const auto lid = args.value("design").toObject().value("lid").toObject();
                if (code == "invalid_argument" && lid.value("kind") == "removable" && !lid.contains("clearanceMm"))
                    explanation += QStringLiteral("；请补 design.lid.clearanceMm（如0.2）。");
                owner->completeHostTool(requestId, {{"ok", false}, {"error", QJsonObject{
                    {"code", code}, {"message", explanation}, {"retryable", code != "cancelled"}, {"details", QJsonObject{}}}}});
            }
        });
    emit furnitureProposalsChanged();
    proposal->start();
}

bool AppController::openFurnitureProposal(const QString &id, const QString &parentDirectory)
{
    auto *proposal = findFurnitureProposal(id);
    if (!proposal || proposal->conversationId != projectContext().conversationId) return false;
    if (proposal->state() == "opened") return proposal->openedContextId() == activeContextId();
    if (proposal->sourceId != activeContextId()) return false;
    if (!proposal->current() || !switchAllowed() || m_closeTarget) return false;
    const auto path = proposal->prepareOpen(parentDirectory.isEmpty() ? defaultProjectDirectory() : parentDirectory);
    if (path.isEmpty()) { showToast(QStringLiteral("无法应用方案，请检查保存目录和工程状态")); return false; }
    if (requestProjectSwitch("proposal", {{"path", path}, {"proposalId", id}})) return true;
    proposal->openFailed();
    return false;
}

void AppController::discardFurnitureProposal(const QString &id)
{
    if (auto *proposal = findFurnitureProposal(id); proposal && proposal->sourceId == activeContextId()
        && proposal->conversationId == projectContext().conversationId
        && proposal->state() != "opening" && proposal->state() != "opened") {
        if (projectContext().previewProposalId == id) projectContext().previewProposalId.clear();
        proposal->cancel();
        projectContext().agent->recordProposalDecision(id, "rejected");
    }
}
}
