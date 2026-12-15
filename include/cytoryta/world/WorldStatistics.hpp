#pragma once
// World 메모리 · 개수 통계 (World 모듈). World::statistics() 가 만든다 — 순회 비용이 있으므로 진단에서만 부른다.

#include <string_view>
#include <vector>

#include <cytoryta/base/Limits.hpp>
#include <cytoryta/component/Component.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

struct ComponentStatistics {
    std::string_view name;
    StableId stableId = 0;
    usize count = 0;        // 붙어 있는 엔티티 수
    usize valueSize = 0;    // sizeof(T) (태그는 0 으로 본다)
    usize memoryBytes = 0;  // 할당된 바이트 (용량 기준)
    usize usedBytes = 0;    // count × (값 + 인덱스 오버헤드)
    usize sparsePages = 0;
    bool tag = false;
};

struct WorldStatistics {
    WorldId worldId = kInvalidWorldId;
    StoragePolicy storagePolicy = StoragePolicy::LegacySparseSet;
    Tick tick = 0;
    u64 structuralVersion = 0;
    usize aliveEntities = 0;
    usize entitySlots = 0;    // 지금까지 만든 슬롯 수
    usize freeSlots = 0;      // 재사용 대기
    usize retiredSlots = 0;   // generation 소진으로 퇴역
    usize componentPools = 0; // 만들어진 풀 수 (비어 있어도)
    usize components = 0;     // 모든 풀의 원소 수 합
    usize resources = 0;
    usize archetypeCount = 0;
    usize chunkCount = 0;
    f64 chunkUtilization = 0.0;
    u64 archetypeTransitions = 0;
    u64 componentMoves = 0;
    usize entityMemoryBytes = 0;
    usize componentMemoryBytes = 0;
    usize componentUsedBytes = 0;
    // 저장 공간 활용률 = componentUsedBytes / componentMemoryBytes (0..1). 낮으면 용량이 남아 있다 (단편화 · 예약)
    f64 componentUtilization = 0.0;
    usize trackedMemoryBytes = 0;
    usize peakMemoryBytes = 0;
    u64 allocationCount = 0;
    usize memoryBudgetBytes = 0;
    u64 queryCacheHits = 0;
    u64 queryCacheMisses = 0;
    std::vector<ComponentStatistics> perComponent; // stableId 오름차순
};

} // namespace cytoryta
