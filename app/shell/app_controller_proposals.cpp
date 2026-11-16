#include "app/shell/app_controller.h"
#include "app/shell/furniture_proposal.h"

namespace cavo::shell {

QVariantList AppController::furnitureProposals() const
{
    QVariantList result;
    for (const auto *proposal : m_furnitureProposals)
        if (proposal->sourceId == activeContextId()) result.append(proposal->data());
    return result;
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
    auto *proposal = new FurnitureProposal(source->id, &source->project, m_sdkLibraryPath, request, this);
    m_furnitureProposals.append(proposal);
    const auto hostCancelled = std::make_shared<bool>(false);
    connect(proposal, &FurnitureProposal::changed, this, &AppController::furnitureProposalsChanged);
    connect(&source->agent, &agent::AgentSession::hostToolCancelled, proposal,
        [proposal, requestId, hostCancelled](const QString &cancelled) {
            if (requestId == cancelled) { *hostCancelled = true; proposal->cancel(); }
        });
    connect(proposal, &FurnitureProposal::finished, source,
        [source, requestId, proposal, hostCancelled](bool ok, const QString &code, const QString &message) {
            if (*hostCancelled) return;
            if (ok) source->agent.completeHostTool(requestId, {{"ok", true},
                {"content", QJsonObject{{"proposal_id", proposal->id}, {"state", "ready"},
                    {"source_revision", qint64(proposal->sourceRevision)}, {"opens_new_project", true}}},
                {"summary", "SDK proposal ready; source unchanged; user opens the card as a new project"}});
            else source->agent.completeHostTool(requestId, {{"ok", false}, {"error", QJsonObject{
                {"code", code}, {"message", message}, {"retryable", code != "cancelled"}, {"details", QJsonObject{}}}}});
        });
    emit furnitureProposalsChanged();
    proposal->start();
}

bool AppController::openFurnitureProposal(const QString &id, const QString &parentDirectory)
{
    auto *proposal = findFurnitureProposal(id);
    if (!proposal || proposal->sourceId != activeContextId()) return false;
    if (proposal->state() == "opened") return activateProject(proposal->openedContextId());
    if (!proposal->current() || !switchAllowed() || m_closeTarget) return false;
    const auto path = proposal->prepareOpen(parentDirectory.isEmpty() ? defaultProjectDirectory() : parentDirectory);
    if (path.isEmpty()) { showToast(QStringLiteral("无法打开方案，请检查保存目录和工程状态")); return false; }
    if (requestProjectSwitch("proposal", {{"path", path}, {"proposalId", id}})) return true;
    proposal->openFailed();
    return false;
}

void AppController::discardFurnitureProposal(const QString &id)
{
    if (auto *proposal = findFurnitureProposal(id); proposal && proposal->sourceId == activeContextId()) proposal->cancel();
}
}
