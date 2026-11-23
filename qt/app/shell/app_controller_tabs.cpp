#include "app/shell/app_controller.h"
#include "app/shell/furniture_proposal.h"
#include <QTimer>
#include <utility>

namespace cavo::shell {

QVariantList AppController::projectTabs() const
{
    QVariantList result;
    for (auto *ctx : m_contexts)
        if (ctx->visibleTab && ctx->project.revision() > 0)
            result.append(QVariantMap{{"id", ctx->id}, {"title", ctx->project.title()},
                                      {"dirty", ctx->project.dirty()}, {"root", ctx->project.projectRoot()}});
    return result;
}

bool AppController::switchAllowed(ProjectContext *target)
{
    QString reason;
    if (m_opening) reason = QStringLiteral("请等待工程打开完成");
    else if (workflowBusy()) reason = m_workflowStatus;
    else if (m_closeAfterSave || projectContext().project.busy() || (target && target->project.busy()))
        reason = QStringLiteral("请等待工程操作完成");
    else if (projectContext().agent->state() == QStringLiteral("running"))
        reason = QStringLiteral("AI 回合仍在运行，请先停止并等待结束");
    if (reason.isEmpty()) return true;
    showToast(reason); return false;
}

void AppController::cancelActivation() { m_activationCancelled = true; }

bool AppController::activateProject(const QString &id)
{
    if (m_closeTarget || m_exiting) return false;
    for (auto *ctx : m_contexts) {
        if (ctx->id != id || ctx->project.revision() == 0) continue;
        if (ctx == m_current) {
            ctx->visibleTab = true; emit projectTabsChanged(); emit projectViewRequested(); return true;
        }
        if (!switchAllowed(ctx)) return false;
        m_activationCancelled = false;
        emit activeContextChanging();
        if (m_activationCancelled) { emit projectSwitchCancelled(); return false; }
        if (projectContext().project.busy()) { m_deferredActivation = id; return true; }
        return activateContext(ctx);
    }
    return false;
}

bool AppController::activateContext(ProjectContext *ctx)
{
    if (m_current) {
        m_current->agent->invalidateImagePicker();
        m_current->scene3d.setPlaying(false);
        m_current->process.setPlaying(false);
        m_current->scene3d.cancelNodeMove();
    }
    ctx->agent->invalidateImagePicker();
    ctx->visibleTab = true;
    m_current = ctx;
    ++m_activationGeneration;
    emit activeContextChanged();
    emit furnitureProposalsChanged();
    emit selectedObjectChanged();
    emit projectTabsChanged();
    emit projectViewRequested();
    return true;
}

QVariantMap AppController::projectCloseRequest() const
{
    if (!m_closeTarget) return {};
    return {{"id", m_closeTarget->id}, {"title", m_closeTarget->project.title()},
            {"dirty", m_closeTarget->project.dirty()}, {"exiting", m_exiting},
            {"saving", m_closeAfterSave}};
}

bool AppController::requestCloseProject(const QString &id)
{
    if (!switchAllowed() || m_closeTarget) return false;
    for (auto *ctx : m_contexts) {
        if (ctx->id != id || !ctx->visibleTab || !switchAllowed(ctx)) continue;
        m_activationCancelled = false;
        emit activeContextChanging();
        if (m_activationCancelled || projectContext().project.busy()) {
            emit projectSwitchCancelled(); return false;
        }
        m_closeTarget = ctx;
        m_closeGeneration = m_activationGeneration;
        m_closeRevision = ctx->project.revision();
        emit closeRequestChanged(); emit projectCloseRequested(); return true;
    }
    return false;
}

bool AppController::confirmProjectClose(const QString &choice)
{
    if (choice == "cancel") {
        m_closeTarget.clear(); m_exitQueue.clear(); m_exiting = false; m_closeAfterSave = false;
        emit closeRequestChanged(); emit projectSwitchCancelled(); return true;
    }
    auto *ctx = m_closeTarget.data();
    if (!ctx || m_closeAfterSave || m_closeGeneration != m_activationGeneration
        || m_closeRevision != ctx->project.revision()) {
        showToast(QStringLiteral("工程已变化，请取消后重新确认")); return false;
    }
    if (!switchAllowed(ctx)) return false;
    if (choice == "save") {
        if (ctx->draftStorage || (ctx == m_current && proposalScene())) {
            showToast(QStringLiteral("方案预览不可保存，请先应用方案或收起预览")); return false;
        }
        m_closeAfterSave = ctx->project.saveProject();
        emit closeRequestChanged(); return false;
    }
    if (choice != "keep" && choice != "discard") return false;
    finishClose(ctx); return true;
}

void AppController::finishClose(ProjectContext *ctx)
{
    ctx->agent->invalidateImagePicker(); ctx->scene3d.setPlaying(false);
    ctx->process.setPlaying(false);
    m_closeTarget.clear(); m_closeAfterSave = false;
    emit closeRequestChanged(); emit projectCloseCompleted();
    if (m_exiting) { QTimer::singleShot(0, this, &AppController::nextExitConfirmation); return; }
    ctx->visibleTab = false;
    ctx->previewProposalId.clear();
    for (auto *proposal : m_furnitureProposals)
        if (proposal->sourceId == ctx->id) proposal->expire(QStringLiteral("源工程已关闭，请重新生成方案"));
    if (ctx == m_current) {
        const auto index = m_contexts.indexOf(ctx);
        ProjectContext *next = nullptr;
        for (int i = index + 1; i < m_contexts.size(); ++i)
            if (m_contexts[i]->visibleTab) { next = m_contexts[i]; break; }
        if (!next) for (int i = index - 1; i >= 0; --i)
            if (m_contexts[i]->visibleTab) { next = m_contexts[i]; break; }
        if (next) { activateContext(next); return; }
        ++m_activationGeneration;
        emit activeContextChanged();
    }
    emit projectSwitchCancelled(); emit projectTabsChanged();
}

bool AppController::requestExit()
{
    if (m_closeTarget || !switchAllowed()) return false;
    m_activationCancelled = false; emit activeContextChanging();
    if (m_activationCancelled || projectContext().project.busy()) {
        emit projectSwitchCancelled(); return false;
    }
    for (auto *ctx : m_contexts) if (!ctx->draftStorage && ctx->project.dirty()) m_exitQueue.append(ctx);
    if (m_exitQueue.isEmpty()) return true;
    m_exiting = true; nextExitConfirmation(); return false;
}

void AppController::nextExitConfirmation()
{
    if (m_exitQueue.isEmpty()) { m_exiting = false; emit exitApproved(); return; }
    m_closeTarget = m_exitQueue.takeFirst();
    m_closeGeneration = m_activationGeneration;
    m_closeRevision = m_closeTarget->project.revision();
    emit closeRequestChanged(); emit projectCloseRequested();
}
}
