#include <cytoryta/entity/EntityManager.hpp>

#include <string>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

bool EntityManager::canCreate(usize count) const noexcept {
    if (static_cast<u64>(m_aliveCount) + count > m_maxAlive) {
        return false;
    }
    // 새 슬롯이 필요한 수 (free list 로 못 채우는 부분) 가 index 공간을 넘으면 안 된다
    const usize fresh = count > m_freeList.size() ? count - m_freeList.size() : 0;
    return static_cast<u64>(m_generations.size()) + fresh <= EcsLimits::kMaxEntitySlots;
}

EntityId EntityManager::createUnchecked() {
    if (!m_freeList.empty()) {
        const u32 index = m_freeList.back();
        m_freeList.pop_back();
        m_alive[index] = 1;
        ++m_aliveCount;
        return EntityId::make(index, m_generations[index]);
    }
    const usize next = m_generations.size();
    // 두 push_back 중 두 번째가 실패해도 상태가 어긋나지 않도록 먼저 용량을 확보한다 (강한 보장)
    if (m_alive.capacity() < next + 1) {
        m_alive.reserve(m_alive.capacity() * 2 + 16);
    }
    m_generations.push_back(0);
    m_alive.push_back(1);
    ++m_aliveCount;
    return EntityId::make(static_cast<u32>(next), 0);
}

EntityId EntityManager::create() {
    if (!canCreate(1)) {
        return kNullEntity;
    }
    return createUnchecked();
}

EcsResult<EntityId> EntityManager::tryCreate() {
    if (!canCreate(1)) {
        return makeEcsError(EcsErrorCode::EntityLimitReached,
                            "entity limit reached (" + std::to_string(m_maxAlive) + " alive entities)");
    }
    return createUnchecked();
}

EcsResult<void> EntityManager::createMany(usize count, std::vector<EntityId>& out) {
    if (!canCreate(count)) {
        return makeEcsError(EcsErrorCode::EntityLimitReached,
                            "cannot create " + std::to_string(count) + " entities (limit " + std::to_string(m_maxAlive) +
                                ", alive " + std::to_string(m_aliveCount) + ")");
    }
    // 실패 지점을 앞으로 모은다: 결과 · 슬롯 배열의 용량을 먼저 확보하면 아래 루프는 할당하지 않는다
    out.reserve(out.size() + count);
    const usize fresh = count > m_freeList.size() ? count - m_freeList.size() : 0;
    m_generations.reserve(m_generations.size() + fresh);
    m_alive.reserve(m_alive.size() + fresh);
    for (usize i = 0; i < count; ++i) {
        out.push_back(createUnchecked());
    }
    return {};
}

bool EntityManager::destroy(EntityId id) {
    if (!alive(id)) {
        return false;
    }
    const u32 i = id.index();
    if (m_generations[i] == kMaxGeneration) {
        m_alive[i] = 0;
        --m_aliveCount;
        ++m_retired; // 퇴역: 다시는 쓰지 않는다
        return true;
    }
    m_freeList.push_back(i); // 실패할 수 있는 연산을 상태 변경보다 먼저
    m_alive[i] = 0;
    --m_aliveCount;
    ++m_generations[i];
    return true;
}

usize EntityManager::destroyMany(std::span<const EntityId> ids) {
    if (ids.empty()) {
        return 0;
    }
    // 최악의 경우 모든 ids 가 살아 있고 퇴역하지 않아 freeList 에 들어갈 수 있으므로 사전 확보
    m_freeList.reserve(m_freeList.size() + ids.size());
    usize destroyed = 0;
    for (const EntityId id : ids) {
        const u32 i = id.index();
        if (i >= m_generations.size() || m_alive[i] == 0 || m_generations[i] != id.generation()) {
            continue;
        }
        m_alive[i] = 0;
        --m_aliveCount;
        if (m_generations[i] == kMaxGeneration) {
            ++m_retired;
        } else {
            m_freeList.push_back(i);
            ++m_generations[i];
        }
        ++destroyed;
    }
    return destroyed;
}

EntityId EntityManager::current(u32 index) const noexcept {
    if (index >= m_generations.size() || m_alive[index] == 0) {
        return kNullEntity;
    }
    return EntityId::make(index, m_generations[index]);
}

void EntityManager::reserve(usize slots) {
    m_generations.reserve(slots);
    m_alive.reserve(slots);
}

void EntityManager::shrinkFreeList() {
    m_freeList.shrink_to_fit();
}

void EntityManager::clear() noexcept {
    m_generations.clear();
    m_alive.clear();
    m_freeList.clear();
    m_aliveCount = 0;
    m_retired = 0;
}

usize EntityManager::memoryBytes() const noexcept {
    return m_generations.capacity() * sizeof(u32) + m_alive.capacity() * sizeof(u8) + m_freeList.capacity() * sizeof(u32);
}

EntityStatistics EntityManager::statistics() const noexcept {
    return EntityStatistics{
        .aliveCount = m_aliveCount,
        .slotCount = m_generations.size(),
        .capacity = m_generations.capacity(),
        .freeCount = m_freeList.size(),
        .retiredCount = m_retired,
        .memoryBytes = memoryBytes(),
    };
}

void EntityManager::debugSetGeneration(u32 index, u32 generation) noexcept {
    if (index < m_generations.size() && m_alive[index] != 0) {
        m_generations[index] = generation;
    }
}

} // namespace cytoryta
