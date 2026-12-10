#include <cytoryta/world/World.hpp>

#include <algorithm>
#include <atomic>
#include <format>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

namespace {
// push_back 전에 한 칸을 확보한다 (강한 보장). reserve(size + 1) 은 MSVC 에서 정확히 그만큼만 늘려
// 매번 재할당 · 복사가 일어난다 (생성 n 번 = O(n²)) — 배수로 늘린다.
template <class V>
void reserveOneMore(V& v) {
    if (v.size() == v.capacity()) {
        v.reserve(v.capacity() < 16 ? 16 : v.capacity() * 2);
    }
}
} // namespace

namespace detail {
u32 allocateResourceTypeId() noexcept {
    static std::atomic<u32> next{0};
    return next.fetch_add(1, std::memory_order_relaxed);
}
} // namespace detail

namespace {
WorldId allocateWorldId() noexcept {
    static std::atomic<WorldId> next{1};
    WorldId id = next.fetch_add(1, std::memory_order_relaxed);
    if (id == kInvalidWorldId) { // 2^32 개를 넘게 만든 프로세스 — 0 을 건너뛴다
        id = next.fetch_add(1, std::memory_order_relaxed);
    }
    return id;
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// WorldResources

usize WorldResources::size() const noexcept {
    usize n = 0;
    for (const auto& r : m_items) {
        n += r ? 1u : 0u;
    }
    return n;
}

EcsResult<WorldResources> WorldResources::clone() const {
    WorldResources out;
    out.m_items.resize(m_items.size());
    for (usize i = 0; i < m_items.size(); ++i) {
        if (!m_items[i]) {
            continue;
        }
        auto copy = m_items[i]->clone();
        if (!copy) {
            return makeEcsError(EcsErrorCode::NotCopyable, "a world resource is not copyable", "World::clone");
        }
        out.m_items[i] = std::move(copy);
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// World

World::World(const WorldOptions& options) : m_id(allocateWorldId()), m_entities(options.maxEntities) {
    if (options.reserveEntities > 0) {
        m_entities.reserve(options.reserveEntities);
    }
}

World::World(CloneTag, EntityManager entities, ComponentPoolTable pools, WorldResources resources, Tick tick)
    : m_id(allocateWorldId()), m_entities(std::move(entities)), m_pools(std::move(pools)),
      m_resources(std::move(resources)), m_tick(tick) {}

World::World(World&& other) noexcept
    : m_id(other.m_id), m_entities(std::move(other.m_entities)), m_pools(std::move(other.m_pools)),
      m_resources(std::move(other.m_resources)), m_created(std::move(other.m_created)),
      m_destroyed(std::move(other.m_destroyed)), m_tick(other.m_tick) {
    CYTORYTA_ASSERT(!other.m_structure.locked(), "moving a World while its structure is locked");
    other.m_id = kInvalidWorldId;
}

World& World::operator=(World&& other) noexcept {
    if (this != &other) {
        CYTORYTA_ASSERT(!m_structure.locked() && !other.m_structure.locked(), "moving a World while it is locked");
        m_id = other.m_id;
        m_entities = std::move(other.m_entities);
        m_pools = std::move(other.m_pools);
        m_resources = std::move(other.m_resources);
        m_created = std::move(other.m_created);
        m_destroyed = std::move(other.m_destroyed);
        m_tick = other.m_tick;
        other.m_id = kInvalidWorldId;
    }
    return *this;
}

World::~World() {
    CYTORYTA_ASSERT(!m_structure.locked(), "World destroyed while its structure is locked");
}

bool World::checkStructuralChange(const char* what) const {
    if (!m_structure.locked()) {
        return true;
    }
    CYTORYTA_ASSERT(false, "structural change while the World structure is locked — use a CommandBuffer");
    logError("world", std::format("ignored {} during a locked structure (use a CommandBuffer)", what));
    return false;
}

EcsResult<void> World::checkMutable(EntityId e) const {
    if (m_structure.locked()) {
        return makeEcsError(EcsErrorCode::StructureLocked,
                            "structural change while the World structure is locked — use a CommandBuffer");
    }
    if (!e.valid()) {
        return makeEcsError(EcsErrorCode::InvalidEntity, "null entity");
    }
    if (!m_entities.alive(e)) {
        return makeEcsError(EcsErrorCode::StaleEntity, std::format("entity {:#x} is not alive", e.raw));
    }
    return {};
}

EntityId World::create() {
    if (!checkStructuralChange("create")) {
        return kNullEntity;
    }
    reserveOneMore(m_created); // 로그 기록이 실패해 엔티티만 남는 일이 없게
    const EntityId e = m_entities.create();
    if (e.valid()) {
        m_created.push_back(e);
    }
    return e;
}

EcsResult<EntityId> World::tryCreate() {
    if (m_structure.locked()) {
        return makeEcsError(EcsErrorCode::StructureLocked, "create while the World structure is locked");
    }
    reserveOneMore(m_created);
    auto e = m_entities.tryCreate();
    if (e) {
        m_created.push_back(*e);
    }
    return e;
}

EcsResult<void> World::createMany(usize count, std::vector<EntityId>& out) {
    if (m_structure.locked()) {
        return makeEcsError(EcsErrorCode::StructureLocked, "createMany while the World structure is locked");
    }
    m_created.reserve(m_created.size() + count);
    const usize before = out.size();
    if (auto r = m_entities.createMany(count, out); !r) {
        return r;
    }
    m_created.insert(m_created.end(), out.begin() + static_cast<std::ptrdiff_t>(before), out.end());
    return {};
}

bool World::destroy(EntityId e) {
    if (!checkStructuralChange("destroy")) {
        return false;
    }
    if (!m_entities.alive(e)) {
        return false;
    }
    reserveOneMore(m_destroyed);
    m_pools.removeEntity(e);
    m_entities.destroy(e);
    m_destroyed.push_back(e);
    return true;
}

usize World::destroyMany(std::span<const EntityId> entities) {
    usize n = 0;
    for (const EntityId e : entities) {
        n += destroy(e) ? 1u : 0u;
    }
    return n;
}

EcsResult<EntityId> World::resolve(EntityHandle h) const {
    if (!h.valid()) {
        return makeEcsError(EcsErrorCode::InvalidEntity, "null entity handle");
    }
    if (h.world != m_id) {
        return makeEcsError(EcsErrorCode::WrongWorld,
                            std::format("entity handle belongs to world {}, not world {}", h.world, m_id));
    }
    if (!m_entities.alive(h.id)) {
        return makeEcsError(EcsErrorCode::StaleEntity, std::format("entity {:#x} is not alive", h.id.raw));
    }
    return h.id;
}

EcsResult<EntityId> World::cloneEntity(EntityId source) {
    if (auto r = checkMutable(source); !r) {
        return std::unexpected(std::move(r.error()));
    }
    // 먼저 전부 복사할 수 있는지 본다 (부분 복제 금지)
    for (const ComponentPoolBase* p : m_pools.sortedByStableId()) {
        if (p->contains(source) && !p->copyable()) {
            return makeEcsError(EcsErrorCode::NotCopyable, std::format("component '{}' is not copyable", p->name()),
                                "World::cloneEntity");
        }
    }
    auto created = tryCreate();
    if (!created) {
        return created;
    }
    const EntityId dst = *created;
    m_pools.forEachPool([&](ComponentPoolBase& p) {
        if (p.contains(source)) {
            p.copyValue(source, dst, m_tick);
        }
    });
    return dst;
}

ComponentPoolBase* World::poolByStableId(StableId id) noexcept {
    m_structure.checkWrite(id, "<stableId>");
    return m_pools.byStableId(id);
}

const ComponentPoolBase* World::poolByStableId(StableId id) const noexcept {
    m_structure.checkRead(id, "<stableId>");
    return m_pools.byStableId(id);
}

void World::clear() {
    CYTORYTA_VERIFY(!m_structure.locked(), "World::clear while the structure is locked");
    m_pools.clearAll();
    m_entities.clear();
    m_resources.clear();
    m_created.clear();
    m_destroyed.clear();
    m_tick = 0;
}

EcsResult<World> World::clone() const {
    auto pools = m_pools.clone();
    if (!pools) {
        return std::unexpected(std::move(pools.error()));
    }
    auto resources = m_resources.clone();
    if (!resources) {
        return std::unexpected(std::move(resources.error()));
    }
    EntityManager entities = m_entities;
    World out(CloneTag{}, std::move(entities), std::move(*pools), std::move(*resources), m_tick);
    out.m_created = m_created;
    out.m_destroyed = m_destroyed;
    return out;
}

EcsResult<void> World::validate() const {
    if (auto r = m_pools.validate(); !r) {
        return r;
    }
    EcsResult<void> result;
    m_pools.forEachPool([&](const ComponentPoolBase& p) {
        if (!result) {
            return;
        }
        for (const EntityId e : p.entities()) {
            if (!m_entities.alive(e)) {
                result = makeEcsError(EcsErrorCode::ValidationFailed,
                                      std::format("component '{}' is attached to dead entity {:#x}", p.name(), e.raw));
                return;
            }
        }
    });
    if (!result) {
        return result;
    }
    if (m_structure.locked()) {
        return makeEcsError(EcsErrorCode::ValidationFailed, "structure lock is held outside a system/query");
    }
    usize alive = 0;
    forEachEntityByIndex([&](EntityId) { ++alive; });
    if (alive != m_entities.aliveCount()) {
        return makeEcsError(EcsErrorCode::ValidationFailed, "alive entity count does not match the slot table");
    }
    return {};
}

WorldStatistics World::statistics() const {
    WorldStatistics s;
    s.worldId = m_id;
    s.tick = m_tick;
    s.aliveEntities = m_entities.aliveCount();
    s.entitySlots = m_entities.slotCount();
    s.freeSlots = m_entities.freeCount();
    s.retiredSlots = m_entities.retiredCount();
    s.componentPools = m_pools.poolCount();
    s.components = m_pools.componentCount();
    s.resources = m_resources.size();
    s.entityMemoryBytes = m_entities.memoryBytes();
    for (const ComponentPoolBase* p : m_pools.sortedByStableId()) {
        ComponentStatistics c;
        c.name = p->name();
        c.stableId = p->stableId();
        c.count = p->size();
        c.tag = p->info().tag;
        c.valueSize = c.tag ? 0 : p->info().valueSize;
        c.memoryBytes = p->memoryBytes();
        c.usedBytes = c.count * (c.valueSize + sizeof(EntityId) + 2 * sizeof(Tick));
        c.sparsePages = p->sparsePageCount();
        s.componentMemoryBytes += c.memoryBytes;
        s.componentUsedBytes += c.usedBytes;
        s.perComponent.push_back(c);
    }
    s.componentUtilization = s.componentMemoryBytes == 0
                                 ? 0.0
                                 : static_cast<f64>(s.componentUsedBytes) / static_cast<f64>(s.componentMemoryBytes);
    return s;
}

} // namespace cytoryta
