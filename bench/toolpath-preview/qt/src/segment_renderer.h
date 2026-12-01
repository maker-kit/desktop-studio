#pragma once
// QRhi 渲染器：从内存映射的文件上传分块，供离屏基准和手动预览共用。
#include "preview_file.h"
#include "residency.h"
#include <QMatrix4x4>
#include <QString>
#include <memory>
#include <rhi/qrhi.h>

class QWindow;

struct FrameTime { double submitMs = 0, doneMs = 0; bool rendered = false; };
struct UploadCounters { uint64_t bytes = 0, calls = 0; };

class SegmentRenderer {
public:
    static constexpr int kWidth = 1600, kHeight = 1000;
    ~SegmentRenderer();
    bool init(QString *error, QWindow *window = nullptr);
    /** budgetFraction<=0 表示不限预算。 */
    bool open(const QString &path, uint64_t chunkSegments, double budgetFraction, QString *error);
    void close();

    std::vector<int> chunksFor(int layerMin, int layerMax) const;
    void setRange(int layerMin, int layerMax);
    void setProgress(float count) { progress_ = count; }
    void setMode(float mode) { mode_ = mode; }
    void setYaw(float yaw) { yaw_ = yaw; }
    FrameTime frame();
    /** 非背景像素占比，用于确认两端画出了相近的东西（数值检查，不是截图）。 */
    double coverage();
    void flushUploads();

    PreviewFile preview; std::vector<Chunk> chunks; std::unique_ptr<Residency> residency;
    UploadCounters uploads; uint64_t gpuBytes = 0; int drawCalls = 0;
    QString backend() const { return rhi_ ? QString::fromUtf8(rhi_->backendName()) : QString(); }
    QString device() const { return rhi_ ? QString::fromUtf8(rhi_->driverInfo().deviceName) : QString(); }
    double pipelineCreationMs() const { return rhi_ ? rhi_->statistics().totalPipelineCreationTime : 0; }
private:
    struct GpuChunk { std::unique_ptr<QRhiBuffer> buffer; bool visible = true; };
    QRhiResourceUpdateBatch *batch();
    void uploadChunk(const Chunk &chunk); void releaseChunk(const Chunk &chunk);
    void updateFrameUniforms(QRhiResourceUpdateBatch *u);

    std::unique_ptr<QRhi> rhi_;
    std::unique_ptr<QRhiTexture> color_, layerTex_; std::unique_ptr<QRhiRenderBuffer> msaa_, depth_;
    std::unique_ptr<QRhiTextureRenderTarget> target_; std::unique_ptr<QRhiRenderPassDescriptor> pass_;
    std::unique_ptr<QRhiSwapChain> swap_;
    std::unique_ptr<QRhiBuffer> corners_, indices_, frameUbo_, chunkUbo_; std::unique_ptr<QRhiSampler> sampler_;
    std::unique_ptr<QRhiShaderResourceBindings> srb_; std::unique_ptr<QRhiGraphicsPipeline> pipeline_;
    std::map<int, GpuChunk> gpu_; QRhiResourceUpdateBatch *pending_ = nullptr; uint32_t chunkStride_ = 256, pendingBytes_ = 0;
    int layerMin_ = 0, layerMax_ = 0; float progress_ = 0, mode_ = 0, yaw_ = -0.8f, pitch_ = 0.7f;
    QMatrix4x4 clipCorr_;
    bool layerTexUploaded_ = false;
};
