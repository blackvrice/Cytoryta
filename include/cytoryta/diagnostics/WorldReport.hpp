#pragma once
// World 통계 Markdown 보고서 포매터 (Diagnostics 모듈, v0.4.0).

#include <iomanip>
#include <sstream>
#include <string>

#include <cytoryta/world/WorldStatistics.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

/// WorldStatistics를 사람이 읽기 쉬운 Markdown 요약 보고서로 변환한다.
[[nodiscard]] inline std::string formatWorldStatisticsMarkdown(const WorldStatistics& stats) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1);
    oss << "## Cytoryta World Report (Tick " << stats.tick << ")\n\n";
    oss << "- **Alive Entities**: " << stats.aliveEntities
        << " (slots: " << stats.entitySlots << ", free: " << stats.freeSlots << ")\n";
    oss << "- **Components**: " << stats.components
        << " across " << stats.componentPools << " pools\n";
    oss << "- **Memory Used / Allocated**: " << stats.componentUsedBytes
        << " / " << stats.componentMemoryBytes << " bytes ("
        << (stats.componentUtilization * 100.0) << "%)\n";
    oss << "- **Query Cache**: " << stats.queryCacheHits << " hits / "
        << stats.queryCacheMisses << " misses\n";

    if (!stats.perComponent.empty()) {
        oss << "\n| Component | Count | Value Size | Used Bytes | Allocated Bytes |\n";
        oss << "|---|---:|---:|---:|---:|\n";
        for (const auto& c : stats.perComponent) {
            oss << "| " << c.name << " | " << c.count << " | " << c.valueSize
                << " | " << c.usedBytes << " | " << c.memoryBytes << " |\n";
        }
    }
    return oss.str();
}

} // namespace cytoryta
