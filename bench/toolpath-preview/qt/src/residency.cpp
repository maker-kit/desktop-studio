#include "residency.h"
#include <algorithm>

void Residency::ensure(const std::vector<int> &indices) {
    ++tick_;
    std::set<int> wanted(indices.begin(), indices.end()); std::vector<int> missing; uint64_t need = 0;
    for (int i : indices) { auto it = resident_.find(i); if (it != resident_.end()) it->second = tick_; else { missing.push_back(i); need += chunks_[i].count; } }
    if (residentSegments + need > budget_) {
        std::vector<std::pair<uint64_t, int>> victims;
        for (auto &[i, used] : resident_) if (!wanted.count(i)) victims.push_back({used, i});
        std::sort(victims.begin(), victims.end());
        for (auto &[used, i] : victims) {
            if (residentSegments + need <= budget_) break;
            release_(chunks_[i]); resident_.erase(i); residentSegments -= chunks_[i].count; ++stats.evictions;
        }
    }
    for (int i : missing) {
        resident_[i] = tick_; residentSegments += chunks_[i].count; ++stats.swapIns; stats.swapInSegments += chunks_[i].count; load_(chunks_[i]);
    }
}
