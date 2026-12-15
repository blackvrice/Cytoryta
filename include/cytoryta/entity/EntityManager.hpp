#pragma once
// EntityId 할당기 (Entity 모듈). 출처: Genesyra core/ecs/EntityManager — 같은 명령 시퀀스는 같은 id 를 만든다.
//
// - 해제된 슬롯은 LIFO 로 재사용한다: 캐시 지역성 + 같은 명령 시퀀스 → 같은 id (결정적).
// - destroy 할 때 generation 을 올려 옛 핸들을 무효화한다.
// - Generation 랩어라운드 정책: generation 이 최대값 (0xFFFFFFFF) 에 도달한 슬롯은 퇴역시킨다 (free list 에 넣지 않음).
//   랩어라운드로 옛 핸들이 되살아나는 경로가 없다. 퇴역 슬롯 수는 retiredCount().
// - 한도: maxAlive (살아 있는 엔티티 수 상한, 0 = EcsLimits::kMaxEntitySlots). 넘으면 tryCreate 가 EntityLimitReached.
//
// 스레드 안전: 없음 (한 스레드가 쓴다. 바뀌지 않는 동안 여러 스레드가 alive() 를 불러도 된다).
// 메모리 할당 실패: create 는 강한 보장 (실패하면 상태 그대로, std::bad_alloc 전파).

#include <span>
#include <vector>

#include <cytoryta/base/Error.hpp>
#include <cytoryta/base/Limits.hpp>
#include <cytoryta/entity/EntityId.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

class EntityManager {
public:
    static constexpr u32 kMaxGeneration = 0xFFFF'FFFFu;

    EntityManager() = default;
    explicit EntityManager(u64 maxAlive) noexcept { setMaxAlive(maxAlive); }

    // 한도에 걸리면 kNullEntity (원인이 필요하면 tryCreate)
    [[nodiscard]] EntityId create();
    [[nodiscard]] EcsResult<EntityId> tryCreate();
    // count 개를 만들어 out 에 붙인다. 한도를 넘으면 아무것도 만들지 않고 EntityLimitReached (전부 또는 없음).
    EcsResult<void> createMany(usize count, std::vector<EntityId>& out);

    // 살아 있지 않은 핸들이면 false 를 돌려주고 아무것도 하지 않는다.
    bool destroy(EntityId id);
    // 대량 제거 최적화: freeList 용량을 사전 확보하여 반복 재할당을 줄인다. 실제 제거된 수 반환.
    usize destroyMany(std::span<const EntityId> ids);

    [[nodiscard]] bool alive(EntityId id) const noexcept {
        const u32 i = id.index();
        return i < m_generations.size() && m_alive[i] != 0 && m_generations[i] == id.generation();
    }

    // index 슬롯의 현재 핸들 (살아 있을 때만, 아니면 kNullEntity)
    [[nodiscard]] EntityId current(u32 index) const noexcept;

    [[nodiscard]] usize aliveCount() const noexcept { return m_aliveCount; }
    // 지금까지 만들어진 슬롯 수 (= 최대 index + 1)
    [[nodiscard]] usize slotCount() const noexcept { return m_generations.size(); }
    [[nodiscard]] usize capacity() const noexcept { return m_generations.capacity(); }
    [[nodiscard]] usize retiredCount() const noexcept { return m_retired; }
    [[nodiscard]] usize freeCount() const noexcept { return m_freeList.size(); }
    [[nodiscard]] u64 maxAlive() const noexcept { return m_maxAlive; }
    void setMaxAlive(u64 maxAlive) noexcept {
        m_maxAlive = (maxAlive == 0 || maxAlive > EcsLimits::kMaxEntitySlots) ? EcsLimits::kMaxEntitySlots : maxAlive;
    }

    void reserve(usize slots);
    void shrinkFreeList();
    void clear() noexcept;
    // 사용 중인 바이트 (용량 기준)
    [[nodiscard]] usize memoryBytes() const noexcept;
    [[nodiscard]] EntityStatistics statistics() const noexcept;

    // 테스트 전용: 특정 슬롯의 generation 을 강제로 설정한다 (퇴역 경로 시험).
    void debugSetGeneration(u32 index, u32 generation) noexcept;

private:
    [[nodiscard]] bool canCreate(usize count) const noexcept;
    EntityId createUnchecked();

    std::vector<u32> m_generations; // 슬롯별 현재 generation
    std::vector<u8> m_alive;        // 슬롯별 생존 (vector<bool> 회피)
    std::vector<u32> m_freeList;    // LIFO
    usize m_aliveCount = 0;
    usize m_retired = 0;
    u64 m_maxAlive = EcsLimits::kMaxEntitySlots;
};

} // namespace cytoryta
