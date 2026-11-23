#include "app/shell/app_controller.h"
#include <QFile>
#include <QJsonArray>
#include <QTimer>

namespace cavo::shell {
void AppController::bindProjectWorkflows(ProjectContext *ctx)
{
    const auto jobChanged = [this] {
        emit jobExecutionChanged();
        QTimer::singleShot(0, this, &AppController::continueJobPreparation);
    };
    connect(&ctx->project, &project::ProjectSession::busyChanged, this, jobChanged);
    connect(&ctx->process, &process::ProcessSession::stateChanged, this, jobChanged);
    connect(&ctx->project, &project::ProjectSession::busyChanged, this, [this, ctx] {
        if (ctx != m_workflowOwner || ctx->project.busy()) return;
        QTimer::singleShot(0, this, &AppController::continueCommunityModelImport);
    });
    connect(&ctx->project, &project::ProjectSession::projectSaved, this, [this, ctx] {
        if (ctx != m_workflowOwner) return;
        if (!ctx->project.coverPending()) continuePublishAfterSave();
    });
    connect(&ctx->project, &project::ProjectSession::coverFinished, this, [this, ctx] { if (ctx == m_workflowOwner) continuePublishAfterSave(); });
    connect(&ctx->project, &project::ProjectSession::workspaceChecked, this,
            [this, ctx](const QString &state, const QJsonObject &) {
        if (ctx != m_workflowOwner) return;
        if (m_workflow != Workflow::PublishChecking)
            return;
        if (state != QStringLiteral("unchanged")) {
            failWorkflow(state == QStringLiteral("changed")
                ? QStringLiteral("AI 工作区有未刷新修改，请先刷新再发布")
                : QStringLiteral("AI 工作区校验失败，不能发布当前工程"));
            return;
        }
        setWorkflow(Workflow::PublishExporting, QStringLiteral("正在导出当前工程归档"));
        if (!ctx->project.exportArchive(m_publishArchivePath))
            failWorkflow(QStringLiteral("无法启动 maker-sdk 工程导出"));
    });
    connect(&ctx->project, &project::ProjectSession::archiveReady, this,
            [this, ctx](const QString &path, const QString &sha256, qint64 sizeBytes,
                   int formatVersion) {
        if (ctx != m_workflowOwner) return;
        if (m_workflow != Workflow::PublishExporting || path != m_publishArchivePath)
            return;
        if (sha256.size() != 64 || sizeBytes <= 0 || formatVersion <= 0) {
            failWorkflow(QStringLiteral("maker-sdk 导出的工程归档元数据无效"));
            return;
        }
        setWorkflow(Workflow::PublishUploadProject, QStringLiteral("正在上传工程归档"));
        m_assets.uploadFile(QStringLiteral("project"), path, QStringLiteral("application/zip"),
                            formatVersion);
    });
    connect(&ctx->project, &project::ProjectSession::projectImported, this,
            [this, ctx](const QString &root) {
        if (ctx != m_workflowOwner) return;
        if (m_workflow == Workflow::LocalImporting && root == m_localImportRoot) {
            m_localImportRoot.clear();
            finishWorkflow(QStringLiteral("本地工程归档已校验并打开"));
            return;
        }
        if (m_workflow != Workflow::CommunityImporting || root != m_communityImportRoot)
            return;
        QFile::remove(m_communityArchivePath);
        m_communityArchivePath.clear();
        m_communityImportRoot.clear();
        finishWorkflow(QStringLiteral("社区工程已下载、校验并作为本地副本打开"));
    });
}

void AppController::continueCommunityModelImport()
{
    auto *ctx = m_workflowOwner.data();
    if (!ctx || ctx != m_opening || ctx->project.busy()) return;
    if (m_workflow == Workflow::CommunityModelCreating && m_communityModelCreated) {
        setWorkflow(Workflow::CommunityModelImporting, QStringLiteral("正在由 SDK 检查并导入社区模型"));
        if (!ctx->project.importGltf(m_communityArchivePath, m_communityModelImportMode)
            && m_workflow == Workflow::CommunityModelImporting)
            failWorkflow(QStringLiteral("无法启动 SDK 模型导入"));
    } else if (m_workflow == Workflow::CommunityModelImporting) {
        if (ctx->project.sceneRevision() != ctx->project.revision()
            || ctx->project.space3d().value("nodes").toArray().isEmpty()) {
            failWorkflow(QStringLiteral("模型导入未返回可用的三维场景"));
            return;
        }
        setWorkflow(Workflow::CommunityModelSaving, QStringLiteral("正在保存社区模型工程"));
        if (!ctx->project.saveProject() && m_workflow == Workflow::CommunityModelSaving)
            failWorkflow(QStringLiteral("无法保存社区模型工程"));
    } else if (m_workflow == Workflow::CommunityModelSaving) {
        if (ctx->project.dirty()) {
            failWorkflow(QStringLiteral("社区模型工程未完成保存"));
            return;
        }
        m_communityModelCreated = false;
        m_communityImportRoot.clear();
        finishWorkflow(QStringLiteral("社区模型已校验、导入并保存为本地工程"));
        contextOpened(ctx);
    }
}
}
