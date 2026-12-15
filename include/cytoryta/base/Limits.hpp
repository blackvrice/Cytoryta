#pragma once
// 고정 한도 및 정책 타입 (Base 모듈). 바꾸면 ABI 가 바뀐다 — MINOR 버전과 함께만.

#include <cytoryta/base/Types.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

struct EcsLimits {
    // 엔티티 index 는 u32, 0xFFFFFFFF 는 무효 표식 → 동시에 존재할 수 있는 슬롯은 최대 2^32 - 1 개.
    static constexpr u64 kMaxEntitySlots = 0xFFFF'FFFEull;
    // 프로세스 안의 컴포넌트 타입 수 (런타임 ComponentTypeId 는 u16, 0xFFFF 는 무효)
    static constexpr u32 kMaxComponentTypes = 0xFFFE;
    // Query 하나에 붙일 수 있는 실행 시간 필터 (with · without · changedSince · addedSince) 의 종류별 최대 수
    static constexpr usize kMaxQueryFilters = 8;
    // 컴포넌트 · System 이름 최대 길이 (바이트)
    static constexpr usize kMaxNameLength = 128;
    // World 당 최대 Archetype 수
    static constexpr u32 kMaxArchetypes = 65536;
    // 프로세스 내 동시 World ID 공간 상한
    static constexpr u32 kMaxWorlds = 0xFFFF'FFFEu;
    // Chunk 크기 범위 및 기본값 (16 KiB — L1/L2 캐시 효율과 엔티티 밀도의 균형)
    static constexpr usize kMinChunkBytes = 4 * 1024;
    static constexpr usize kDefaultChunkBytes = 16 * 1024;
    static constexpr usize kMaxChunkBytes = 64 * 1024;
};

// World 메모리 예산 정책 (0 = 무제한).
struct MemoryBudget {
    usize maxBytes = 0;  // 0 이면 제한 없음
    usize warnBytes = 0; // 경고 기준선 (0 이면 비활성)
    bool enforce = true; // true 면 maxBytes 초과 시 할당 거부 (BudgetResource)
};

// 저장 구조 정책. 기본값은 기존 Genesyra 호환 Sparse-set 모드.
enum class StoragePolicy : u8 {
    LegacySparseSet = 0, // v0.1.0 Paged Sparse-set (Genesyra 완전 호환)
    Archetype = 1,       // Archetype + SoA Chunk 저장소 (캐시 친화적 고속 순회)
};

// 실행 정책 (Scheduler / Query 병렬 처리).
enum class ExecutionPolicy : u8 {
    Sequential = 0,    // 단일 스레드 순차 실행
    Parallel = 1,      // 독립 작업 병렬 실행 (Axiontela JobSystem / TaskGraph)
    Deterministic = 2, // 병렬 실행 시에도 Worker 수와 무관한 결정론적 병합/순서 보장
    Auto = 3,          // JobSystem 및 작업량에 따라 자동 선택
};

// 공통 ECS 요약 통계 (진단용).
struct EcsStatistics {
    usize aliveEntities = 0;
    usize componentCount = 0;
    usize archetypeCount = 0;
    usize chunkCount = 0;
    usize memoryReservedBytes = 0;
    usize memoryUsedBytes = 0;
    u64 structuralVersion = 0;
};

} // namespace cytoryta
