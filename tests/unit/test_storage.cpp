#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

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
