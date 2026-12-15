#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

#include <cytoryta/storage/ArchetypeStorage.hpp>
#include <cytoryta/storage/ComponentPool.hpp>
#include <cytoryta/storage/ComponentPoolTable.hpp>
#include <cytoryta/storage/StructuralState.hpp>

#include "support/TestComponents.hpp"

using namespace cytoryta;
using namespace cytest;

TEST_CASE("pool: emplace, tryGet and swap-and-pop removal keep the dense array packed") {
    ComponentPool<Position> pool;
    std::vector<EntityId> e;
    for (u32 i = 0; i < 5; ++i) {
        e.push_back(EntityId::make(i, 0));
        pool.emplace(e.back(), 1, Position{static_cast<f32>(i), 0.0f});
    }
    CHECK(pool.size() == 5);
    REQUIRE(pool.remove(e[1]));
    CHECK_FALSE(pool.remove(e[1]));
    CHECK(pool.size() == 4);
    CHECK(pool.entityAt(1) == e[4]); // 마지막이 빈자리로
    CHECK(pool.dataAt(1).x == 4.0f);
    CHECK(pool.tryGet(e[1]) == nullptr);
    CHECK(pool.tryGet(e[4])->x == 4.0f);
    CHECK(pool.validate().has_value());
}

TEST_CASE("pool: a stale generation does not match the stored entity") {
    ComponentPool<Health> pool;
    pool.emplace(EntityId::make(3, 1), 0, Health{5});
    CHECK(pool.contains(EntityId::make(3, 1)));
    CHECK_FALSE(pool.contains(EntityId::make(3, 0)));
    CHECK_FALSE(pool.contains(EntityId::make(3, 2)));
}

TEST_CASE("pool: sparse pages are allocated on demand for far indices") {
    ComponentPool<Health> pool;
    pool.emplace(EntityId::make(0, 0), 0);
    CHECK(pool.sparsePageCount() >= 1);
    pool.emplace(EntityId::make(1'000'000, 0), 0);
    CHECK(pool.contains(EntityId::make(1'000'000, 0)));
    CHECK_FALSE(pool.contains(EntityId::make(999'999, 0)));
    CHECK(pool.validate().has_value());
}

TEST_CASE("pool: added and changed ticks track writes") {
    ComponentPool<Position> pool;
    const EntityId a = EntityId::make(0, 0);
    const EntityId b = EntityId::make(1, 0);
    pool.emplace(a, 5);
    pool.emplace(b, 6);
    CHECK(pool.addedAt(0) == 5);
    CHECK(pool.changedAt(1) == 6);
    (void)pool.tryGetForWrite(a, 9);
    CHECK(pool.changedAt(0) == 9);
    CHECK(pool.addedAt(0) == 5);
    std::vector<EntityId> changed;
    pool.forEachChangedSince(6, [&](EntityId e, usize) { changed.push_back(e); });
    REQUIRE(changed.size() == 1);
    CHECK(changed[0] == a);
    std::vector<EntityId> added;
    pool.forEachAddedSince(5, [&](EntityId e, usize) { added.push_back(e); });
    REQUIRE(added.size() == 1);
    CHECK(added[0] == b);
    pool.emplaceOrReplace(b, 12, Position{1, 1});
    CHECK(pool.changedAt(1) == 12);
    CHECK(pool.replace(EntityId::make(7, 0), 13, Position{}) == nullptr);
}

TEST_CASE("pool: tag components store no values") {
    ComponentPool<Dead> pool;
    for (u32 i = 0; i < 100; ++i) {
        pool.emplace(EntityId::make(i, 0), 0);
    }
    CHECK(pool.size() == 100);
    CHECK(pool.tryGet(EntityId::make(5, 0)) != nullptr);
    CHECK(pool.info().tag);
}

TEST_CASE("pool: move-only and over-aligned values") {
    ComponentPool<Owned> owned;
    owned.emplace(EntityId::make(0, 0), 0, 42);
    owned.emplace(EntityId::make(1, 0), 0, 43);
    owned.remove(EntityId::make(0, 0));
    CHECK(*owned.tryGet(EntityId::make(1, 0))->value == 43);
    CHECK_FALSE(owned.copyable());
    CHECK(owned.clone() == nullptr);

    ComponentPool<Wide> wide;
    for (u32 i = 0; i < 33; ++i) {
        wide.emplace(EntityId::make(i, 0), 0);
    }
    for (u32 i = 0; i < 33; ++i) {
        CHECK(reinterpret_cast<std::uintptr_t>(wide.tryGet(EntityId::make(i, 0))) % 64 == 0);
    }
}

TEST_CASE("pool: clone is a deep, independent copy") {
    ComponentPool<Position> pool;
    pool.emplace(EntityId::make(2, 0), 3, Position{1, 2});
    auto copy = pool.clone();
    REQUIRE(copy != nullptr);
    pool.tryGetForWrite(EntityId::make(2, 0), 4)->x = 99;
    const auto* c = static_cast<const ComponentPool<Position>*>(copy.get());
    CHECK(c->tryGet(EntityId::make(2, 0))->x == 1.0f);
    CHECK(c->changedAt(0) == 3);
}

TEST_CASE("pool table: lookup by type and stableId, stableId order and removal") {
    ComponentPoolTable t;
    t.ensure<Velocity>().emplace(EntityId::make(0, 0), 0);
    t.ensure<Position>().emplace(EntityId::make(0, 0), 0);
    t.ensure<Health>();
    CHECK(t.poolCount() == 3);
    CHECK(t.componentCount() == 2);
    CHECK(t.byStableId(stableIdOf<Position>) == t.find<Position>());
    CHECK(t.byStableId(12345) == nullptr);
    auto sorted = t.sortedByStableId();
    REQUIRE(sorted.size() == 3);
    CHECK(sorted[0]->stableId() < sorted[1]->stableId());
    CHECK(sorted[1]->stableId() < sorted[2]->stableId());
    t.removeEntity(EntityId::make(0, 0));
    CHECK(t.componentCount() == 0);
    CHECK(t.validate().has_value());
}

TEST_CASE("pool table: clone fails with NotCopyable only when a move-only pool holds values") {
    ComponentPoolTable t;
    t.ensure<Owned>();
    t.ensure<Position>().emplace(EntityId::make(0, 0), 0);
    CHECK(t.clone().has_value());
    t.ensure<Owned>().emplace(EntityId::make(0, 0), 0, 1);
    auto r = t.clone();
    REQUIRE_FALSE(r.has_value());
    CHECK(ecsErrorCode(r.error()) == EcsErrorCode::NotCopyable);
}

TEST_CASE("structural state: lock nests and the guard releases") {
    StructuralState s;
    CHECK_FALSE(s.locked());
    {
        StructuralLockGuard a(s);
        StructuralLockGuard b(s);
        CHECK(s.lockDepth() == 2);
    }
    CHECK_FALSE(s.locked());
}

TEST_CASE("storage: sparse-set batch operations and shrinkToFit") {
    ComponentPool<Position> pool;
    std::vector<EntityId> ids;
    for (u32 i = 0; i < 5000; ++i) {
        ids.push_back(EntityId::make(i, 0));
    }
    CHECK(pool.emplaceBatch(ids, 1, Position{1.0f, 2.0f}) == 5000);
    CHECK(pool.size() == 5000);
    CHECK(pool.sparsePageCount() == 2);
    CHECK(pool.usedBytes() > 0);
    auto span = pool.mutableData(2);
    CHECK(span.size() == 5000);
    span[0].x = 42.0f;
    CHECK(pool.changedAt(0) == 2);
    CHECK(pool.removeBatch(ids) == 5000);
    CHECK(pool.empty());
    pool.shrinkToFit();
    CHECK(pool.sparsePageCount() == 0);
    CHECK(pool.validate().has_value());
}

TEST_CASE("storage: archetype and chunk transitions with move-only, over-aligned, tag and non-trivial") {
    ArchetypeStorage storage(4096);
    std::vector<EntityId> entities;
    for (u32 i = 0; i < 300; ++i) {
        const EntityId e = EntityId::make(i, 0);
        entities.push_back(e);
        storage.attachEntity(e);
        storage.addComponent<Position>(e, 1, Position{static_cast<f32>(i), static_cast<f32>(i) * 2.0f});
        storage.addComponent<Velocity>(e, 1, Velocity{1.0f, -1.0f});
        if (i % 2 == 0) {
            storage.addComponent<Owned>(e, 1, static_cast<int>(i));
        }
        if (i % 3 == 0) {
            storage.addComponent<Wide>(e, 1);
            const Wide* w = storage.tryGet<Wide>(e);
            REQUIRE(w != nullptr);
            CHECK((reinterpret_cast<std::uintptr_t>(w) % alignof(Wide)) == 0);
        }
        if (i % 5 == 0) {
            storage.addComponent<Dead>(e, 1);
        }
    }
    CHECK(storage.validate().has_value());

    // 데이터 보존 및 컴포넌트 제거 검증
    for (u32 i = 0; i < 300; ++i) {
        const EntityId e = entities[i];
        const Position* p = storage.tryGet<Position>(e);
        REQUIRE(p != nullptr);
        CHECK(p->x == static_cast<f32>(i));
        if (i % 2 == 0) {
            const Owned* o = storage.tryGet<Owned>(e);
            REQUIRE(o != nullptr);
            REQUIRE(o->value != nullptr);
            CHECK(*o->value == static_cast<int>(i));
        }
        if (i % 4 == 0) {
            CHECK(storage.removeComponent<Velocity>(e));
            CHECK_FALSE(storage.has<Velocity>(e));
            CHECK(storage.has<Position>(e));
        }
    }
    CHECK(storage.validate().has_value());

    // 절반 삭제 후 청크 재활용 및 불변식 검증
    for (u32 i = 0; i < 150; ++i) {
        CHECK(storage.detachEntity(entities[i]));
    }
    CHECK(storage.validate().has_value());
    const auto stats = storage.statistics();
    CHECK(stats.totalEntities == 150);
    CHECK(stats.transitionCount > 300);
    CHECK(stats.componentMoveCount > 0);
}
