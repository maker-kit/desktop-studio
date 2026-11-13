#include "app/shell/app_controller.h"
#include <QFile>
#include <QTimer>

namespace cavo::shell {
void AppController::bindProjectWorkflows(ProjectContext *ctx)
{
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
}
