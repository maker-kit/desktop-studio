#include "app/shell/app_controller.h"

#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>
#include <memory>
#include <utility>

namespace cavo::shell {

bool AppController::executeAgentInkTool(ProjectContext *source, const QString &id, const QString &tool, const QJsonObject &args)
{
    const bool read = tool == "mako__project__scene" && args.contains("ink_object_id");
    const bool write = tool == "mako__project__apply" && args.contains("ink");
    if (!read && !write) return false;
    const auto reject = [source, id](const QString &code, const QString &message) {
        source->agent->completeHostTool(id, {{"ok", false}, {"error", QJsonObject{
            {"code", code}, {"message", message}, {"retryable", code == "revision_conflict" || code == "host_busy"},
            {"details", QJsonObject{}}}}});
    };
    const auto fail = [&](const QString &code, const QString &message) { reject(code, message); return true; };
    if (source != m_current) return fail("inactive_context", QStringLiteral("请回到原工程后再编辑笔画"));
    if (source->project.busy() || m_opening || m_closeTarget || (write && workflowBusy()))
        return fail("host_busy", QStringLiteral("请等待当前工程操作完成"));
    const auto revision = source->project.revision();
    if (!revision || source->project.sceneRevision() != revision
        || (write && args.value("expected_revision").toInteger(-1) != qint64(revision)))
        return fail("revision_conflict", QStringLiteral("工程已变化，请重新读取笔迹"));
    const auto ink = args.value("ink").toObject();
    const auto objectId = read ? args.value("ink_object_id").toString() : ink.value("id").toString();
    const auto frozen = source->agent->state() == "running"
        ? source->agent->turnContext().value("selected_object_id").toString() : QString{};
    if ((!frozen.isEmpty() && frozen != objectId) || (read && objectId.isEmpty()))
        return fail("unsupported_scope", QStringLiteral("笔画目标与提交时的选择范围不一致"));
    if (write) {
        if (args.contains("edits") || args.contains("text") || !args.value("ink").isObject())
            return fail("invalid_argument", QStringLiteral("ink、edits、text 必须且只能提供一种"));
        if (source->process.state() == "ready" || source->scene3d.previewLocked())
            return fail("process_read_only", QStringLiteral("请先返回编辑态再修改笔画"));
        const auto phase = m_device.jobPhase();
        if (QStringList{"downloading", "downloaded", "loaded", "running"}.contains(phase))
            return fail("host_busy", QStringLiteral("设备作业期间不能修改笔画"));
        if (!source->project.space3d().value("nodes").toArray().isEmpty() || source->scene3d.surfaceEditing())
            return fail("unsupported_scope", QStringLiteral("生成笔画目前只支持二维工程，不能代替三维表面绑定"));
        if (source->ink.modified() || source->ink.busy())
            return fail("unsaved_ink", QStringLiteral("请先保存或放弃当前手绘草稿，AI 不会覆盖未保存笔画"));
        for (auto it = ink.begin(); it != ink.end(); ++it)
            if (!QStringList{"id", "expectedSourceAssetHash", "boundsMm", "dpi", "strokes"}.contains(it.key()))
                return fail("invalid_argument", QStringLiteral("仅支持明确的笔画、毫米范围与分辨率，不执行代码或路径"));
        if ((ink.contains("dpi") && !ink.value("dpi").isDouble())
            || (ink.contains("id") && !ink.value("id").isString())
            || (ink.contains("expectedSourceAssetHash") && !ink.value("expectedSourceAssetHash").isString()))
            return fail("invalid_argument", QStringLiteral("笔画分辨率、对象或源摘要类型无效"));
        if (!objectId.isEmpty() && ink.value("expectedSourceAssetHash").toString().isEmpty())
            return fail("invalid_argument", QStringLiteral("替换笔画需要原对象和源资产摘要"));
    }

    QByteArray sourceBytes, png;
    QJsonObject request;
    if (write) {
        const QJsonObject encoded{{"codec", "maker-desktop-ink"}, {"schemaVersion", 1}, {"rendererVersion", 1},
            {"unit", "mm"}, {"boundsMm", ink.value("boundsMm")}, {"dpi", ink.value("dpi").toDouble(254)},
            {"strokes", ink.value("strokes")}};
        QRectF bounds; qreal dpi = 0; QString error; bool unsupported = false;
        auto drawing = canvas::InkDrawing::decodeSource(QJsonDocument(encoded).toJson(QJsonDocument::Compact), bounds, dpi, error, unsupported);
        if (!drawing) return fail("invalid_ink", error);
        sourceBytes = drawing->encodeSource(bounds, dpi, error);
        const auto image = drawing->render(bounds, dpi, error);
        if (sourceBytes.isEmpty() || image.isNull()) return fail("invalid_ink", error);
        QBuffer buffer(&png); buffer.open(QIODevice::WriteOnly);
        if (!image.save(&buffer, "PNG")) return fail("render_failed", QStringLiteral("无法生成透明 PNG"));
        request = {{"id", objectId}, {"expectedSourceAssetHash", ink.value("expectedSourceAssetHash")},
            {"widthMm", bounds.width()}, {"heightMm", bounds.height()}, {"xMm", bounds.x()}, {"yMm", bounds.y()},
            {"name", QStringLiteral("AI 生成笔画")}};
    }

    auto *watch = new QTimer(source);
    watch->setSingleShot(true);
    const auto done = std::make_shared<bool>(false);
    const auto root = source->project.projectRoot();
    QPointer<agent::AgentSession> owner(source->agent.get());
    const auto finish = [this, source, owner, id, watch, done, root, reject](const QString &code, const QString &message,
                                                                  const QJsonObject &content = {}) {
        if (std::exchange(*done, true)) return;
        watch->stop(); watch->deleteLater();
        if (!owner || owner != source->agent.get()) return;
        if (!code.isEmpty()) { reject(code, message); return; }
        if (source != m_current || source->project.projectRoot() != root) {
            reject("inactive_context", QStringLiteral("工程已切换，请回到原工程查看笔画结果")); return;
        }
        source->agent->completeHostTool(id, {{"ok", true}, {"content", content},
            {"summary", "Authoritative editable ink source; generated strokes are not human input"}});
    };
    const auto requestId = std::make_shared<quint64>(0);
    connect(source->agent.get(), &agent::AgentSession::hostToolCancelled, watch, [id, watch, done](const QString &cancelled) {
        if (cancelled != id || std::exchange(*done, true)) return;
        // An accepted atomic SDK transaction may finish; suppress its cancelled tool response.
        watch->stop(); watch->deleteLater();
    });
    connect(watch, &QTimer::timeout, watch, [finish] {
        finish("host_timeout", QStringLiteral("等待笔画资产超时，请读取工程确认实际结果"));
    });
    if (read) {
        connect(&source->project, &project::ProjectSession::inkSourceReady, watch,
            [source, requestId, revision, finish](quint64 eventId, quint64 eventRevision, const QString &object,
                const QByteArray &bytes, const QJsonObject &payload, const QString &message) {
                if (eventId != *requestId) return;
                if (source->project.revision() != revision || eventRevision != revision) {
                    finish("revision_conflict", QStringLiteral("工程已变化，请重新读取笔迹")); return;
                }
                QRectF bounds; qreal dpi; QString error; bool unsupported = false;
                if (payload.value("readOnly").toBool() || !canvas::InkDrawing::decodeSource(bytes, bounds, dpi, error, unsupported)) {
                    if (error.isEmpty()) error = QStringLiteral("此笔画源只读，保留当前图片显示与加工");
                    finish("read_only", message.isEmpty() ? error : message); return;
                }
                const auto link = payload.value("object").toObject().value("extensions").toObject().value("cavoInkDrawing").toObject();
                finish({}, {}, {{"asset_hash", link.value("sourceAssetHash")}, {"id", object},
                    {"revision", qint64(revision)}, {"source", QJsonDocument::fromJson(bytes).object()}});
            });
        *requestId = source->project.requestInkSource(objectId);
    } else {
        const auto stored = std::make_shared<QJsonObject>();
        connect(&source->project, &project::ProjectSession::inkStored, watch,
            [source, requestId, stored, finish](quint64 eventId, bool ok, const QString &message, const QJsonObject &payload) {
                if (eventId != *requestId) return;
                if (!ok) { finish("ink_store_failed", message); return; }
                *stored = payload;
                source->pendingSelectionId = payload.value("sceneObjectId").toString();
            });
        connect(&source->project, &project::ProjectSession::busyChanged, watch, [source, stored, finish] {
            if (stored->isEmpty() || source->project.busy() || source->project.sceneRevision() != source->project.revision()) return;
            auto content = *stored;
            content.insert("origin", "model_strokes"); content.insert("human_input", false);
            content.insert("scene_revision", qint64(source->project.sceneRevision()));
            finish({}, {}, content);
        });
        *requestId = source->project.storeInkDrawing(revision, request, sourceBytes, png);
    }
    watch->start(55000);
    if (!*requestId) finish("operation_rejected", QStringLiteral("当前工程无法读取或保存笔画"));
    return true;
}

} // namespace cavo::shell
