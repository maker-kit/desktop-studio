#include "segment_renderer.h"
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QtMath>
#include <cstdlib>
#include <rhi/qrhi_platform.h>

static QShader loadShader(const QString &name) {
    QFile f(name); return f.open(QIODevice::ReadOnly) ? QShader::fromSerialized(f.readAll()) : QShader();
}
static double nowMs() { static QElapsedTimer t = [] { QElapsedTimer x; x.start(); return x; }(); return t.nsecsElapsed() / 1e6; }

SegmentRenderer::~SegmentRenderer() { close(); }

bool SegmentRenderer::init(QString *error, QWindow *window) {
    QRhiMetalInitParams params;
    rhi_.reset(QRhi::create(QRhi::Metal, &params, {}, nullptr));
    if (!rhi_) { *error = "QRhi Metal unavailable"; return false; }
    if (window) {
        swap_.reset(rhi_->newSwapChain());
        swap_->setWindow(window);
        swap_->setSampleCount(4);
        depth_.reset(rhi_->newRenderBuffer(QRhiRenderBuffer::DepthStencil, QSize(), 4, QRhiRenderBuffer::UsedWithSwapChainOnly));
        swap_->setDepthStencil(depth_.get());
        pass_.reset(swap_->newCompatibleRenderPassDescriptor());
        swap_->setRenderPassDescriptor(pass_.get());
        if (!swap_->createOrResize()) { *error = "QRhi Metal swap chain unavailable"; return false; }
    } else {
        const QSize size(kWidth, kHeight);
        color_.reset(rhi_->newTexture(QRhiTexture::RGBA8, size, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource)); color_->create();
        msaa_.reset(rhi_->newRenderBuffer(QRhiRenderBuffer::Color, size, 4)); msaa_->create();
        depth_.reset(rhi_->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size, 4)); depth_->create();
        QRhiColorAttachment attachment(msaa_.get()); attachment.setResolveTexture(color_.get());
        QRhiTextureRenderTargetDescription description(attachment); description.setDepthStencilBuffer(depth_.get());
        target_.reset(rhi_->newTextureRenderTarget(description)); pass_.reset(target_->newCompatibleRenderPassDescriptor()); target_->setRenderPassDescriptor(pass_.get()); target_->create();
    }

    static const float corners[] = {0, -1, 0, 0, 1, 0, 1, -1, 0, 1, 1, 0};
    static const quint16 index[] = {0, 1, 2, 2, 1, 3};
    corners_.reset(rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, sizeof corners)); corners_->create();
    indices_.reset(rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer, sizeof index)); indices_->create();
    batch()->uploadStaticBuffer(corners_.get(), corners); batch()->uploadStaticBuffer(indices_.get(), index);
    frameUbo_.reset(rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 160)); frameUbo_->create();
    chunkStride_ = rhi_->ubufAligned(16);
    clipCorr_ = rhi_->clipSpaceCorrMatrix();
    return true;
}

QRhiResourceUpdateBatch *SegmentRenderer::batch() { if (!pending_) pending_ = rhi_->nextResourceUpdateBatch(); return pending_; }

bool SegmentRenderer::open(const QString &path, uint64_t chunkSegments, double budgetFraction, QString *error) {
    if (!preview.open(path, error)) return false;
    chunks = preview.planChunks(chunkSegments);
    const int rows = (preview.layerCount + 1023) / 1024;
    layerTex_.reset(rhi_->newTexture(QRhiTexture::RGBA32F, QSize(1024, rows))); layerTex_->create();
    QByteArray table(1024 * rows * 16, 0); auto *f = reinterpret_cast<float *>(table.data());
    for (uint32_t i = 0; i < preview.layerCount; ++i) { f[i * 4] = preview.layers[i].ox; f[i * 4 + 1] = preview.layers[i].oy; f[i * 4 + 2] = preview.layers[i].z; }
    QRhiTextureSubresourceUploadDescription sub(table.constData(), table.size()); sub.setSourceSize(QSize(1024, rows));
    batch()->uploadTexture(layerTex_.get(), QRhiTextureUploadDescription(QRhiTextureUploadEntry(0, 0, sub)));
    sampler_.reset(rhi_->newSampler(QRhiSampler::Nearest, QRhiSampler::Nearest, QRhiSampler::None, QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge)); sampler_->create();
    chunkUbo_.reset(rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, chunkStride_ * chunks.size())); chunkUbo_->create();
    for (const Chunk &c : chunks) { float base[4] = {float(c.first), 0, 0, 0}; batch()->updateDynamicBuffer(chunkUbo_.get(), c.index * chunkStride_, 16, base); }

    srb_.reset(rhi_->newShaderResourceBindings());
    srb_->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, frameUbo_.get()),
        QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(1, QRhiShaderResourceBinding::VertexStage, chunkUbo_.get(), 16),
        QRhiShaderResourceBinding::sampledTexture(2, QRhiShaderResourceBinding::VertexStage, layerTex_.get(), sampler_.get()) });
    srb_->create();
    pipeline_.reset(rhi_->newGraphicsPipeline());
    pipeline_->setShaderStages({{QRhiShaderStage::Vertex, loadShader(":/segment.vert.qsb")}, {QRhiShaderStage::Fragment, loadShader(":/segment.frag.qsb")}});
    QRhiVertexInputLayout layout;
    layout.setBindings({QRhiVertexInputBinding(12), QRhiVertexInputBinding(12, QRhiVertexInputBinding::PerInstance)});
    layout.setAttributes({QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float3, 0), QRhiVertexInputAttribute(1, 1, QRhiVertexInputAttribute::UInt3, 0)});
    pipeline_->setVertexInputLayout(layout); pipeline_->setShaderResourceBindings(srb_.get()); pipeline_->setRenderPassDescriptor(pass_.get());
    pipeline_->setSampleCount(4); pipeline_->setDepthTest(true); pipeline_->setDepthWrite(true); pipeline_->setCullMode(QRhiGraphicsPipeline::None);
    if (!pipeline_->create()) { *error = "pipeline create failed"; return false; }
    layerMin_ = 0; layerMax_ = preview.layerCount - 1; progress_ = float(preview.total);
    const uint64_t budget = budgetFraction > 0 ? uint64_t(preview.total * budgetFraction) : UINT64_MAX;
    residency = std::make_unique<Residency>(chunks, budget, [this](const Chunk &c) { uploadChunk(c); }, [this](const Chunk &c) { releaseChunk(c); });
    return true;
}

void SegmentRenderer::uploadChunk(const Chunk &chunk) {
    const quint32 size = quint32(chunk.count * kRecordBytes);
    GpuChunk g; g.buffer.reset(rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, size)); g.buffer->create();
    batch()->uploadStaticBuffer(g.buffer.get(), 0, size, preview.segments(chunk));
    uploads.bytes += size; ++uploads.calls; gpuBytes += size; pendingBytes_ += size;
    gpu_[chunk.index] = std::move(g);
    if (pendingBytes_ >= (32u << 20)) flushUploads(); // 与 Electron 的 queue.writeBuffer 一样不让待上传数据无限堆积
}
void SegmentRenderer::releaseChunk(const Chunk &chunk) { gpuBytes -= chunk.count * kRecordBytes; gpu_.erase(chunk.index); }

void SegmentRenderer::flushUploads() {
    if (!pending_) return;
    QRhiCommandBuffer *cb = nullptr; rhi_->beginOffscreenFrame(&cb); cb->resourceUpdate(pending_); pending_ = nullptr; rhi_->endOffscreenFrame(); pendingBytes_ = 0;
}
void SegmentRenderer::close() {
    if (!rhi_) return;
    flushUploads(); gpu_.clear(); pipeline_.reset(); srb_.reset(); chunkUbo_.reset(); sampler_.reset(); layerTex_.reset(); residency.reset(); chunks.clear(); gpuBytes = 0;
    preview.unmap();
}

std::vector<int> SegmentRenderer::chunksFor(int lo, int hi) const {
    std::vector<int> r; for (const Chunk &c : chunks) if (c.lastLayer >= lo && c.firstLayer <= hi) r.push_back(c.index); return r;
}
void SegmentRenderer::setRange(int lo, int hi) {
    layerMin_ = lo; layerMax_ = hi;
    for (auto &[i, g] : gpu_) g.visible = chunks[i].lastLayer >= lo && chunks[i].firstLayer <= hi;
}

void SegmentRenderer::updateFrameUniforms(QRhiResourceUpdateBatch *u) {
    const float x0 = preview.bounds[0], y0 = preview.bounds[1], z0 = preview.bounds[2], x1 = preview.bounds[3], y1 = preview.bounds[4], z1 = preview.bounds[5];
    const QVector3D center((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2); const float radius = QVector3D(x1 - x0, y1 - y0, z1 - z0).length() / 2, d = radius * 2.6f;
    const QVector3D eye = center + QVector3D(d * cosf(pitch_) * cosf(yaw_), d * cosf(pitch_) * sinf(yaw_), d * sinf(pitch_));
    QMatrix4x4 view; view.lookAt(eye, center, QVector3D(0, 0, 1));
    const QSize size = swap_ ? swap_->currentPixelSize() : QSize(kWidth, kHeight);
    QMatrix4x4 proj; proj.perspective(40.0f, float(size.width()) / size.height(), d * 0.05f, d * 3.0f); proj = clipCorr_ * proj;
    const float range[4] = {float(layerMin_), float(layerMax_), progress_, mode_}, info[4] = {preview.quant, float(preview.layerCount), 0, 0};
    u->updateDynamicBuffer(frameUbo_.get(), 0, 64, view.constData()); u->updateDynamicBuffer(frameUbo_.get(), 64, 64, proj.constData());
    u->updateDynamicBuffer(frameUbo_.get(), 128, 16, range); u->updateDynamicBuffer(frameUbo_.get(), 144, 16, info);
}

FrameTime SegmentRenderer::frame() {
    const double start = nowMs();
    QRhiCommandBuffer *cb = nullptr;
    QRhiRenderTarget *target = target_.get();
    QSize size(kWidth, kHeight);
    if (swap_) {
        const QSize surface = swap_->surfacePixelSize();
        if (surface.isEmpty()) return {};
        if (swap_->currentPixelSize() != surface && !swap_->createOrResize()) return {};
        auto begun = rhi_->beginFrame(swap_.get());
        if (begun == QRhi::FrameOpSwapChainOutOfDate && swap_->createOrResize()) begun = rhi_->beginFrame(swap_.get());
        if (begun != QRhi::FrameOpSuccess) return {};
        size = swap_->currentPixelSize();
        cb = swap_->currentFrameCommandBuffer();
        target = swap_->currentFrameRenderTarget();
    } else if (rhi_->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess) {
        return {};
    }
    QRhiResourceUpdateBatch *u = batch(); pending_ = nullptr; updateFrameUniforms(u); pendingBytes_ = 0;
    cb->beginPass(target, QColor::fromRgb(0x1c, 0x1f, 0x26), {1.0f, 0}, u);
    cb->setViewport({0, 0, float(size.width()), float(size.height())}); cb->setGraphicsPipeline(pipeline_.get());
    drawCalls = 0;
    for (auto &[i, g] : gpu_) {
        if (!g.visible) continue;
        const QRhiCommandBuffer::DynamicOffset offset(1, i * chunkStride_);
        cb->setShaderResources(srb_.get(), 1, &offset);
        const QRhiCommandBuffer::VertexInput inputs[] = {{corners_.get(), 0}, {g.buffer.get(), 0}};
        cb->setVertexInput(0, 2, inputs, indices_.get(), 0, QRhiCommandBuffer::IndexUInt16);
        cb->drawIndexed(6, quint32(chunks[i].count)); ++drawCalls;
    }
    cb->endPass();
    const double submitted = nowMs();
    // 离屏 endOffscreenFrame 同步等 GPU。窗口 endFrame 只用于提交显示。
    const auto result = swap_ ? rhi_->endFrame(swap_.get()) : rhi_->endOffscreenFrame();
    return {submitted - start, nowMs() - start, result == QRhi::FrameOpSuccess};
}

double SegmentRenderer::coverage() {
    QRhiCommandBuffer *cb = nullptr; rhi_->beginOffscreenFrame(&cb);
    QRhiReadbackResult result; QRhiResourceUpdateBatch *u = rhi_->nextResourceUpdateBatch(); u->readBackTexture(QRhiReadbackDescription(color_.get()), &result);
    cb->resourceUpdate(u); rhi_->endOffscreenFrame();
    const auto *p = reinterpret_cast<const uint8_t *>(result.data.constData()); uint64_t hit = 0; const uint64_t n = uint64_t(kWidth) * kHeight;
    for (uint64_t k = 0; k < n; ++k) { const uint8_t *px = p + k * 4; if (std::abs(int(px[0]) - 0x1c) > 3 || std::abs(int(px[1]) - 0x1f) > 3 || std::abs(int(px[2]) - 0x26) > 3) ++hit; }
    return double(hit) / n;
}
