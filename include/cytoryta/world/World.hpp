#pragma once
// ECS 의 최상위 인터페이스 (World 모듈). 출처: Genesyra core/ecs/Registry — 같은 엔티티 · 풀 · 틱 · 잠금 규칙.
//
//   cytoryta::World world;
//   cytoryta::EntityId e = world.create();
//   world.add<Position>(e, Position{0, 0});
//   world.query<Position, const Velocity>().each([](Position& p, const Velocity& v) { p.x += v.x; });
//
// 여러 World 는 서로 독립이다 (전역 싱글턴 없음). 렌더링 · 네트워크 · 물리 · 창 시스템에 의존하지 않는다.
//
// 구조 변경 (create · destroy · add/emplace · remove) 은 잠금이 없을 때만 한다. System 실행 중 (Scheduler) · Query::each
// 순회 중에는 잠겨 있고, 그 동안의 구조 변경은 CommandBuffer 로 기록해 동기화 지점에서 apply 한다.
//   잠금 중 create          → Debug 단언 / Release: 로그 + kNullEntity      (tryCreate 는 StructureLocked 오류)
//   잠금 중 destroy/remove  → Debug 단언 / Release: 로그 + 무시             (false)
//   잠금 중 add/emplace     → 항상 중단 (참조를 돌려줘야 하므로 무시할 방법이 없다; tryAdd 는 StructureLocked 오류)
//
// 참조 · 포인터 유효 기간: get/tryGet/write 가 준 참조는 같은 컴포넌트 타입의 다음 구조 변경 (그 타입의 add/remove,
// 엔티티 destroy) 까지만 유효하다. 다른 타입의 구조 변경은 영향을 주지 않는다.
// 변경 감지 계약: write/tryWrite/Query 의 쓰기 접근이 changed 틱을 갱신한다. get() 의 const 참조를 const_cast 해서
// 바꾸거나 오래 들고 있던 포인터로 바꾸면 감지되지 않는다 — 그때는 markChanged<T>(e) 를 부른다.
// 스레드 안전: World 하나는 한 스레드가 쓴다. 구조가 바뀌지 않는 동안 여러 스레드가 읽는 것 (const 메서드) 은 된다.
//   Query::parallelEach 는 그 규칙 아래에서 서로 다른 엔티티를 동시에 쓴다. 같은 World 에 대한 임의의 동시 쓰기는 금지.

#include <memory>
#include <memory_resource>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <axiontela/memory/TrackingResource.hpp>

#include <cytoryta/base/Assert.hpp>
#include <cytoryta/base/Error.hpp>
#include <cytoryta/base/Limits.hpp>
#include <cytoryta/component/Component.hpp>
#include <cytoryta/entity/EntityId.hpp>
#include <cytoryta/entity/EntityManager.hpp>
#include <cytoryta/query/ArchetypeQuery.hpp>
#include <cytoryta/query/Query.hpp>
#include <cytoryta/query/QueryCache.hpp>
#include <cytoryta/storage/ArchetypeStorage.hpp>
#include <cytoryta/storage/ComponentPoolTable.hpp>
#include <cytoryta/storage/StructuralState.hpp>
#include <cytoryta/world/WorldResources.hpp>
#include <cytoryta/world/WorldStatistics.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

struct WorldOptions {
    u64 maxEntities = 0;                                       // 살아 있는 엔티티 상한 (0 = 제한 없음)
    usize reserveEntities = 0;                                 // 엔티티 슬롯 사전 예약
    StoragePolicy storagePolicy = StoragePolicy::LegacySparseSet; // 기본값: Genesyra 호환 Sparse-set
    usize chunkBytes = EcsLimits::kDefaultChunkBytes;          // Archetype 모드 기본 청크 크기 (16 KiB)
    std::pmr::memory_resource* memoryResource = nullptr;       // 상위 메모리 자원 (nullptr = 기본)
    MemoryBudget memoryBudget{};                               // 메모리 예산 (maxBytes == 0 이면 무제한)
};

class World {
public:
    explicit World(const WorldOptions& options = {});
    World(const World&) = delete;
    World& operator=(const World&) = delete;
    World(World&& other) noexcept;
    World& operator=(World&& other) noexcept;
    ~World();

    [[nodiscard]] WorldId id() const noexcept { return m_id; }
    [[nodiscard]] StoragePolicy storagePolicy() const noexcept { return m_storagePolicy; }
    [[nodiscard]] u64 structuralVersion() const noexcept { return m_structuralVersion; }
    [[nodiscard]] std::pmr::memory_resource* memoryResource() const noexcept { return m_activeMemoryResource; }
    [[nodiscard]] axiontela::AllocationStats memoryStats() const noexcept {
        return m_trackingResource ? m_trackingResource->stats() : axiontela::AllocationStats{};
    }
    [[nodiscard]] const MemoryBudget& memoryBudget() const noexcept { return m_memoryBudget; }
    [[nodiscard]] ArchetypeStorage* archetypeStorage() noexcept { return m_archetypes.get(); }
    [[nodiscard]] const ArchetypeStorage* archetypeStorage() const noexcept { return m_archetypes.get(); }
    [[nodiscard]] QueryCache& queryCache() const noexcept { return m_queryCache; }

    // --- 엔티티 ----------------------------------------------------------------------------------------------------
    [[nodiscard]] EntityId create();
    [[nodiscard]] EcsResult<EntityId> tryCreate();
    // count 개를 한꺼번에 (전부 또는 없음). out 뒤에 붙인다.
    EcsResult<void> createMany(usize count, std::vector<EntityId>& out);
    // 죽은 핸들이면 false. 모든 풀에서 제거하고 generation 을 올린 뒤 destroyedThisTick 에 기록한다.
    bool destroy(EntityId e);
    // 파괴한 수
    usize destroyMany(std::span<const EntityId> entities);
    [[nodiscard]] bool alive(EntityId e) const noexcept { return m_entities.alive(e); }
    [[nodiscard]] bool alive(EntityHandle h) const noexcept { return h.world == m_id && m_entities.alive(h.id); }
    [[nodiscard]] EntityHandle handle(EntityId e) const noexcept { return EntityHandle{e, m_id}; }
    // 다른 World 의 핸들 → WrongWorld, 죽은 엔티티 → StaleEntity
    [[nodiscard]] EcsResult<EntityId> resolve(EntityHandle h) const;
    [[nodiscard]] usize aliveCount() const noexcept { return m_entities.aliveCount(); }
    // 엔티티 index 의 상한 (모든 index < slotCount)
    [[nodiscard]] usize slotCount() const noexcept { return m_entities.slotCount(); }
    [[nodiscard]] EntityId current(u32 index) const noexcept { return m_entities.current(index); }
    [[nodiscard]] const EntityManager& entityManager() const noexcept { return m_entities; }
    void setMaxEntities(u64 maxEntities) noexcept { m_entities.setMaxAlive(maxEntities); }

    // 살아 있는 엔티티를 index 오름차순으로 — 해시 · 저장처럼 순서가 결과에 들어가는 곳에서 쓴다.
    template <class Fn>
    void forEachEntityByIndex(Fn&& fn) const {
        const usize n = m_entities.slotCount();
        for (usize i = 0; i < n; ++i) {
            const EntityId e = m_entities.current(static_cast<u32>(i));
            if (e.valid()) {
                fn(e);
            }
        }
    }

    // 새 엔티티에 source 의 모든 컴포넌트를 복사한다. 복사할 수 없는 컴포넌트가 있으면 아무것도 만들지 않고 NotCopyable.
    EcsResult<EntityId> cloneEntity(EntityId source);

    // --- 컴포넌트: 구조 변경 (동기화 지점 전용) ------------------------------------------------------------------------
    // e 에 T 를 새로 붙인다. 이미 있으면 Debug 단언 (교체는 emplaceOrReplace / replace).
    template <Component T, class... Args>
    T& emplace(EntityId e, Args&&... args) {
        CYTORYTA_VERIFY(!m_structure.locked(), "World::emplace during a locked structure — use a CommandBuffer");
        CYTORYTA_VERIFY(alive(e), "World::emplace on a dead entity");
        m_structure.checkWrite(stableIdOf<T>, ComponentTraits<T>::kName);
        ++m_structuralVersion;
        if (m_storagePolicy == StoragePolicy::Archetype) {
            return m_archetypes->addComponent<T>(e, m_tick, std::forward<Args>(args)...);
        }
        return m_pools.ensure<T>().emplace(e, m_tick, std::forward<Args>(args)...);
    }
    template <Component T, class... Args>
    T& add(EntityId e, Args&&... args) {
        return emplace<T>(e, std::forward<Args>(args)...);
    }
    // 실패를 값으로: StructureLocked · StaleEntity/InvalidEntity · ComponentAlreadyPresent
    template <Component T, class... Args>
    EcsResult<T*> tryAdd(EntityId e, Args&&... args) {
        if (auto r = checkMutable(e); !r) {
            return std::unexpected(std::move(r.error()));
        }
        if (m_storagePolicy == StoragePolicy::Archetype) {
            if (m_archetypes->has<T>(e)) {
                return makeEcsError(EcsErrorCode::ComponentAlreadyPresent, "component already present",
                                    ComponentTraits<T>::kName);
            }
            m_structure.checkWrite(stableIdOf<T>, ComponentTraits<T>::kName);
            ++m_structuralVersion;
            return &m_archetypes->addComponent<T>(e, m_tick, std::forward<Args>(args)...);
        }
        auto& p = m_pools.ensure<T>();
        if (p.contains(e)) {
            return makeEcsError(EcsErrorCode::ComponentAlreadyPresent, "component already present",
                                ComponentTraits<T>::kName);
        }
        m_structure.checkWrite(stableIdOf<T>, ComponentTraits<T>::kName);
        ++m_structuralVersion;
        return &p.emplace(e, m_tick, std::forward<Args>(args)...);
    }
    template <Component T, class... Args>
    T& emplaceOrReplace(EntityId e, Args&&... args) {
        CYTORYTA_VERIFY(!m_structure.locked(), "World::emplaceOrReplace during a locked structure — use a CommandBuffer");
        CYTORYTA_VERIFY(alive(e), "World::emplaceOrReplace on a dead entity");
        m_structure.checkWrite(stableIdOf<T>, ComponentTraits<T>::kName);
        ++m_structuralVersion;
        if (m_storagePolicy == StoragePolicy::Archetype) {
            return m_archetypes->emplaceOrReplaceComponent<T>(e, m_tick, std::forward<Args>(args)...);
        }
        return m_pools.ensure<T>().emplaceOrReplace(e, m_tick, std::forward<Args>(args)...);
    }
    // 있는 값을 새 값으로 교체 (구조 변경이 아니므로 잠금 중에도 된다). 없으면 ComponentMissing.
    template <Component T, class... Args>
    EcsResult<T*> replace(EntityId e, Args&&... args) {
        m_structure.checkWrite(stableIdOf<T>, ComponentTraits<T>::kName);
        if (m_storagePolicy == StoragePolicy::Archetype) {
            T* v = m_archetypes->tryGetForWrite<T>(e, m_tick);
            if (v == nullptr) {
                return makeEcsError(EcsErrorCode::ComponentMissing, "replace: entity has no such component",
                                    ComponentTraits<T>::kName);
            }
            if constexpr (!kIsTagComponent<T>) {
                *v = T(std::forward<Args>(args)...);
            }
            return v;
        }
        auto* p = m_pools.find<T>();
        T* v = p == nullptr ? nullptr : p->replace(e, m_tick, std::forward<Args>(args)...);
        if (v == nullptr) {
            return makeEcsError(EcsErrorCode::ComponentMissing, "replace: entity has no such component",
                                ComponentTraits<T>::kName);
        }
        return v;
    }
    template <Component T>
    bool remove(EntityId e) {
        if (!checkStructuralChange("remove")) {
            return false;
        }
        m_structure.checkWrite(stableIdOf<T>, ComponentTraits<T>::kName);
        if (m_storagePolicy == StoragePolicy::Archetype) {
            if (m_archetypes->removeComponent<T>(e)) {
                ++m_structuralVersion;
                return true;
            }
            return false;
        }
        auto* p = m_pools.find<T>();
        if (p != nullptr && p->remove(e)) {
            ++m_structuralVersion;
            return true;
        }
        return false;
    }

    // 대량 컴포넌트 추가/제거 (배치 처리)
    template <Component T>
    usize addBatch(std::span<const EntityId> entities, const T& value)
        requires(std::is_copy_constructible_v<T>)
    {
        if (!checkStructuralChange("addBatch") || entities.empty()) {
            return 0;
        }
        m_structure.checkWrite(stableIdOf<T>, ComponentTraits<T>::kName);
        if (m_storagePolicy == StoragePolicy::Archetype) {
            usize added = 0;
            for (const EntityId e : entities) {
                if (alive(e) && !m_archetypes->has<T>(e)) {
                    m_archetypes->addComponent<T>(e, m_tick, value);
                    ++added;
                }
            }
            if (added > 0) {
                ++m_structuralVersion;
            }
            return added;
        }
        auto& p = m_pools.ensure<T>();
        p.reserve(p.size() + entities.size());
        usize added = 0;
        for (const EntityId e : entities) {
            if (alive(e) && !p.contains(e)) {
                p.emplace(e, m_tick, value);
                ++added;
            }
        }
        if (added > 0) {
            ++m_structuralVersion;
        }
        return added;
    }

    template <Component T>
    usize removeBatch(std::span<const EntityId> entities) {
        if (!checkStructuralChange("removeBatch") || entities.empty()) {
            return 0;
        }
        m_structure.checkWrite(stableIdOf<T>, ComponentTraits<T>::kName);
        usize removed = 0;
        if (m_storagePolicy == StoragePolicy::Archetype) {
            for (const EntityId e : entities) {
                removed += m_archetypes->removeComponent<T>(e) ? 1u : 0u;
            }
        } else if (auto* p = m_pools.find<T>()) {
            removed = p->removeBatch(entities);
        }
        if (removed > 0) {
            ++m_structuralVersion;
        }
        return removed;
    }

    // --- 컴포넌트: 접근 (언제나 가능) --------------------------------------------------------------------------------
    template <Component T>
    [[nodiscard]] bool has(EntityId e) const noexcept {
        m_structure.checkRead(stableIdOf<T>, ComponentTraits<T>::kName);
        if (m_storagePolicy == StoragePolicy::Archetype) {
            return alive(e) && m_archetypes->has<T>(e);
        }
        const auto* p = m_pools.find<T>();
        return p != nullptr && p->contains(e);
    }
    template <Component T>
    [[nodiscard]] const T* tryGet(EntityId e) const noexcept {
        m_structure.checkRead(stableIdOf<T>, ComponentTraits<T>::kName);
        if (m_storagePolicy == StoragePolicy::Archetype) {
            return alive(e) ? m_archetypes->tryGet<T>(e) : nullptr;
        }
        const auto* p = m_pools.find<T>();
        return p == nullptr ? nullptr : p->tryGet(e);
    }
    template <Component T>
    [[nodiscard]] const T& get(EntityId e) const noexcept {
        const T* c = tryGet<T>(e);
        CYTORYTA_VERIFY(c != nullptr, "World::get: entity has no such component");
        return *c;
    }
    // 쓰기 접근 — changed 틱을 현재 틱으로 갱신한다
    template <Component T>
    [[nodiscard]] T* tryWrite(EntityId e) noexcept {
        m_structure.checkWrite(stableIdOf<T>, ComponentTraits<T>::kName);
        if (m_storagePolicy == StoragePolicy::Archetype) {
            return alive(e) ? m_archetypes->tryGetForWrite<T>(e, m_tick) : nullptr;
        }
        auto* p = m_pools.find<T>();
        return p == nullptr ? nullptr : p->tryGetForWrite(e, m_tick);
    }
    template <Component T>
    [[nodiscard]] T& write(EntityId e) noexcept {
        T* c = tryWrite<T>(e);
        CYTORYTA_VERIFY(c != nullptr, "World::write: entity has no such component");
        return *c;
    }
    // 포인터로 직접 바꾼 값을 변경으로 알린다. 없으면 false.
    template <Component T>
    bool markChanged(EntityId e) noexcept {
        m_structure.checkWrite(stableIdOf<T>, ComponentTraits<T>::kName);
        if (m_storagePolicy == StoragePolicy::Archetype) {
            return alive(e) && m_archetypes->markChanged<T>(e, m_tick);
        }
        auto* p = m_pools.find<T>();
        return p != nullptr && p->markChanged(e, m_tick);
    }
    template <Component T>
    [[nodiscard]] usize count() const noexcept {
        if (m_storagePolicy == StoragePolicy::Archetype) {
            return m_archetypes->countOf<T>();
        }
        const auto* p = m_pools.find<T>();
        return p == nullptr ? 0 : p->size();
    }

    // --- 순회 ------------------------------------------------------------------------------------------------------
    // query<Position, const Velocity, With<A>, Exclude<B>, Optional<C>>()  (T = 쓰기, const T = 읽기)
    template <class... Ts>
    [[nodiscard]] Query<Ts...> query() {
        return Query<Ts...>(m_pools, m_structure, m_tick);
    }
    // 읽기 전용 World 에서는 쓰기 토큰을 쓸 수 없다
    template <class... Ts>
    [[nodiscard]] Query<Ts...> query() const {
        static_assert((!detail::kWrites<typename detail::NormalizeAccess<Ts>::type> && ...),
                      "a const World only allows read access (const T, Read<T>, With, Exclude, Optional)");
        auto& self = const_cast<World&>(*this); // NOLINT — 쓰기 토큰이 없으므로 값을 바꾸지 않는다
        return Query<Ts...>(self.m_pools, self.m_structure, m_tick);
    }
    // Archetype 모드 전용 캐시된 고속 SoA 쿼리
    template <class... Ts>
    [[nodiscard]] ArchetypeQuery<Ts...> archetypeQuery() {
        CYTORYTA_VERIFY(m_storagePolicy == StoragePolicy::Archetype && m_archetypes != nullptr,
                        "World::archetypeQuery requires StoragePolicy::Archetype");
        return ArchetypeQuery<Ts...>(*m_archetypes, m_queryCache, m_structure, m_tick);
    }
    template <class... Ts>
    [[nodiscard]] ArchetypeQuery<Ts...> archetypeQuery() const {
        static_assert((!detail::kWrites<typename detail::NormalizeAccess<Ts>::type> && ...),
                      "a const World only allows read access (const T, Read<T>, With, Exclude, Optional)");
        CYTORYTA_VERIFY(m_storagePolicy == StoragePolicy::Archetype && m_archetypes != nullptr,
                        "World::archetypeQuery requires StoragePolicy::Archetype");
        auto& self = const_cast<World&>(*this); // NOLINT
        return ArchetypeQuery<Ts...>(*self.m_archetypes, self.m_queryCache, self.m_structure, m_tick);
    }
    // Genesyra 형식: view<Write<A>, Read<B>, Exclude<C>>()
    template <class... Access>
    [[nodiscard]] Query<Access...> view() {
        return query<Access...>();
    }

    // --- 풀 --------------------------------------------------------------------------------------------------------
    [[nodiscard]] ComponentPoolTable& pools() noexcept { return m_pools; }
    [[nodiscard]] const ComponentPoolTable& pools() const noexcept { return m_pools; }
    template <Component T>
    [[nodiscard]] ComponentPool<T>* findPool() noexcept {
        return m_pools.find<T>();
    }
    template <Component T>
    [[nodiscard]] const ComponentPool<T>* findPool() const noexcept {
        return m_pools.find<T>();
    }
    template <Component T>
    ComponentPool<T>& pool() {
        return m_pools.ensure<T>();
    }
    // 동적 접근 (직렬화 · 해시 · 에디터). 없으면 nullptr.
    [[nodiscard]] ComponentPoolBase* poolByStableId(StableId id) noexcept;
    [[nodiscard]] const ComponentPoolBase* poolByStableId(StableId id) const noexcept;
    // 존재하는 풀을 stableId 오름차순으로
    [[nodiscard]] std::vector<const ComponentPoolBase*> poolsByStableId() const { return m_pools.sortedByStableId(); }
    // T 의 용량 예약 (일괄 삽입 전에)
    template <Component T>
    void reserve(usize count) {
        m_pools.ensure<T>().reserve(count);
    }
    void reserveEntities(usize count) { m_entities.reserve(count); }

    // --- 리소스 (월드 단위 싱글턴) -------------------------------------------------------------------------------------
    [[nodiscard]] WorldResources& resources() noexcept { return m_resources; }
    [[nodiscard]] const WorldResources& resources() const noexcept { return m_resources; }
    template <class R, class... Args>
    R& emplaceResource(Args&&... args) {
        return m_resources.emplace<R>(std::forward<Args>(args)...);
    }
    template <class R>
    [[nodiscard]] R* tryResource() noexcept {
        return m_resources.tryGet<R>();
    }
    template <class R>
    [[nodiscard]] const R* tryResource() const noexcept {
        return m_resources.tryGet<R>();
    }
    template <class R>
    [[nodiscard]] R& resource() noexcept {
        return m_resources.get<R>();
    }
    template <class R>
    [[nodiscard]] const R& resource() const noexcept {
        return m_resources.get<R>();
    }

    // --- 틱 · 로그 -------------------------------------------------------------------------------------------------
    // 변경 기록에 쓰는 현재 틱 (Simulation 이 틱마다 올린다)
    void setCurrentTick(Tick t) noexcept { m_tick = t; }
    [[nodiscard]] Tick currentTick() const noexcept { return m_tick; }
    // 이번 틱에 만들어진 / 파괴된 엔티티 (기록 순서). 같은 틱에 만들고 파괴한 엔티티는 둘 다에 나온다.
    [[nodiscard]] std::span<const EntityId> createdThisTick() const noexcept { return m_created; }
    [[nodiscard]] std::span<const EntityId> destroyedThisTick() const noexcept { return m_destroyed; }
    void clearTickLogs() noexcept {
        m_created.clear();
        m_destroyed.clear();
    }

    // --- 구조 변경 잠금 · 접근 감시 -------------------------------------------------------------------------------------
    [[nodiscard]] StructuralState& structuralState() const noexcept { return m_structure; }
    void lockStructure() noexcept { m_structure.lock(); }
    void unlockStructure() noexcept { m_structure.unlock(); }
    [[nodiscard]] bool structureLocked() const noexcept { return m_structure.locked(); }
    void setAccessGuard(const AccessSet* access, std::string_view who) noexcept { m_structure.setAccessGuard(access, who); }

    // --- 명령 --------------------------------------------------------------------------------------------------------
    // buffer.apply(world) 와 같다 (Command 모듈의 CommandBuffer). World 는 Command 를 include 하지 않는다.
    template <class Buffer>
    auto apply(Buffer& buffer) {
        return buffer.apply(*this);
    }

    // --- 수명 · 검사 -------------------------------------------------------------------------------------------------
    // 모든 엔티티 · 컴포넌트 · 리소스 제거. 풀 슬롯과 타입 인덱스는 유지한다. 틱은 0 으로.
    void clear();
    // 미사용 메모리 회수 (Sparse-set 빈 페이지 / Archetype 캐시 청크)
    void shrinkStorage();
    // 깊은 복사 (새 WorldId). 복사할 수 없는 컴포넌트 · 리소스가 있으면 NotCopyable.
    [[nodiscard]] EcsResult<World> clone() const;
    // 내부 불변식 (풀 P1~P3, 풀의 모든 엔티티가 살아 있음, 로그 · 잠금 상태)
    [[nodiscard]] EcsResult<void> validate() const;
    [[nodiscard]] WorldStatistics statistics() const;

private:
    struct CloneTag {};
    World(CloneTag, EntityManager entities, ComponentPoolTable pools, WorldResources resources, Tick tick);

    [[nodiscard]] bool checkStructuralChange(const char* what) const;
    [[nodiscard]] EcsResult<void> checkMutable(EntityId e) const;

    WorldId m_id = kInvalidWorldId;
    StoragePolicy m_storagePolicy = StoragePolicy::LegacySparseSet;
    MemoryBudget m_memoryBudget{};
    std::unique_ptr<axiontela::TrackingResource> m_trackingResource;
    std::unique_ptr<axiontela::BudgetResource> m_budgetResource;
    std::pmr::memory_resource* m_activeMemoryResource = nullptr;
    EntityManager m_entities;
    ComponentPoolTable m_pools;
    std::unique_ptr<ArchetypeStorage> m_archetypes;
    mutable QueryCache m_queryCache;
    WorldResources m_resources;
    std::vector<EntityId> m_created;
    std::vector<EntityId> m_destroyed;
    Tick m_tick = 0;
    u64 m_structuralVersion = 0;
    mutable StructuralState m_structure;
};

} // namespace cytoryta
