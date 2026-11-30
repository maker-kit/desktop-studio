#include "preview_file.h"
#include <cstring>

bool PreviewFile::open(const QString &path, QString *error) {
    file_.setFileName(path);
    if (!file_.open(QIODevice::ReadOnly)) { *error = file_.errorString(); return false; }
    data_ = file_.map(0, file_.size());
    if (!data_ || std::memcmp(data_, "XTPV", 4) != 0) { *error = "map/magic failed"; return false; }
    std::memcpy(&layerCount, data_ + 8, 4); std::memcpy(&total, data_ + 16, 8); std::memcpy(&quant, data_ + 24, 4); std::memcpy(bounds, data_ + 32, 24);
    segmentStart = kHeaderBytes + 16ull * layerCount; layers.resize(layerCount);
    uint64_t first = 0;
    for (uint32_t i = 0; i < layerCount; ++i) {
        const uint8_t *e = data_ + kHeaderBytes + 16ull * i; LayerInfo &l = layers[i];
        std::memcpy(&l.ox, e, 4); std::memcpy(&l.oy, e + 4, 4); std::memcpy(&l.z, e + 8, 4); std::memcpy(&l.count, e + 12, 4);
        l.first = first; first += l.count;
    }
    return true;
}
void PreviewFile::unmap() { if (data_) { file_.unmap(const_cast<uchar *>(data_)); data_ = nullptr; } }

std::vector<Chunk> PreviewFile::planChunks(uint64_t chunkSegments) const {
    std::vector<Chunk> chunks; Chunk *current = nullptr;
    for (uint32_t l = 0; l < layerCount; ++l) {
        if (!current || current->count + layers[l].count > chunkSegments) {
            chunks.push_back({int(chunks.size()), int(l), int(l), layers[l].first, 0}); current = &chunks.back();
        }
        current->lastLayer = int(l); current->count += layers[l].count;
    }
    return chunks;
}
