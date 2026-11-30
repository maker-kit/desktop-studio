#pragma once
// 分块常驻：预算以线段数计，LRU 驱逐。规则与 electron/renderer/residency.mjs 相同。
#include "preview_file.h"
#include <functional>
#include <map>
#include <set>

struct SwapStats { uint64_t swapIns = 0, swapInSegments = 0, evictions = 0; };

class Residency {
public:
    using Hook = std::function<void(const Chunk &)>;
    Residency(const std::vector<Chunk> &chunks, uint64_t budgetSegments, Hook load, Hook release)
        : chunks_(chunks), budget_(budgetSegments), load_(std::move(load)), release_(std::move(release)) {}
    bool has(int i) const { return resident_.count(i) > 0; }
    void ensure(const std::vector<int> &indices);
    uint64_t residentSegments = 0; SwapStats stats;
private:
    const std::vector<Chunk> &chunks_; uint64_t budget_; Hook load_, release_;
    std::map<int, uint64_t> resident_; uint64_t tick_ = 0;
};
