#pragma once
// XTPV1 预览文件：内存映射 + 头/层表 + 按层分块规划（规则与 electron/renderer/preview-source.mjs 相同）。
#include <QFile>
#include <QString>
#include <cstdint>
#include <vector>

constexpr int kRecordBytes = 12, kHeaderBytes = 64;

struct LayerInfo { float ox, oy, z; uint32_t count; uint64_t first; };
struct Chunk { int index; int firstLayer, lastLayer; uint64_t first, count; };

class PreviewFile {
public:
    bool open(const QString &path, QString *error);
    void unmap();
    const uint8_t *segments(const Chunk &chunk) const { return data_ + segmentStart + chunk.first * kRecordBytes; }
    std::vector<Chunk> planChunks(uint64_t chunkSegments) const;

    uint32_t layerCount = 0; uint64_t total = 0, segmentStart = 0; float quant = 0.01f, bounds[6] = {};
    std::vector<LayerInfo> layers;
private:
    QFile file_; const uint8_t *data_ = nullptr;
};
