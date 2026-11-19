#include "app/shell/app_controller.h"
#include "app/shell/furniture_proposal.h"
#include <QFileInfo>
#include <QTimer>
#include <utility>

namespace cavo::shell {

ProjectContext *AppController::makeContext()
{
    auto *ctx = new ProjectContext(m_sdkLibraryPath, this);
    m_contexts.append(ctx);
    bindContext(ctx);
    bindProjectWorkflows(ctx);
    return ctx;
}

void AppController::bindContext(ProjectContext *ctx)
{
    ctx->agent.setContextProvider([this, ctx] { return agentContext(ctx); });
    connect(ctx, &ProjectContext::selectionChanged, this, [this, ctx] {
        if (ctx == m_current) emit selectedObjectChanged();
    });
    connect(ctx, &ProjectContext::inlineEditRequested, this, [this, ctx](const QString &id) {
        if (ctx == m_current) emit inlineTextEditRequested(id);
    });
    connect(&ctx->project, &project::ProjectSession::sceneChanged, this, &AppController::projectTabsChanged);
    connect(&ctx->project, &project::ProjectSession::titleChanged, this, &AppController::projectTabsChanged);
    connect(&ctx->project, &project::ProjectSession::dirtyChanged, this, &AppController::projectTabsChanged);
    connect(&ctx->project, &project::ProjectSession::projectCreationFailed, this, [this, ctx](const QString &message) {
        if (ctx == m_workflowOwner && workflowBusy()) { failWorkflow(message); return; }
        if (ctx == m_opening) emit projectCreationFailed(message);
        showToast(message);
        discardOpening(ctx);
    });
    connect(&ctx->project, &project::ProjectSession::projectOpened, this, [this, ctx] { contextOpened(ctx); });
    connect(&ctx->project, &project::ProjectSession::coverReady, &m_projectLibrary, &project::ProjectLibrary::updateCover);
    connect(&ctx->project, &project::ProjectSession::coverFailed, this, &AppController::showToast);
    connect(&ctx->project, &project::ProjectSession::coverCaptureRequested, this,
        [this, ctx](quint64 id, const QVariantList &objects, const QString &path) {
            emit coverCaptureRequested(&ctx->project, id, objects, path);
        });
    connect(&ctx->project, &project::ProjectSession::projectSaved, this, [this, ctx] {
        m_projectLibrary.saved(ctx->project.projectRoot(), ctx->project.title(), ctx->project.savedHeadToken());
        emit projectTabsChanged();
        if (m_closeAfterSave && m_closeTarget == ctx) {
            QTimer::singleShot(0, this, [this, ctx] {
                if (!m_closeAfterSave || m_closeTarget != ctx) return;
                m_closeAfterSave = false;
                if (m_closeGeneration != m_activationGeneration || m_closeRevision != ctx->project.revision()
                    || ctx->project.dirty()) {
                    emit closeRequestChanged();
                    showToast(QStringLiteral("工程已变化，请重新确认关闭")); return;
                }
                finishClose(ctx);
            });
        }
    });
    connect(&ctx->project, &project::ProjectSession::commandFailed, this,
        [this, ctx](const QString &, const QString &message) {
            ctx->pendingSelectionId.clear(); ctx->editCreatedText = false; ctx->saveAfterRename = false;
            if (ctx == m_current && (!m_deferredActivation.isEmpty() || !m_pendingProjectSwitch.isEmpty())) {
                m_deferredActivation.clear(); m_pendingProjectSwitch.clear();
                emit projectSwitchCancelled();
            }
            if (ctx == m_closeTarget) { m_closeAfterSave = false; emit closeRequestChanged(); }
            if (ctx == m_workflowOwner && workflowBusy()) failWorkflow(message);
            else showToast(message);
            discardOpening(ctx);
        });
    connect(&ctx->project, &project::ProjectSession::busyChanged, this, [this, ctx] {
        if (ctx->saveAfterRename && !ctx->project.busy()) {
            ctx->saveAfterRename = false; ctx->project.saveProject();
        }
        if (ctx == m_current && !ctx->project.busy() && !m_pendingProjectSwitch.isEmpty())
            QTimer::singleShot(0, this, [this] { executeProjectSwitch(); });
        if (ctx == m_current && !ctx->project.busy() && !m_deferredActivation.isEmpty()) {
            const auto id = std::exchange(m_deferredActivation, {});
            QTimer::singleShot(0, this, [this, id] { activateProject(id); });
        }
    });
    connect(&ctx->agent, &agent::AgentSession::submissionRejected, this,
            [this, ctx](const QString &, const QString &message) { showToast(message); });
    connect(&ctx->agent, &agent::AgentSession::hostToolRequested,
            this, [this, ctx](const QString &id, const QString &tool, const QJsonObject &args) { executeHostTool(ctx, id, tool, args); });
    connect(&ctx->project, &project::ProjectSession::hostOperationFinished, this,
            [this, ctx](const QString &requestId, bool ok, const QString &code,
                   const QString &message, const QJsonObject &payload) {
        const bool overview = m_agentSceneOverviews.remove(ctx->id + "/" + requestId);
        if (ok) {
            ctx->agent.completeHostTool(requestId,
                {{QStringLiteral("ok"), true},
                 {QStringLiteral("content"), overview ? agentSceneOverview(payload) : payload},
                 {QStringLiteral("summary"), QStringLiteral("maker-sdk project operation completed")},
                 {QStringLiteral("metadata"), QJsonObject{{QStringLiteral("source"), QStringLiteral("maker-sdk")}}}});
        } else {
            ctx->agent.completeHostTool(requestId,
                {{QStringLiteral("ok"), false},
                 {QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), code},
                                                        {QStringLiteral("message"), message},
                                                        {QStringLiteral("retryable"), code == QStringLiteral("revision_conflict")},
                                                        {QStringLiteral("details"), QJsonObject{}}}}});
        }
    });
}

void AppController::contextOpened(ProjectContext *ctx)
{
    if (ctx == m_opening && !m_openingProposalId.isEmpty()) {
        auto *proposal = findFurnitureProposal(m_openingProposalId);
        if (!proposal || !proposal->sourceSettled() || proposal->state() != "opening") {
            discardOpening(ctx); return;
        }
        proposal->markOpened(ctx->id);
        m_openingProposalId.clear();
    }
    if (ctx == m_workflowOwner && m_workflow == Workflow::CommunityModelCreating) {
        m_communityModelCreated = true;
        return;
    }
    ctx->agent.clearImage();
    ctx->visibleTab = true;
    m_projectLibrary.opened(ctx->project.projectRoot(), ctx->project.title(), ctx->relocatedId);
    ctx->relocatedId.clear();
    QPointer<ProjectContext> owner(ctx);
    QTimer::singleShot(0, this, [this, owner] {
        if (!owner) return;
        if (m_opening == owner) m_opening.clear();
        activateContext(owner);
    });
}

void AppController::discardOpening(ProjectContext *ctx)
{
    if (!ctx || m_opening != ctx) return;
    if (auto *proposal = findFurnitureProposal(std::exchange(m_openingProposalId, {}))) proposal->openFailed();
    m_opening.clear();
    if (ctx != m_current) { m_contexts.removeAll(ctx); ctx->deleteLater(); }
    emit projectTabsChanged();
    emit projectSwitchCancelled();
}
}
