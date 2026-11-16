#include "app/project/maker_sdk_adapter.h"

#include <QUuid>
#include <QtMath>

namespace cavo::project {
namespace {
const QString sourceMime = QStringLiteral("application/vnd.maker-desktop.ink+json;version=1");
const QJsonObject renderer{{"id", "maker-desktop-ink"}, {"version", "1"}};

QJsonObject findObject(const QJsonObject &snapshot, const QString &id)
{
    for (const auto &value : snapshot.value("scene").toObject().value("objects").toArray())
        if (value.toObject().value("id") == id) return value.toObject();
    return {};
}

bool editableLink(const QJsonObject &object)
{
    const auto link = object.value("extensions").toObject().value("cavoInkDrawing").toObject();
    return object.value("kind") == "image" && link.value("schemaVersion") == 1
        && link.value("sourceMime") == sourceMime && link.value("renderer") == renderer;
}

QJsonObject imageContent(const QJsonObject &object)
{
    return {{"assetHash", object.value("assetHash")}, {"widthMm", object.value("widthMm")},
        {"heightMm", object.value("heightMm")}, {"adjustments", object.value("adjustments")}};
}

QJsonObject replacement(const QString &id, const QJsonValue &expected, const QJsonObject &link, const QJsonObject &image)
{
    return {{"kind", "replaceInkDrawing"}, {"id", id}, {"expectedSourceAssetHash", expected},
        {"source", QJsonObject{{"assetHash", link.value("sourceAssetHash")}, {"mime", link.value("sourceMime")}}},
        {"derivedImage", image}, {"renderer", link.value("renderer")}};
}
} // namespace

PortResult MakerSdkAdapter::readInkSource(std::uint64_t revision, const QString &id, QByteArray &source)
{
    source.clear();
    const auto current = snapshot();
    if (!current.ok) return current;
    if (current.payload.value("revision").toInteger(-1) != qint64(revision))
        return PortResult::failure("revision_conflict", QStringLiteral("工程已变化，请重新读取笔迹"));
    const auto object = findObject(current.payload, id);
    if (object.value("extensions").toObject().value("cavoInkDrawing").isUndefined())
        return PortResult::failure("not_found", QStringLiteral("此图片没有笔迹源关联"));
    QJsonObject payload{{"object", object}, {"readOnly", !editableLink(object)}};
    if (!editableLink(object)) return PortResult::success(payload);
    const auto hash = object.value("extensions").toObject().value("cavoInkDrawing").toObject().value("sourceAssetHash").toString();
    const auto read = readAsset(revision, hash, source);
    if (!read.ok) return read;
    if (source.size() > 64LL * 1024 * 1024) {
        source.clear();
        payload.insert("readOnly", true);
    }
    return PortResult::success(payload);
}

PortResult MakerSdkAdapter::storeInkDrawing(std::uint64_t revision, const QJsonObject &request,
                                           const QByteArray &source, const QByteArray &png)
{
    const auto cap = m_capabilities.value("image").toObject().value("inkDrawing").toObject();
    if (!m_project || m_task || !supportsCheckpoint("importAsset") || cap.value("schemaVersion") != 1
        || cap.value("edit") != "replaceInkDrawing" || cap.value("sourceMime") != sourceMime)
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持可撤销的手绘源资产"));
    const auto before = snapshot();
    if (!before.ok) return before;
    if (before.payload.value("revision").toInteger(-1) != qint64(revision))
        return PortResult::failure("revision_conflict", QStringLiteral("工程已变化，请重新读取笔迹"));
    const auto width = request.value("widthMm").toDouble(qQNaN()), height = request.value("heightMm").toDouble(qQNaN());
    if (!qIsFinite(width) || !qIsFinite(height) || width <= 0 || height <= 0
        || source.isEmpty() || source.size() > 64LL * 1024 * 1024 || png.isEmpty())
        return PortResult::failure("invalid_argument", QStringLiteral("笔迹源、图片或毫米尺寸无效"));
    auto id = request.value("id").toString();
    const bool creating = id.isEmpty();
    QJsonObject previous;
    if (!creating) {
        previous = findObject(before.payload, id);
        if (!editableLink(previous)) return PortResult::failure("read_only", QStringLiteral("此笔迹源版本只读，保留当前图片"));
        const auto oldLink = previous.value("extensions").toObject().value("cavoInkDrawing").toObject();
        if (oldLink.value("sourceAssetHash") != request.value("expectedSourceAssetHash"))
            return PortResult::failure("revision_conflict", QStringLiteral("笔迹源已变化，请重新读取"));
    } else id = "ink-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QList<PortResult> assets;
    const auto importedSource = importAssetBytes(revision, source, "drawing.ink.json", sourceMime, "inkSource");
    if (!importedSource.ok) return importedSource;
    if (importedSource.payload.value("undoCheckpoint").toBool()) assets.append(importedSource);
    revision = importedSource.payload.value("revision").toInteger();
    const auto importedPng = importAssetBytes(revision, png, "drawing.png", "image/png", "inkDerivedImage");
    if (!importedPng.ok) return rollbackAssets(assets, importedPng);
    if (importedPng.payload.value("undoCheckpoint").toBool()) assets.append(importedPng);
    revision = importedPng.payload.value("revision").toInteger();
    const QJsonObject link{{"schemaVersion", 1}, {"sourceAssetHash", importedSource.payload.value("assetHash")},
        {"sourceMime", sourceMime}, {"derivedImageAssetHash", importedPng.payload.value("assetHash")}, {"renderer", renderer}};
    QJsonObject image{{"assetHash", importedPng.payload.value("assetHash")}, {"widthMm", width}, {"heightMm", height},
        {"adjustments", creating ? QJsonObject{{"cropNormalized", QJsonValue::Null}, {"brightness", 0}, {"contrast", 0},
            {"gamma", 1}, {"grayscale", false}, {"invert", false}} : previous.value("adjustments").toObject()}};
    QJsonArray edits;
    if (!creating && image == imageContent(previous)
        && link == previous.value("extensions").toObject().value("cavoInkDrawing"))
        return PortResult::success({{"revision", qint64(revision)}, {"historyRecorded", false},
            {"sceneObjectId", id}, {"sourceAssetHash", link.value("sourceAssetHash")}});
    if (creating) {
        auto object = image;
        object.insert("id", id); object.insert("kind", "image"); object.insert("layerId", "layer-default");
        object.insert("name", request.value("name").toString(QStringLiteral("手绘作品"))); object.insert("output", true);
        object.insert("transform", QJsonArray{1,0,0,1,request.value("xMm").toDouble(),request.value("yMm").toDouble()});
        object.insert("laser", QJsonObject{{"mode", "raster"}, {"powerPercent", 22}, {"feedMmMin", 1000},
            {"repeat", 1}, {"airAssist", false}, {"lineIntervalMm", .2}});
        object.insert("extensions", QJsonObject{{"cavoInkDrawing", link}});
        edits.append(QJsonObject{{"kind", "addObject"}, {"object", object}});
    } else edits.append(replacement(id, request.value("expectedSourceAssetHash"), link, image));
    auto result = applyCommands(revision, {{"edits", edits}});
    if (!result.ok) return rollbackAssets(assets, result);
    auto &history = m_undo.last();
    for (const auto &asset : assets) history.assetCheckpointIds.append(asset.payload.value("checkpointId").toString());
    if (!creating) {
        history.forwardEdits = edits;
        history.reverseEdits = {replacement(id, link.value("sourceAssetHash"),
            previous.value("extensions").toObject().value("cavoInkDrawing").toObject(), imageContent(previous))};
    }
    result.payload.insert("sceneObjectId", id);
    result.payload.insert("sourceAssetHash", link.value("sourceAssetHash"));
    return result;
}

} // namespace cavo::project
