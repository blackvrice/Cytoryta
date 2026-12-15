#pragma once
// 프로세스 로컬 엔티티 핸들 (Entity 모듈). 출처: Genesyra core/ecs/EntityId.hpp — 비트 배치가 같다.
//
//   [ generation:32 | index:32 ] 64비트. 같은 슬롯이 재사용되면 generation 이 바뀌어 옛 핸들이 무효가 된다.
//   raw = 0xFFFFFFFF'FFFFFFFF 는 무효 (kNullEntity).
//
// ★ 이 값은 프로세스 로컬이다. 저장 파일 · 네트워크 · 리플레이에 싣지 않는다 — 영구 식별자는 응용이 정한다
//   (예: Genesyra 의 saveId). WorldHash 는 index 또는 응용이 준 안정 키로 엔티티를 정렬한다 (determinism/WorldHash.hpp).
//
// EntityHandle = EntityId + WorldId. 여러 World 를 다루는 코드가 다른 World 의 엔티티를 잘못 쓰는 것을 막고 싶을 때 쓴다
// (World::resolve 가 WrongWorld 를 돌려준다). EntityId 자체에는 World 정보가 없다 — Genesyra 표현과의 호환을 위해서다.

#include <compare>
#include <cstddef>
#include <functional>

#include <cytoryta/base/Types.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

struct EntityId {
    static constexpr u64 kInvalidRaw = ~0ull;
    static constexpr u32 kInvalidIndex = 0xFFFF'FFFFu;

    u64 raw = kInvalidRaw;

    [[nodiscard]] constexpr u32 index() const noexcept { return static_cast<u32>(raw & 0xFFFF'FFFFull); }
    [[nodiscard]] constexpr u32 generation() const noexcept { return static_cast<u32>(raw >> 32); }
    [[nodiscard]] constexpr bool valid() const noexcept { return raw != kInvalidRaw; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return valid(); }

    [[nodiscard]] static constexpr EntityId make(u32 index, u32 generation) noexcept {
        return EntityId{(static_cast<u64>(generation) << 32) | index};
    }

    // raw 비교 = (generation, index) 순서. 결정적 정렬에는 index 를 직접 비교하거나 응용의 안정 키를 쓴다.
    friend constexpr bool operator==(EntityId, EntityId) noexcept = default;
    friend constexpr auto operator<=>(EntityId, EntityId) noexcept = default;
};

// 스펙 이름 (Entity == EntityId)
using Entity = EntityId;

inline constexpr EntityId kNullEntity{};

struct EntityHandle {
    EntityId id{};
    WorldId world = kInvalidWorldId;

    [[nodiscard]] constexpr bool valid() const noexcept { return id.valid() && world != kInvalidWorldId; }
    friend constexpr bool operator==(EntityHandle, EntityHandle) noexcept = default;
};

// Archetype / Chunk 저장소에서 엔티티의 물리적 저장 위치.
using ArchetypeId = u32;
inline constexpr ArchetypeId kInvalidArchetypeId = 0xFFFF'FFFFu;

struct EntityLocation {
    ArchetypeId archetypeId = kInvalidArchetypeId;
    u32 chunkIndex = 0;
    u32 rowIndex = 0;

    [[nodiscard]] constexpr bool valid() const noexcept { return archetypeId != kInvalidArchetypeId; }
    friend constexpr bool operator==(EntityLocation, EntityLocation) noexcept = default;
};

// EntityManager 진단 통계.
struct EntityStatistics {
    usize aliveCount = 0;
    usize slotCount = 0;
    usize capacity = 0;
    usize freeCount = 0;
    usize retiredCount = 0;
    usize memoryBytes = 0;
};

} // namespace cytoryta

template <>
struct std::hash<cytoryta::EntityId> {
    std::size_t operator()(cytoryta::EntityId e) const noexcept { return std::hash<cytoryta::u64>{}(e.raw); }
};
