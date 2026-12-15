#include <doctest/doctest.h>

#include <string>
#include <vector>

#include <cytoryta/base/Assert.hpp>
#include <cytoryta/world/World.hpp>

#include "support/AssertCatcher.hpp"
#include "support/TestComponents.hpp"

using namespace cytoryta;
using namespace cytest;

TEST_CASE("world: create, add, get, write and destroy") {
    World w;
    const EntityId e = w.create();
    w.add<Position>(e, Position{1, 2});
    w.emplace<Velocity>(e, 3.0f, 4.0f);
    CHECK(w.has<Position>(e));
    CHECK(w.get<Position>(e) == Position{1, 2});
    w.write<Position>(e).x = 10;
    CHECK(w.get<Position>(e).x == 10.0f);
    CHECK(w.count<Position>() == 1);
    CHECK(w.remove<Velocity>(e));
    CHECK_FALSE(w.remove<Velocity>(e));
    CHECK(w.destroy(e));
    CHECK_FALSE(w.alive(e));
    CHECK(w.count<Position>() == 0); // 파괴하면 모든 컴포넌트가 사라진다
    CHECK_FALSE(w.destroy(e));
}

TEST_CASE("world: tryAdd and replace report errors instead of asserting") {
    World w;
    const EntityId e = w.create();
    REQUIRE(w.tryAdd<Health>(e, Health{5}).has_value());
    auto dup = w.tryAdd<Health>(e, Health{6});
    REQUIRE_FALSE(dup.has_value());
    CHECK(ecsErrorCode(dup.error()) == EcsErrorCode::ComponentAlreadyPresent);
    CHECK(w.get<Health>(e).value == 5);
    auto missing = w.replace<Position>(e, Position{});
    REQUIRE_FALSE(missing.has_value());
    CHECK(ecsErrorCode(missing.error()) == EcsErrorCode::ComponentMissing);
    REQUIRE(w.replace<Health>(e, Health{9}).has_value());
    CHECK(w.get<Health>(e).value == 9);
    w.destroy(e);
    auto dead = w.tryAdd<Position>(e);
    REQUIRE_FALSE(dead.has_value());
    CHECK(ecsErrorCode(dead.error()) == EcsErrorCode::StaleEntity);
}

TEST_CASE("world: handles carry the world id") {
    World a;
    World b;
    CHECK(a.id() != b.id());
    const EntityId e = a.create();
    const EntityHandle h = a.handle(e);
    CHECK(a.alive(h));
    CHECK_FALSE(b.alive(h));
    auto wrong = b.resolve(h);
    REQUIRE_FALSE(wrong.has_value());
    CHECK(ecsErrorCode(wrong.error()) == EcsErrorCode::WrongWorld);
    a.destroy(e);
    auto stale = a.resolve(h);
    REQUIRE_FALSE(stale.has_value());
    CHECK(ecsErrorCode(stale.error()) == EcsErrorCode::StaleEntity);
}

TEST_CASE("world: entity limit") {
    World w(WorldOptions{.maxEntities = 2});
    (void)w.create();
    (void)w.create();
    auto r = w.tryCreate();
    REQUIRE_FALSE(r.has_value());
    CHECK(ecsErrorCode(r.error()) == EcsErrorCode::EntityLimitReached);
    CHECK_FALSE(w.create().valid());
}

TEST_CASE("world: structural changes are refused while the structure is locked") {
    World w;
    const EntityId e = w.create();
    w.add<Position>(e);
    AssertCatcher asserts;
    w.query<Position>().each([&](EntityId id, Position&) {
        CHECK_FALSE(w.destroy(id));
        CHECK_FALSE(w.remove<Position>(id));
        auto r = w.tryCreate();
        REQUIRE_FALSE(r.has_value());
        CHECK(ecsErrorCode(r.error()) == EcsErrorCode::StructureLocked);
        auto add = w.tryAdd<Health>(id);
        REQUIRE_FALSE(add.has_value());
        CHECK(ecsErrorCode(add.error()) == EcsErrorCode::StructureLocked);
    });
    CHECK(w.alive(e));
    CHECK(w.has<Position>(e));
#if CYTORYTA_ENABLE_ASSERTS
    CHECK(asserts.fired() >= 2); // destroy · remove 는 Debug 에서 단언도 낸다
#endif
}

TEST_CASE("world: created and destroyed tick logs") {
    World w;
    const EntityId a = w.create();
    const EntityId b = w.create();
    w.destroy(a);
    CHECK(w.createdThisTick().size() == 2);
    REQUIRE(w.destroyedThisTick().size() == 1);
    CHECK(w.destroyedThisTick()[0] == a);
    w.clearTickLogs();
    CHECK(w.createdThisTick().empty());
    (void)b;
}

TEST_CASE("world: resources") {
    struct Gravity {
        f32 g = 9.8f;
    };
    World w;
    CHECK(w.tryResource<Gravity>() == nullptr);
    w.emplaceResource<Gravity>(1.5f);
    CHECK(w.resource<Gravity>().g == 1.5f);
    w.emplaceResource<std::string>("hello");
    CHECK(w.resources().size() == 2);
}

TEST_CASE("world: clone is independent and gets a new id") {
    World w;
    const EntityId e = w.create();
    w.add<Position>(e, Position{1, 1});
    w.add<Dead>(e);
    w.emplaceResource<int>(7);
    w.setCurrentTick(42);
    auto c = w.clone();
    REQUIRE(c.has_value());
    CHECK(c->id() != w.id());
    CHECK(c->currentTick() == 42);
    CHECK(c->alive(e));
    CHECK(c->get<Position>(e) == Position{1, 1});
    CHECK(c->has<Dead>(e));
    CHECK(c->resource<int>() == 7);
    w.write<Position>(e).x = 5;
    CHECK(c->get<Position>(e).x == 1.0f);
    CHECK(c->validate().has_value());
}

TEST_CASE("world: clone fails cleanly with a move-only component") {
    World w;
    const EntityId e = w.create();
    w.add<Owned>(e, 3);
    auto c = w.clone();
    REQUIRE_FALSE(c.has_value());
    CHECK(ecsErrorCode(c.error()) == EcsErrorCode::NotCopyable);
    auto ce = w.cloneEntity(e);
    REQUIRE_FALSE(ce.has_value());
    CHECK(w.aliveCount() == 1); // 부분 복제 없음
}

TEST_CASE("world: cloneEntity copies every component") {
    World w;
    const EntityId e = w.create();
    w.add<Position>(e, Position{3, 4});
    w.add<Selected>(e);
    auto copy = w.cloneEntity(e);
    REQUIRE(copy.has_value());
    CHECK(*copy != e);
    CHECK(w.get<Position>(*copy) == Position{3, 4});
    CHECK(w.has<Selected>(*copy));
}

TEST_CASE("world: statistics and validate") {
    World w;
    for (int i = 0; i < 10; ++i) {
        const EntityId e = w.create();
        w.add<Position>(e);
        if (i % 2 == 0) {
            w.add<Dead>(e);
        }
    }
    const WorldStatistics s = w.statistics();
    CHECK(s.aliveEntities == 10);
    CHECK(s.components == 15);
    CHECK(s.componentPools == 2);
    REQUIRE(s.perComponent.size() == 2);
    CHECK(s.perComponent[0].stableId < s.perComponent[1].stableId);
    CHECK(w.validate().has_value());
    w.clear();
    CHECK(w.aliveCount() == 0);
    CHECK(w.validate().has_value());
}

TEST_CASE("world: const query only allows read access") {
    World w;
    const EntityId e = w.create();
    w.add<Position>(e, Position{2, 0});
    const World& cw = w;
    f32 sum = 0;
    cw.query<const Position>().each([&](const Position& p) { sum += p.x; });
    CHECK(sum == 2.0f);
}

TEST_CASE("world: move keeps the id and entities") {
    World a;
    const EntityId e = a.create();
    a.add<Health>(e);
    const WorldId id = a.id();
    World b(std::move(a));
    CHECK(b.id() == id);
    CHECK(b.has<Health>(e));
}

TEST_CASE("world: Archetype storage policy end-to-end and batch operations") {
    World w(WorldOptions{.storagePolicy = StoragePolicy::Archetype, .chunkBytes = 4096});
    CHECK(w.storagePolicy() == StoragePolicy::Archetype);

    std::vector<EntityId> entities;
    REQUIRE(w.createMany(200, entities).has_value());
    CHECK(w.addBatch<Position>(entities, Position{1.0f, 2.0f}) == 200);
    CHECK(w.addBatch<Velocity>(entities, Velocity{3.0f, 4.0f}) == 200);
    CHECK(w.count<Position>() == 200);
    CHECK(w.structuralVersion() > 0);

    w.archetypeQuery<Position, const Velocity>().each([](Position& p, const Velocity& v) {
        p.x += v.dx;
        p.y += v.dy;
    });
    CHECK(w.get<Position>(entities[0]) == Position{4.0f, 6.0f});
    CHECK(w.removeBatch<Velocity>(entities) == 200);
    CHECK(w.count<Velocity>() == 0);
    CHECK(w.validate().has_value());

    const WorldStatistics st = w.statistics();
    CHECK(st.storagePolicy == StoragePolicy::Archetype);
    CHECK(st.archetypeCount >= 3);
    CHECK(st.chunkCount >= 1);
    CHECK(st.trackedMemoryBytes > 0);
    CHECK(st.queryCacheMisses >= 1);
}

TEST_CASE("world: MemoryBudget enforces allocation cap in Archetype mode") {
    // 8 KiB 예산으로 16 KiB 청크 할당 시도 시 std::bad_alloc 발생 및 예산 추적 확인
    World w(WorldOptions{
        .storagePolicy = StoragePolicy::Archetype,
        .chunkBytes = 16 * 1024,
        .memoryBudget = MemoryBudget{.maxBytes = 8 * 1024, .enforce = true},
    });
    CHECK(w.memoryBudget().maxBytes == 8 * 1024);
    CHECK_THROWS_AS((void)w.create(), std::bad_alloc);
}
