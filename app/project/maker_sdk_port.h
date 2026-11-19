#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <cstdint>
#include "app/project/engrave_preview.h"

namespace cavo::project {

struct PortResult {
    bool ok = false;
    QString code;
    QString message;
    QJsonObject payload;

    static PortResult success(QJsonObject payload = {})
    {
        return {true, {}, {}, std::move(payload)};
    }

    static PortResult failure(QString code, QString message)
    {
        return {false, std::move(code), std::move(message), {}};
    }
};

class MakerSdkPort {
public:
    virtual ~MakerSdkPort() = default;

    [[nodiscard]] virtual bool available() const = 0;
    [[nodiscard]] virtual QString providerName() const = 0;
    [[nodiscard]] virtual std::uint32_t abiVersion() const = 0;
    virtual QJsonObject scene3dCapabilities() { return {}; }
    virtual PortResult createProject(const QString &directory) = 0;
    virtual PortResult createNamedProject(const QString &directory, const QString &title)
    {
        Q_UNUSED(title)
        return createProject(directory);
    }
    virtual PortResult openProject(const QString &directory)
    {
        Q_UNUSED(directory)
        return PortResult::failure(QStringLiteral("unsupported"), QStringLiteral("工程目录打开不可用"));
    }
    virtual PortResult applyCommands(std::uint64_t expectedRevision, const QJsonObject &batch) = 0;
    virtual PortResult snapshot() = 0;
    virtual PortResult checkProject() = 0;
    virtual PortResult refreshProject(std::uint64_t expectedRevision,
                                      const QString &workspaceBaseToken) = 0;
    virtual PortResult saveProject(std::uint64_t expectedRevision) = 0;
    virtual PortResult checkoutProject(std::uint64_t expectedRevision) = 0;
    virtual PortResult addText(std::uint64_t expectedRevision, const QString &content,
                               const QString &fontPath, const QString &postscriptName)
    {
        Q_UNUSED(expectedRevision)
        Q_UNUSED(content)
        Q_UNUSED(fontPath)
        Q_UNUSED(postscriptName)
        return PortResult::failure(QStringLiteral("unsupported"),
                                   QStringLiteral("maker-sdk 文字能力不可用"));
    }
    virtual PortResult updateText(std::uint64_t expectedRevision, const QJsonObject &object,
                                  const QString &content)
    {
        Q_UNUSED(expectedRevision)
        Q_UNUSED(object)
        Q_UNUSED(content)
        return PortResult::failure(QStringLiteral("unsupported"), QStringLiteral("文字更新不可用"));
    }
    virtual PortResult addText(std::uint64_t revision, const QString &content, const QString &fontPath,
                               const QString &postscriptName, const QJsonObject &surface)
    {
        if (surface.isEmpty()) return addText(revision, content, fontPath, postscriptName);
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 适配器不支持表面文字"));
    }
    virtual PortResult shapeText(const QJsonObject &request)
    {
        Q_UNUSED(request)
        return PortResult::failure(QStringLiteral("unsupported"), QStringLiteral("文字排版不可用"));
    }
    virtual PortResult setCover(const QString &root, const QJsonObject &request, const QString &pngPath)
    {
        Q_UNUSED(root)
        Q_UNUSED(request)
        Q_UNUSED(pngPath)
        return PortResult::failure(QStringLiteral("unsupported"), QStringLiteral("工程封面写入不可用"));
    }
    virtual PortResult importImage(std::uint64_t expectedRevision, const QString &path,
                                   const QString &mimeType, double widthMm, double heightMm)
    {
        Q_UNUSED(expectedRevision)
        Q_UNUSED(path)
        Q_UNUSED(mimeType)
        Q_UNUSED(widthMm)
        Q_UNUSED(heightMm)
        return PortResult::failure(QStringLiteral("unsupported"),
                                   QStringLiteral("maker-sdk 图片能力不可用"));
    }
    virtual PortResult startCam(std::uint64_t revision, const QJsonObject &context) = 0;
    virtual PortResult startTraceImage(std::uint64_t revision, const QJsonObject &request)
    {
        Q_UNUSED(revision)
        Q_UNUSED(request)
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持图片描摹"));
    }
    virtual PortResult pollTraceImage() { return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持图片描摹")); }
    virtual PortResult cancelTraceImage() { return PortResult::success(); }
    virtual PortResult storeInkDrawing(std::uint64_t revision, const QJsonObject &request,
                                       const QByteArray &source, const QByteArray &png)
    {
        Q_UNUSED(revision)
        Q_UNUSED(request)
        Q_UNUSED(source)
        Q_UNUSED(png)
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持可编辑手绘资产"));
    }
    virtual PortResult readInkSource(std::uint64_t revision, const QString &id, QByteArray &source)
    {
        Q_UNUSED(revision)
        Q_UNUSED(id)
        source.clear();
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持笔迹源读取"));
    }
    virtual PortResult importImage(std::uint64_t revision, const QString &path, const QString &mime,
                                   double width, double height, const QJsonObject &surface)
    {
        if (surface.isEmpty()) return importImage(revision, path, mime, width, height);
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 适配器不支持表面图片"));
    }
    virtual PortResult importGltf(std::uint64_t revision, const QString &path,
                                  const QString &mode = QStringLiteral("strict"))
    {
        Q_UNUSED(revision)
        Q_UNUSED(path)
        Q_UNUSED(mode)
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持 GLB/glTF 导入"));
    }
    virtual PortResult generateFurniture(std::uint64_t revision, const QJsonObject &params)
    {
        Q_UNUSED(revision)
        Q_UNUSED(params)
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持家具参数生成"));
    }
    virtual PortResult generateFurnitureDesign(std::uint64_t revision, const QJsonObject &design)
    {
        Q_UNUSED(revision)
        Q_UNUSED(design)
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持结构化板式设计"));
    }
    virtual PortResult readAsset(std::uint64_t revision, const QString &hash, QByteArray &data)
    {
        Q_UNUSED(revision)
        Q_UNUSED(hash)
        data.clear();
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持三维资产读取"));
    }
    virtual PortResult pollCam() = 0;
    virtual PortResult cancelCam() = 0;
    virtual PortResult startEngravePoints(std::uint64_t revision, const QJsonObject &context)
    {
        Q_UNUSED(revision)
        Q_UNUSED(context)
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持点集预览"));
    }
    virtual PortResult pollEngravePoints(EngravePreviewPtr &preview)
    {
        preview.reset();
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持点集预览"));
    }
    virtual PortResult cancelEngravePoints() { return PortResult::success(); }
    virtual PortResult startSampleMeshPoints(std::uint64_t revision, const QJsonObject &request)
    {
        Q_UNUSED(revision)
        Q_UNUSED(request)
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持模型表面采样"));
    }
    virtual PortResult pollSampleMeshPoints()
    {
        return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持模型表面采样"));
    }
    virtual PortResult cancelSampleMeshPoints() { return PortResult::success(); }
    virtual PortResult startExportArchive(const QString &destination) = 0;
    virtual PortResult startImportArchive(const QString &archive, const QString &root) = 0;
    virtual PortResult pollArchive() = 0;
    virtual PortResult cancelArchive() = 0;
};

class UnavailableMakerSdkPort final : public MakerSdkPort {
public:
    [[nodiscard]] bool available() const override { return false; }
    [[nodiscard]] QString providerName() const override { return QStringLiteral("maker-sdk 未连接"); }
    [[nodiscard]] std::uint32_t abiVersion() const override { return 0; }

    PortResult createProject(const QString &) override { return unavailable(); }
    PortResult applyCommands(std::uint64_t, const QJsonObject &) override { return unavailable(); }
    PortResult snapshot() override { return unavailable(); }
    PortResult checkProject() override { return unavailable(); }
    PortResult refreshProject(std::uint64_t, const QString &) override { return unavailable(); }
    PortResult saveProject(std::uint64_t) override { return unavailable(); }
    PortResult checkoutProject(std::uint64_t) override { return unavailable(); }
    PortResult startCam(std::uint64_t, const QJsonObject &) override { return unavailable(); }
    PortResult pollCam() override { return unavailable(); }
    PortResult cancelCam() override { return unavailable(); }
    PortResult startExportArchive(const QString &) override { return unavailable(); }
    PortResult startImportArchive(const QString &, const QString &) override { return unavailable(); }
    PortResult pollArchive() override { return unavailable(); }
    PortResult cancelArchive() override { return unavailable(); }

private:
    static PortResult unavailable()
    {
        return PortResult::failure(QStringLiteral("sdk_unavailable"),
                                   QStringLiteral("maker-sdk 运行库尚未连接，未执行工程操作"));
    }
};

} // namespace cavo::project
