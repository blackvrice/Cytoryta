// 큰 규모 · 긴 실행: 불변식이 유지되는지 (성능 측정은 benchmarks/)
#include <doctest/doctest.h>

#include <vector>

#include <cytoryta/command/CommandBuffer.hpp>
#include <cytoryta/world/World.hpp>

#include "support/TestComponents.hpp"

using namespace cytoryta;
using namespace cytest;

TEST_CASE("stress: 200k entities with mixed components, churn and validation") {
    World world(WorldOptions{.reserveEntities = 200'000});
    std::vector<EntityId> alive;
    alive.reserve(200'000);
    for (u32 i = 0; i < 200'000; ++i) {
        const EntityId e = world.create();
        world.add<Position>(e, Position{static_cast<f32>(i), 0});
        if (i % 2 == 0) {
            world.add<Velocity>(e);
        }
        if (i % 5 == 0) {
            world.add<Dead>(e);
        }
        alive.push_back(e);
    }
    CHECK(world.query<const Position>().count() == 200'000);
    CHECK(world.query<const Position, const Velocity>().without<Dead>().count() == 80'000);

    u64 s = 99;
    auto next = [&](u32 n) {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<u32>((s >> 33) % n);
    };
    for (int round = 0; round < 20; ++round) {
        CommandBuffer cb;
        for (int k = 0; k < 2000; ++k) {
            const u32 i = next(static_cast<u32>(alive.size()));
            cb.destroy(alive[i]);
            alive[i] = alive.back();
            alive.pop_back();
            const DeferredEntity p = cb.create();
            cb.add(p, Position{});
            cb.add(p, Velocity{});
        }
        std::vector<EntityId> created;
        auto r = cb.apply(world, &created);
        REQUIRE(r.has_value());
        CHECK(r->created == 2000);
        CHECK(r->destroyed == 2000);
        alive.insert(alive.end(), created.begin(), created.end());
        world.clearTickLogs();
    }
    CHECK(world.aliveCount() == 200'000);
    CHECK(world.slotCount() == 200'000); // 모든 생성이 재사용 슬롯으로
    CHECK(world.validate().has_value());
    for (const EntityId e : alive) {
        REQUIRE(world.alive(e));
    }
}
