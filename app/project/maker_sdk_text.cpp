#include "app/project/maker_sdk_adapter.h"
#include "app/project/surface_binding.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>

namespace cavo::project {

PortResult MakerSdkAdapter::shapeText(const QJsonObject &request)
{
    return shapeTextObject(request);
}

PortResult MakerSdkAdapter::shapeTextObject(const QJsonObject &request)
{
    if (!m_project || m_task)
        return PortResult::failure(QStringLiteral("busy"), QStringLiteral("工程未就绪或有任务正在执行"));
    const auto requestBytes = QJsonDocument(request).toJson(QJsonDocument::Compact);
    const auto status = m_startShapeText(m_project, bytes(requestBytes), &m_task);
    if (status != MAKER_STATUS_OK)
        return failure(status);
    m_taskKind = TaskKind::Json;
    auto shaped = runJsonTask();
    if (shaped.ok && shaped.payload.value(QStringLiteral("stale")).toBool())
        return PortResult::failure(QStringLiteral("revision_conflict"), QStringLiteral("文字生成期间工程已变化"));
    return shaped;
}

PortResult MakerSdkAdapter::addText(std::uint64_t expectedRevision, const QString &content,
                                    const QString &fontPath, const QString &postscriptName)
{
    return addText(expectedRevision, content, fontPath, postscriptName, {});
}

PortResult MakerSdkAdapter::addText(std::uint64_t expectedRevision, const QString &content,
                                    const QString &fontPath, const QString &postscriptName, const QJsonObject &surface)
{
    if (content.trimmed().isEmpty() || postscriptName.trimmed().isEmpty())
        return PortResult::failure(QStringLiteral("invalid_argument"),
                                   QStringLiteral("文字内容与字体名称不能为空"));
    auto font = importAsset(expectedRevision, fontPath, QStringLiteral("font/ttf"),
                            QStringLiteral("font"));
    if (!font.ok)
        return font;
    const auto revision = static_cast<std::uint64_t>(
        font.payload.value(QStringLiteral("revision")).toInteger(expectedRevision));
    const auto assetHash = font.payload.value(QStringLiteral("assetHash")).toString();
    if (assetHash.isEmpty())
        return PortResult::failure(QStringLiteral("invalid_result"),
                                   QStringLiteral("maker-sdk 字体导入未返回资产摘要"));

    const QJsonObject request{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("sourceRevision"), static_cast<qint64>(revision)},
        {QStringLiteral("content"), content},
        {QStringLiteral("fontRef"), QJsonObject{{QStringLiteral("assetHash"), assetHash},
                                                 {QStringLiteral("postscriptName"), postscriptName},
                                                 {QStringLiteral("faceIndex"), 0}}},
        {QStringLiteral("sizeMm"), 12.0},
        {QStringLiteral("lineHeight"), 1.2},
        {QStringLiteral("letterSpacingMm"), 0.2},
        {QStringLiteral("alignment"), QStringLiteral("start")},
        {QStringLiteral("direction"), QStringLiteral("auto")},
        {QStringLiteral("language"), QStringLiteral("zh-CN")},
        {QStringLiteral("fillRule"), QStringLiteral("nonzero")}};
    auto shaped = shapeTextObject(request);
    if (!shaped.ok)
        return rollbackAsset(font, shaped);
    auto object = shaped.payload.value(QStringLiteral("text")).toObject();
    if (object.value(QStringLiteral("kind")).toString() != QStringLiteral("text"))
        return rollbackAsset(font, PortResult::failure(QStringLiteral("invalid_result"),
                                   QStringLiteral("maker-sdk 未返回有效文字对象")));
    const auto objectId = QStringLiteral("text-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    object.insert(QStringLiteral("id"), objectId);
    object.insert(QStringLiteral("layerId"), QStringLiteral("layer-default"));
    object.insert(QStringLiteral("name"), content.left(32));
    object.insert(QStringLiteral("transform"), QJsonArray{1.0, 0.0, 0.0, 1.0, 48.0, 56.0});
    if (!surface.isEmpty()) {
        const auto bounds = surface.value("binding").toObject().value("boundsMm").toObject();
        const auto low = bounds.value("min").toArray(), high = bounds.value("max").toArray();
        if (low.size() == 2 && high.size() == 2)
            object.insert("transform", QJsonArray{1,0,0,1,
                (low[0].toDouble()+high[0].toDouble()-shaped.payload.value("advanceXMm").toDouble())/2,
                (low[1].toDouble()+high[1].toDouble())/2});
    }
    object.insert(QStringLiteral("output"), true);
    object.insert(QStringLiteral("laser"),
                  QJsonObject{{QStringLiteral("mode"), QStringLiteral("engraveFill")},
                              {QStringLiteral("powerPercent"), 18.0},
                              {QStringLiteral("feedMmMin"), 1200.0},
                              {QStringLiteral("repeat"), 1},
                              {QStringLiteral("airAssist"), false},
                              {QStringLiteral("lineIntervalMm"), 0.2}});
    object.insert(QStringLiteral("extensions"), QJsonObject{});
    auto applied = applyAssetObject(font, {{"edits", objectCreationEdits(object, surface)}});
    if (applied.ok)
        applied.payload.insert(QStringLiteral("sceneObjectId"), objectId);
    return applied;
}

PortResult MakerSdkAdapter::updateText(std::uint64_t expectedRevision, const QJsonObject &original,
                                       const QString &content)
{
    if (content.trimmed().isEmpty() || original.value(QStringLiteral("kind")).toString() != QStringLiteral("text"))
        return PortResult::failure(QStringLiteral("invalid_argument"), QStringLiteral("需要非空文字对象"));
    QJsonObject request{{QStringLiteral("schemaVersion"), 1},
                        {QStringLiteral("sourceRevision"), static_cast<qint64>(expectedRevision)},
                        {QStringLiteral("content"), content}};
    for (const auto &key : {"fontRef", "sizeMm", "lineHeight", "letterSpacingMm", "alignment",
                            "direction", "language", "fillRule"})
        if (original.contains(QLatin1String(key)))
            request.insert(QLatin1String(key), original.value(QLatin1String(key)));
    auto shaped = shapeTextObject(request);
    if (!shaped.ok)
        return shaped;
    auto object = shaped.payload.value(QStringLiteral("text")).toObject();
    if (object.value(QStringLiteral("kind")).toString() != QStringLiteral("text"))
        return PortResult::failure(QStringLiteral("invalid_result"), QStringLiteral("未返回有效文字轮廓"));
    QJsonArray edits{
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("replaceText")},
                    {QStringLiteral("id"), original.value(QStringLiteral("id"))},
                    {QStringLiteral("text"), object}}};
    // Shape and placement update atomically through the existing SDK commands;
    // replaceText itself preserves the object's surface binding and metadata.
    if (original.contains("transform")) edits.append(QJsonObject{{"kind", "setObjectTransform"},
        {"id", original.value("id")}, {"transform", original.value("transform")}});
    return applyCommands(expectedRevision, {{"edits", edits}});
}

} // namespace cavo::project
