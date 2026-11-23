#include "app/project/maker_sdk_adapter.h"

#include <QHash>
#include <algorithm>

namespace cavo::project {
namespace {

QJsonValue borderDesign(const QJsonValue &value)
{
    if (!value.isObject()) return QJsonValue::Null;
    const auto border = value.toObject();
    return QJsonObject{{"style", border.value("style")}, {"paddingMm", border.value("paddingMm")},
                       {"output", border.value("output")}, {"laser", border.value("laser")}};
}

bool matchesHistorySpace(const QJsonValue &expected, const QJsonValue &current)
{
    if (expected == current) return true;
    auto before = expected.toObject();
    auto after = current.toObject();
    // Deleting typed references keeps the SDK's upgraded schema and file format.
    const auto oldSchema = before.value("schemaVersion").toInt();
    const auto newSchema = after.value("schemaVersion").toInt();
    if (oldSchema < 1 || newSchema > 3 || oldSchema > newSchema)
        return false;
    before.remove("schemaVersion"); after.remove("schemaVersion");
    for (const auto *key : {"surfaceBindings", "pointEngravingSetups"}) {
        if (before.value(key).isArray() && before.value(key).toArray().isEmpty()) before.remove(key);
        if (after.value(key).isArray() && after.value(key).toArray().isEmpty()) after.remove(key);
    }
    return before == after;
}

void removeBindings(QJsonArray &edits, const QJsonArray &bindings)
{
    for (const auto &value : bindings)
        edits.append(QJsonObject{{"kind", "setSurfaceBinding"}, {"id", value.toObject().value("id")},
                                 {"binding", QJsonValue::Null}});
}

void restoreBindings(QJsonArray &edits, const QJsonArray &bindings)
{
    for (const auto &value : bindings) {
        auto binding = value.toObject();
        const auto id = binding.take("id");
        edits.append(QJsonObject{{"kind", "setSurfaceBinding"}, {"id", id}, {"binding", binding}});
    }
}

} // namespace

bool MakerSdkAdapter::supportsCheckpoint(const QString &kind) const
{
    const auto history = m_capabilities.value("project").toObject().value("transactionHistory").toObject();
    const auto actions = history.value("actions").toArray();
    return actions.contains("undoTransaction") && actions.contains("redoTransaction")
        && history.value("checkpointKinds").toArray().contains(kind)
        && history.value("hostEditReplay") == "preserve-matching-redo-checkpoint";
}

bool MakerSdkAdapter::recordCheckpoint(PortResult &result, const QString &kind)
{
    if (!result.ok || !supportsCheckpoint(kind)) return false;
    const auto id = result.payload.value("checkpointId").toString();
    const bool recorded = result.payload.value("undoCheckpoint").toBool() && !id.isEmpty()
        && result.payload.value("transactionKind") == kind;
    result.payload.insert("historyRecorded", recorded);
    if (recorded) {
        HistoryEntry entry;
        entry.checkpointId = id;
        entry.transactionKind = kind;
        m_undo.append(entry);
        m_redo.clear();
        m_checkpointRedo.clear();
    }
    return true;
}

PortResult MakerSdkAdapter::applyCommands(std::uint64_t expectedRevision, const QJsonObject &batch)
{
    const auto action = batch.value(QStringLiteral("action")).toString();
    if (action == QStringLiteral("undoRefresh") || action == QStringLiteral("redoRefresh")) {
        if (batch.contains("edits") || batch.contains("historyReplay") || batch.contains("expectedCheckpointId"))
            return PortResult::failure("invalid_argument", QStringLiteral("撤销或重做不能与编辑混合执行"));
        return applyHistory(expectedRevision, action == QStringLiteral("undoRefresh"));
    }
    if (!action.isEmpty() || batch.contains("historyReplay") || batch.contains("expectedCheckpointId"))
        return PortResult::failure("invalid_argument", QStringLiteral("历史事务只能通过撤销或重做入口执行"));
    for (const auto &value : batch.value("edits").toArray()) {
        const auto edit = value.toObject();
        if (edit.value("kind") == "delete3dNodeSubtree") {
            if (!supportsCheckpoint("delete3dNodeSubtree"))
                return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持模型删除撤销"));
            if (edit.value("detachedObjects").toString("reject") != "reject")
                return PortResult::failure("unsupported", QStringLiteral("删除模型前请先移除关联表面内容"));
        }
    }
    const auto before = snapshot();
    if (!before.ok)
        return before;
    auto result = applyRaw(expectedRevision, batch);
    if (result.ok) {
        const auto kind = result.payload.value("transactionKind").toString();
        if ((kind == "delete3dNodeSubtree" || kind == "space3dSchemaUpgrade")
            && recordCheckpoint(result, kind)) return result;
        m_checkpointRedo.clear();
        const auto after = snapshot();
        const auto edits = batch.value("edits").toArray();
        const bool creates3d = std::any_of(edits.begin(), edits.end(), [](const QJsonValue &edit) {
            const auto kind = edit.toObject().value("kind").toString();
            return kind == QStringLiteral("add3dNode") || kind == QStringLiteral("add3dDefinition");
        });
        if (creates3d) {
            m_undo.clear();
            m_redo.clear();
            result.payload.insert("historyReset", true);
            return result;
        }
        const bool metadataOnly = !edits.isEmpty() && std::all_of(edits.begin(), edits.end(), [](const QJsonValue &edit) {
            return edit.toObject().value("kind").toString() == QStringLiteral("setProjectTitle");
        });
        const bool borderOnly = !edits.isEmpty() && std::all_of(edits.begin(), edits.end(), [](const QJsonValue &edit) {
            return edit.toObject().value("kind").toString() == QStringLiteral("setObjectBorder");
        });
        m_undo.append({false,
            before.payload.value(QStringLiteral("scene")).toObject().value(QStringLiteral("objects")).toArray(),
            after.payload.value(QStringLiteral("scene")).toObject().value(QStringLiteral("objects")).toArray(),
            before.payload.value("projectTitle"), after.payload.value("projectTitle"), metadataOnly, borderOnly,
            before.payload.value("scene").toObject().value("space3d"),
            after.payload.value("scene").toObject().value("space3d")});
        result.payload.insert("historyRecorded", true);
        result.payload.insert("metadataOnly", metadataOnly);
        m_redo.clear();
    }
    return result;
}

PortResult MakerSdkAdapter::applyHistory(std::uint64_t expectedRevision, bool undo)
{
    auto &source = undo ? m_undo : m_redo;
    auto &destination = undo ? m_redo : m_undo;
    if (source.isEmpty())
        return PortResult::failure(QStringLiteral("not_found"), QStringLiteral("没有可撤销或重做的修改"));
    const auto entry = source.last();
    // Empty IDs denote the host edit; assets undo newest first and redo oldest first.
    auto steps = entry.assetCheckpointIds;
    if (undo) { std::reverse(steps.begin(), steps.end()); steps.prepend(QString{}); }
    else steps.append(QString{});
    PortResult result;
    quint64 revision = expectedRevision;
    QStringList completed;
    for (const auto &id : steps) {
        result = id.isEmpty() ? replayHistoryEntry(revision, entry, undo) : replayCheckpoint(revision, id, undo);
        if (!result.ok) {
            if (completed.isEmpty()) return result;
            for (auto it = completed.crbegin(); it != completed.crend(); ++it) {
                const auto recovered = it->isEmpty() ? replayHistoryEntry(revision, entry, !undo)
                                                     : replayCheckpoint(revision, *it, !undo);
                if (!recovered.ok) return historyRecovery(result, true);
                revision = recovered.payload.value("revision").toInteger();
            }
            return historyRecovery(result, false);
        }
        revision = result.payload.value("revision").toInteger();
        completed.append(id);
    }
    if (result.ok) destination.append(source.takeLast());
    return result;
}

PortResult MakerSdkAdapter::replayCheckpoint(std::uint64_t revision, const QString &id, bool undo)
{
    auto result = applyRaw(revision, {{"action", undo ? "undoTransaction" : "redoTransaction"},
                                     {"expectedCheckpointId", id}});
    if (result.ok) {
        if (undo) m_checkpointRedo.append(id);
        else if (!m_checkpointRedo.isEmpty()) m_checkpointRedo.removeLast();
    }
    return result;
}

PortResult MakerSdkAdapter::replayHistoryEntry(std::uint64_t expectedRevision, const HistoryEntry &entry, bool undo)
{
    PortResult result;
    if (!entry.checkpointId.isEmpty()) {
        result = replayCheckpoint(expectedRevision, entry.checkpointId, undo);
    } else if (entry.refresh) {
        result = applyRaw(expectedRevision, {{QStringLiteral("action"), undo
            ? QStringLiteral("undoRefresh") : QStringLiteral("redoRefresh")}});
    } else {
        const auto current = snapshot();
        if (!current.ok)
            return current;
        const auto objects = current.payload.value(QStringLiteral("scene")).toObject()
                                 .value(QStringLiteral("objects")).toArray();
        const auto expectedTitle = undo ? entry.afterTitle : entry.beforeTitle;
        const auto expected3d = undo ? entry.after3d : entry.before3d;
        if (objects != (undo ? entry.after : entry.before)
            || (!expected3d.isUndefined() && !matchesHistorySpace(expected3d, current.payload.value("scene").toObject().value("space3d")))
            || (!expectedTitle.isUndefined() && current.payload.value("projectTitle") != expectedTitle))
            return PortResult::failure(QStringLiteral("revision_conflict"), QStringLiteral("场景已变化，无法应用历史修改"));
        if (!entry.forwardEdits.isEmpty()) {
            QJsonObject replay{{"edits", undo ? entry.reverseEdits : entry.forwardEdits}};
            if (!m_checkpointRedo.isEmpty())
                replay.insert("historyReplay", QJsonObject{{"preserveRedoCheckpointId", m_checkpointRedo.last()}});
            return applyRaw(expectedRevision, replay);
        }
        // Rebuild the object sequence in one SDK transaction to preserve stacking order.
        QJsonArray edits;
        const auto restoredTitle = undo ? entry.beforeTitle : entry.afterTitle;
        if (!restoredTitle.isUndefined() && (entry.metadataOnly || restoredTitle != expectedTitle))
            edits.append(QJsonObject{{"kind", "setProjectTitle"}, {"title", restoredTitle}});
        const auto restored3d = undo ? entry.before3d : entry.after3d;
        const auto restoredObjects = undo ? entry.before : entry.after;
        const bool rebuildObjects = !entry.metadataOnly && !entry.borderOnly && objects != restoredObjects;
        const auto existingBindings = expected3d.toObject().value("surfaceBindings").toArray();
        const auto restoredBindings = restored3d.toObject().value("surfaceBindings").toArray();
        const bool rebuildBindings = existingBindings != restoredBindings
            || (rebuildObjects && (!existingBindings.isEmpty() || !restoredBindings.isEmpty()));
        const auto existingSetups = expected3d.toObject().value("pointEngravingSetups").toArray();
        const auto restoredSetups = restored3d.toObject().value("pointEngravingSetups").toArray();
        const bool rebuildSetups = existingSetups != restoredSetups;
        if (rebuildSetups)
            for (const auto &value : existingSetups)
                edits.append(QJsonObject{{"kind", "setPointEngravingSetup"}, {"id", value.toObject().value("id")},
                                         {"setup", QJsonValue::Null}});
        // Remove references before restoring objects, then restore binding order in the same transaction.
        if (rebuildBindings) removeBindings(edits, existingBindings);
        if (restored3d != expected3d) {
            QHash<QString, QJsonObject> expectedNodes;
            for (const auto &value : expected3d.toObject().value("nodes").toArray()) {
                const auto node = value.toObject();
                expectedNodes.insert(node.value("id").toString(), node);
            }
            for (const auto &value : restored3d.toObject().value("nodes").toArray()) {
                const auto node = value.toObject();
                if (expectedNodes.value(node.value("id").toString()) == node) continue;
                edits.append(QJsonObject{{"kind", "reparent3dNode"}, {"id", node.value("id")},
                    {"parentId", node.value("parentId").isUndefined() ? QJsonValue::Null : node.value("parentId")},
                    {"localTransform", node.value("localTransform")}});
            }
        }
        if (entry.borderOnly) {
            const auto restored = undo ? entry.before : entry.after;
            for (qsizetype i = 0; i < restored.size(); ++i) {
                const auto object = restored.at(i).toObject();
                if (object.value("border") == objects.at(i).toObject().value("border")) continue;
                edits.append(QJsonObject{{"kind", "setObjectBorder"}, {"id", object.value("id")},
                                         {"border", borderDesign(object.value("border"))}});
            }
        }
        QJsonArray ids;
        for (const auto &object : objects)
            ids.append(object.toObject().value(QStringLiteral("id")));
        if (rebuildObjects && !ids.isEmpty())
            edits.append(QJsonObject{{QStringLiteral("kind"), QStringLiteral("deleteObjects")},
                                      {QStringLiteral("ids"), ids}});
        for (const auto &object : rebuildObjects ? restoredObjects : QJsonArray{})
            edits.append(QJsonObject{{QStringLiteral("kind"), QStringLiteral("addObject")},
                                      {QStringLiteral("object"), object}});
        if (rebuildBindings) restoreBindings(edits, restoredBindings);
        if (rebuildSetups)
            for (const auto &value : restoredSetups) {
                auto setup = value.toObject();
                const auto id = setup.take("id");
                edits.append(QJsonObject{{"kind", "setPointEngravingSetup"}, {"id", id}, {"setup", setup}});
            }
        QJsonObject replay{{"edits", edits}};
        // SDK checkpoints and host edits share one visible history, but have separate stacks.
        if (!m_checkpointRedo.isEmpty())
            replay.insert("historyReplay", QJsonObject{{"preserveRedoCheckpointId", m_checkpointRedo.last()}});
        result = applyRaw(expectedRevision, replay);
        result.payload.insert("metadataOnly", entry.metadataOnly);
    }
    return result;
}

PortResult MakerSdkAdapter::applyAssetObject(const PortResult &asset, const QJsonObject &batch)
{
    auto result = applyCommands(asset.payload.value("revision").toInteger(), batch);
    if (!result.ok) return rollbackAsset(asset, result);
    if (asset.payload.value("undoCheckpoint").toBool() && supportsCheckpoint("importAsset"))
        m_undo.last().assetCheckpointIds.append(asset.payload.value("checkpointId").toString());
    return result;
}

PortResult MakerSdkAdapter::rollbackAsset(const PortResult &asset, PortResult failure)
{
    if (!asset.payload.value("undoCheckpoint").toBool() || !supportsCheckpoint("importAsset"))
        return failure;
    const auto restored = replayCheckpoint(asset.payload.value("revision").toInteger(),
                                          asset.payload.value("checkpointId").toString(), true);
    // The failed user action has no visible history item; a new branch already cleared redo.
    m_checkpointRedo.clear();
    return historyRecovery(failure, !restored.ok, true);
}

PortResult MakerSdkAdapter::rollbackAssets(const QList<PortResult> &assets, PortResult failure)
{
    if (assets.isEmpty()) return failure;
    const auto current = snapshot();
    if (!current.ok) return historyRecovery(failure, true);
    auto revision = current.payload.value("revision").toInteger();
    for (auto it = assets.crbegin(); it != assets.crend(); ++it) {
        const auto restored = replayCheckpoint(revision, it->payload.value("checkpointId").toString(), true);
        if (!restored.ok) return historyRecovery(failure, true);
        revision = restored.payload.value("revision").toInteger();
    }
    m_checkpointRedo.clear();
    return historyRecovery(failure, false, true);
}

PortResult MakerSdkAdapter::historyRecovery(PortResult failure, bool reset, bool redoCleared)
{
    if (reset) {
        m_undo.clear(); m_redo.clear(); m_checkpointRedo.clear();
        failure.message += QStringLiteral("；历史恢复失败，请检查当前工程");
    }
    const auto current = snapshot();
    if (current.ok) {
        failure.payload = current.payload;
        failure.payload.insert("historyRecovery", true);
        failure.payload.insert("historyReset", reset);
        failure.payload.insert("historyRedoCleared", redoCleared);
    }
    return failure;
}

} // namespace cavo::project
