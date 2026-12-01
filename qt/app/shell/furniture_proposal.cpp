#include "app/shell/furniture_proposal.h"
#include "app/community/example_projects.h"
#include "app/project/maker_sdk_adapter.h"
#include <QDir>
#include <QJsonArray>
#include <QUuid>
#include <utility>

namespace cavo::shell {

FurnitureProposal::FurnitureProposal(const QString &source, const QString &conversation, const QString &turn,
                                     project::ProjectSession *project,
                                     const QString &libraryPath, const QJsonObject &request, QObject *parent)
    : QObject(parent), id(QUuid::createUuid().toString(QUuid::WithoutBraces)), sourceId(source),
      conversationId(conversation), turnId(turn), sourceRevision(project->revision()), m_source(project),
      m_storage(QDir::tempPath() + "/cavo-proposal-XXXXXX"),
      m_project(std::make_unique<project::MakerSdkAdapter>(libraryPath)), m_request(request),
      m_title(!request.contains("design") ? QStringLiteral("单板榫卯桌方案")
            : request.value("design").toObject().value("kind") == "fingerJointBox" ? QStringLiteral("指接板式盒方案")
            : QStringLiteral("板件组合方案"))
{
    connect(project, &project::ProjectSession::revisionChanged, this, [this] {
        if (!current() && m_state != "opened" && m_state != "discarded")
            finish("expired", "revision_conflict", QStringLiteral("源工程已修改，请按当前版本重新生成方案"));
    });
    connect(project, &QObject::destroyed, this, [this] { expire(QStringLiteral("源工程已关闭，请重新生成方案")); });
    connect(&m_project, &project::ProjectSession::busyChanged, this, [this] {
        if (!m_project.busy()) QTimer::singleShot(0, this, &FurnitureProposal::advance);
    });
    connect(&m_project, &project::ProjectSession::commandFailed, this,
        [this](const QString &code, const QString &message) { finish("error", code, message); });
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        finish("error", "host_timeout", QStringLiteral("生成方案超时，请重试"));
    });
}

bool FurnitureProposal::current() const
{
    return m_source && m_source->revision() == sourceRevision && m_state != "expired";
}

bool FurnitureProposal::sourceSettled() const
{
    return current() && !m_source->busy() && m_source->sceneRevision() == sourceRevision;
}

QVariantMap FurnitureProposal::data() const
{
    auto params = m_request.value(m_request.contains("design") ? "design" : "params").toObject();
    const auto definitions = m_project.space3d().value("definitions").toArray();
    if (!definitions.isEmpty()) params = definitions.first().toObject().value("extensions").toObject()
        .value("generator").toObject().value("params").toObject();
    const bool table = m_request.contains("params");
    const bool box = m_request.value("design").toObject().value("kind") == "fingerJointBox";
    return {{"id", id}, {"turnId", turnId}, {"conversationId", conversationId},
        {"title", m_title}, {"state", m_state}, {"message", m_message},
        {"kind", table ? "table" : box ? "box" : "composition"}, {"sourceRevision", sourceRevision},
        {"widthMm", params.value(box ? "widthMm" : "tableLengthMm").toDouble()},
        {"depthMm", params.value(box ? "depthMm" : "tableWidthMm").toDouble()},
        {"heightMm", params.value(box ? "heightMm" : "tableHeightMm").toDouble()},
        {"thicknessMm", params.value("materialThicknessMm").toDouble()},
        {"partCount", definitions.size()}};
}

bool FurnitureProposal::start()
{
    if (!m_storage.isValid() || !current()) {
        finish("error", "proposal_unavailable", QStringLiteral("无法创建独立方案工程")); return false;
    }
    m_timeout.start(55000);
    if (m_project.createNewProject(m_storage.path(), m_title)) return true;
    finish("error", "proposal_unavailable", QStringLiteral("无法启动方案工程")); return false;
}

void FurnitureProposal::advance()
{
    if (m_finished || m_project.busy()) return;
    if (!current()) { finish("expired", "revision_conflict", QStringLiteral("源工程已修改，请重新生成方案")); return; }
    bool accepted = false;
    if (m_stage == Stage::Create) {
        m_stage = Stage::Generate;
        accepted = m_request.contains("design")
            ? m_project.generateFurnitureDesign(m_project.revision(), m_request.value("design").toObject())
            : m_project.generateFurniture(m_project.revision(), m_request.value("params").toObject());
    } else if (m_stage == Stage::Generate && m_project.sceneRevision() == m_project.revision()) {
        m_stage = Stage::Save;
        accepted = m_project.saveProject();
    } else if (m_stage == Stage::Save && !m_project.dirty() && m_project.sceneRevision() == m_project.revision()) {
        m_stage = Stage::Done;
        finish("ready", {}, QStringLiteral("当前仅为生成预览，请选择拒绝或应用到画布"));
        return;
    }
    if (!accepted) finish("error", "operation_rejected", QStringLiteral("SDK 未完成方案生成或保存"));
}

void FurnitureProposal::finish(const QString &state, const QString &code, const QString &message)
{
    if (m_state == "opened" || m_state == "discarded" || m_state == "expired") return;
    m_timeout.stop();
    m_state = state; m_message = message;
    emit changed();
    if (!std::exchange(m_finished, true)) emit finished(state == "ready", code, message);
}

void FurnitureProposal::cancel()
{
    if (m_state == "opening" || m_state == "opened") return;
    finish("discarded", "cancelled", QStringLiteral("已拒绝方案，源工程保持原样"));
}

void FurnitureProposal::expire(const QString &message)
{
    if (m_state != "opened" && m_state != "discarded") finish("expired", "proposal_expired", message);
}

QString FurnitureProposal::prepareOpen(const QString &parentDirectory)
{
    if (!sourceSettled() || m_state != "ready" || !QDir().mkpath(parentDirectory)) return {};
    auto destination = std::make_unique<QTemporaryDir>(QDir(parentDirectory).filePath(m_title + "-XXXXXX"));
    if (!destination->isValid() || !QDir().rmdir(destination->path())) return {};
    QString error;
    // Copy only the SDK-saved project and its assets, using the existing project copy mechanism.
    if (!community::copyExampleProject(m_project.projectRoot(), destination->path(), error)) return {};
    m_destination = std::move(destination);
    m_state = "opening"; emit changed();
    return m_destination->path();
}

void FurnitureProposal::openFailed()
{
    if (m_state == "opening") { m_state = "ready"; emit changed(); }
}

void FurnitureProposal::markOpened(const QString &contextId)
{
    if (!m_destination) return;
    m_destination->setAutoRemove(false);
    m_openedContextId = contextId;
    m_state = "opened"; m_message = QStringLiteral("已应用到画布，可在当前对话继续修改"); emit changed();
}
}
