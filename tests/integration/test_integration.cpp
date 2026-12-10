#include <doctest/doctest.h>

#include <vector>

#include "integration/SimScenario.hpp"

using namespace cytoryta;
using namespace cytest;

TEST_CASE("integration: the same seed reproduces the same hash sequence") {
    const auto a = runScenario(1234, 120, 0);
    const auto b = runScenario(1234, 120, 0);
    REQUIRE(a.size() == 120);
    CHECK(a == b);
    const auto c = runScenario(1235, 120, 0);
    CHECK(a != c);
}

TEST_CASE("integration: a cloned world continues identically (snapshot / replay)") {
    World world;
    Scheduler scheduler;
    addScenarioSystems(scheduler, 15);
    Simulation sim(world, scheduler, SimulationOptions{.worldSeed = 77});
    const ComponentRegistry reg = scenarioRegistry();
    for (int t = 0; t < 40; ++t) {
        REQUIRE(sim.step().has_value());
    }
    auto snapshot = world.clone();
    REQUIRE(snapshot.has_value());
    CHECK(*computeWorldHash(*snapshot, reg) == *computeWorldHash(world, reg));

    Scheduler scheduler2;
    addScenarioSystems(scheduler2, 15);
    Simulation sim2(*snapshot, scheduler2, SimulationOptions{.worldSeed = 77});
    sim2.restoreTick(sim.tick());
    for (int t = 0; t < 60; ++t) {
        REQUIRE(sim.step().has_value());
        REQUIRE(sim2.step().has_value());
        REQUIRE(*sim.worldHash(reg) == *sim2.worldHash(reg));
    }
    CHECK(world.validate().has_value());
    CHECK(snapshot->validate().has_value());
}

TEST_CASE("integration: entities spawn, age and die through command buffers") {
    World world;
    Scheduler scheduler;
    addScenarioSystems(scheduler, 10);
    Simulation sim(world, scheduler, SimulationOptions{.worldSeed = 5});
    usize peak = 0;
    for (int t = 0; t < 200; ++t) {
        REQUIRE(sim.step().has_value());
        peak = std::max(peak, world.aliveCount());
    }
    CHECK(world.aliveCount() > 0);
    CHECK(peak < 10 * 60); // 수명 ≤ 50 틱이므로 무한히 늘지 않는다
    const auto& cmd = sim.statistics().commands;
    CHECK(cmd.created == 2000);
    CHECK(cmd.destroyed > 0);
    CHECK(world.count<Position>() == world.aliveCount());
    CHECK(world.validate().has_value());
    // 슬롯은 재사용된다 (LIFO)
    CHECK(world.slotCount() <= peak + 10);
}

TEST_CASE("integration: change detection across ticks") {
    World world;
    Scheduler scheduler;
    const EntityId a = world.create();
    const EntityId b = world.create();
    world.add<Health>(a, Health{1});
    world.add<Health>(b, Health{1});
    REQUIRE(scheduler.addSystem("hurt").write<Health>().run([&](SystemContext& ctx) {
        if (ctx.tick % 2 == 0) {
            ctx.world.write<Health>(a).value -= 1;
        }
    }).has_value());
    std::vector<usize> changed;
    REQUIRE(scheduler.addSystem("observe").phase(phase::PostUpdate).read<Health>().run([&](SystemContext& ctx) {
        changed.push_back(ctx.query<const Health>().changedSince<Health>(ctx.tick - 1).count());
    }).has_value());
    Simulation sim(world, scheduler);
    for (int t = 0; t < 4; ++t) {
        REQUIRE(sim.step().has_value());
    }
    CHECK(changed == std::vector<usize>{0, 1, 0, 1});
}
