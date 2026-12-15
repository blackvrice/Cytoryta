#include <doctest/doctest.h>

#include <vector>

#include <cytoryta/command/CommandBuffer.hpp>
#include <cytoryta/command/ParallelCommandBuffer.hpp>

#include "support/TestComponents.hpp"

using namespace cytoryta;
using namespace cytest;

TEST_CASE("command buffer: deferred create with components resolves on apply") {
    World w;
    CommandBuffer cb;
    const DeferredEntity a = cb.create();
    const DeferredEntity b = cb.create();
    cb.add(a, Position{1, 2});
    cb.add(b, Health{7});
    cb.add<Dead>(b, Dead{});
    CHECK(cb.deferredCount() == 2);
    CHECK(cb.commandCount() == 5);
    std::vector<EntityId> resolved;
    auto stats = cb.apply(w, &resolved);
    REQUIRE(stats.has_value());
    CHECK(stats->created == 2);
    CHECK(stats->added == 3);
    REQUIRE(resolved.size() == 2);
    CHECK(w.get<Position>(resolved[0]) == Position{1, 2});
    CHECK(w.get<Health>(resolved[1]).value == 7);
    CHECK(w.has<Dead>(resolved[1]));
    CHECK(cb.empty()); // apply 뒤 비워진다
}

TEST_CASE("command buffer: commands apply in recorded order") {
    World w;
    const EntityId e = w.create();
    CommandBuffer cb;
    cb.set(e, Health{1});
    cb.set(e, Health{2});
    cb.remove<Health>(e);
    cb.set(e, Health{3});
    REQUIRE(cb.apply(w).has_value());
    CHECK(w.get<Health>(e).value == 3);
}

TEST_CASE("command buffer: create followed by destroy in the same buffer cancels out") {
    World w;
    CommandBuffer cb;
    const DeferredEntity p = cb.create();
    cb.add(p, Position{});
    cb.destroy(p);
    auto stats = cb.apply(w);
    REQUIRE(stats.has_value());
    CHECK(stats->cancelled == 1);
    CHECK(stats->created == 0);
    CHECK(w.aliveCount() == 0);
    CHECK(w.slotCount() == 0); // 슬롯도 쓰지 않는다
}

TEST_CASE("command buffer: commands on dead targets are skipped") {
    World w;
    const EntityId e = w.create();
    CommandBuffer cb;
    cb.destroy(e);
    cb.add(e, Position{});
    cb.destroy(e);
    auto stats = cb.apply(w);
    REQUIRE(stats.has_value());
    CHECK(stats->destroyed == 1);
    CHECK(stats->skipped == 2);
}

TEST_CASE("command buffer: entity limit failures are counted, later commands skip") {
    World w(WorldOptions{.maxEntities = 1});
    CommandBuffer cb;
    const DeferredEntity a = cb.create();
    const DeferredEntity b = cb.create();
    cb.add(a, Health{});
    cb.add(b, Health{});
    std::vector<EntityId> resolved;
    auto stats = cb.apply(w, &resolved);
    REQUIRE(stats.has_value());
    CHECK(stats->created == 1);
    CHECK(stats->limitFailures == 1);
    CHECK(stats->skipped == 1);
    CHECK_FALSE(resolved[1].valid());
}

TEST_CASE("command buffer: apply is refused while the structure is locked") {
    World w;
    const EntityId e = w.create();
    w.add<Position>(e);
    CommandBuffer cb;
    cb.destroy(e);
    w.query<Position>().each([&](Position&) {
        auto r = cb.apply(w);
        REQUIRE_FALSE(r.has_value());
        CHECK(ecsErrorCode(r.error()) == EcsErrorCode::StructureLocked);
    });
    CHECK_FALSE(cb.empty()); // 거부되면 명령은 남는다
    REQUIRE(w.apply(cb).has_value());
    CHECK_FALSE(w.alive(e));
}

TEST_CASE("command buffer: move-only payloads") {
    World w;
    CommandBuffer cb;
    const DeferredEntity p = cb.create();
    cb.add(p, Owned{11});
    std::vector<EntityId> resolved;
    REQUIRE(cb.apply(w, &resolved).has_value());
    CHECK(*w.get<Owned>(resolved[0]).value == 11);
}

TEST_CASE("command buffer: stats accumulate") {
    CommandApplyStats a{.created = 1, .destroyed = 2};
    const CommandApplyStats b{.created = 3, .skipped = 4};
    a += b;
    CHECK(a.created == 4);
    CHECK(a.destroyed == 2);
    CHECK(a.skipped == 4);
}

TEST_CASE("command buffer: ParallelCommandBuffer merges deterministically by logicalOrderKey") {
    World w;
    ParallelCommandBuffer pcmd;
    // 역순으로 기록해도 logicalOrderKey 오름차순으로 병합되어야 한다
    for (int k = 9; k >= 0; --k) {
        CommandBuffer& writer = pcmd.writerFor(static_cast<u64>(k));
        const DeferredEntity e = writer.create();
        writer.add(e, Position{static_cast<f32>(k), 0.0f});
    }
    auto stats = pcmd.apply(w);
    REQUIRE(stats.has_value());
    CHECK(stats->created == 10);
    CHECK(w.aliveCount() == 10);
    // 슬롯 0..9 에 정확히 Position{0} .. Position{9} 가 생성되어야 함
    for (u32 i = 0; i < 10; ++i) {
        const EntityId e = w.current(i);
        REQUIRE(e.valid());
        CHECK(w.get<Position>(e).x == static_cast<f32>(i));
    }
}
