#include "app/shell/project_context.h"
#include "app/project/maker_sdk_adapter.h"
#include <QStandardPaths>
#include <utility>

namespace cavo::shell {

ProjectContext::ProjectContext(const QString &libraryPath, QObject *parent)
    : QObject(parent), project(std::make_unique<project::MakerSdkAdapter>(libraryPath), this),
      agent(std::make_unique<agent::AgentSession>(this, QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                  + QStringLiteral("/agent-task/") + id, nullptr, project.furnitureDiscoverySchema()))
{
    // Derived plates remain attached to this authoritative project, even off screen.
    layout.bindProject(&project);
    connect(&layout, &layout::LayoutSession::layoutInvalidated, &process, &process::ProcessSession::invalidate);
    connect(&project, &project::ProjectSession::processingChanged, &process,
            [this] { process.invalidate(QStringLiteral("工程修订已变化")); });
    connect(&project, &project::ProjectSession::camGenerated, &process, &process::ProcessSession::markReady);
    connect(&project, &project::ProjectSession::camGenerationFailed, &process, &process::ProcessSession::setUnavailable);
    connect(&project, &project::ProjectSession::objectAdded, this,
            [this](const QString &value) { pendingSelectionId = value; });
    // Surface bindings are synchronized on the snapshot notification, after
    // sceneChanged. Resolve pending selection against that same final state.
    connect(&project, &project::ProjectSession::sceneSnapshotChanged, this, [this] {
        if (!selectedObjectId.isEmpty() && object(selectedObjectId).isEmpty()) {
            selectedObjectId.clear(); emit selectionChanged();
        }
        if (!pendingSelectionId.isEmpty() && !object(pendingSelectionId).isEmpty()) {
            selectedObjectId = std::exchange(pendingSelectionId, {});
            emit selectionChanged();
            if (std::exchange(editCreatedText, false)) emit inlineEditRequested(selectedObjectId);
        }
    });
}

QJsonObject ProjectContext::object(const QString &id) const
{
    const auto objects = scene3d.surfaceEditing() ? scene3d.surfaceObjects() : project.sceneObjects();
    for (const auto &entry : objects) {
        const auto value = QJsonObject::fromVariantMap(entry.toMap());
        if (value.value(QStringLiteral("id")).toString() == id) return value;
    }
    return {};
}
}
