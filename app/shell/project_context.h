#pragma once

#include "app/agent/agent_session.h"
#include "app/canvas/ink_project_session.h"
#include "app/layout/layout_session.h"
#include "app/process/process_session.h"
#include "app/project/project_session.h"
#include "app/scene3d/scene3d_session.h"
#include <QUuid>
#include <QTemporaryDir>

namespace cavo::shell {

class ProjectContext final : public QObject {
    Q_OBJECT
public:
    explicit ProjectContext(const QString &libraryPath, QObject *parent = nullptr);
    QJsonObject object(const QString &id) const;

    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString conversationId = id;
    // The AI entry owns an unsaved blank source until an independent proposal is adopted.
    std::unique_ptr<QTemporaryDir> draftStorage;
    QString initialPrompt, previewProposalId;
    project::ProjectSession project;
    canvas::InkProjectSession ink{&project, this};
    scene3d::Scene3dSession scene3d{&project, this};
    layout::LayoutSession layout{this};
    process::ProcessSession process{this};
    std::unique_ptr<agent::AgentSession> agent;
    QList<QMetaObject::Connection> agentConnections;
    QString selectedObjectId, pendingSelectionId, photoBackgroundPath, relocatedId;
    bool editCreatedText = false, saveAfterRename = false, visibleTab = false;
    QVariantMap viewState;

signals:
    void selectionChanged();
    void inlineEditRequested(const QString &id);
};
}
