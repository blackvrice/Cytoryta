#include <doctest/doctest.h>

#include <chrono>
#include <vector>

#include <cytoryta/simulation/Simulation.hpp>

#include "support/TestComponents.hpp"

using namespace cytoryta;
using namespace cytest;
using namespace std::chrono_literals;

namespace {
struct Rig {
    World world;
    Scheduler scheduler;
    std::vector<Tick> ticks;
    std::vector<f64> deltas;

    Rig() {
        REQUIRE(scheduler.addSystem("record").run([this](SystemContext& ctx) {
            ticks.push_back(ctx.tick);
            deltas.push_back(ctx.deltaSeconds);
        }).has_value());
    }
};
} // namespace

TEST_CASE("simulation: step advances exactly one tick and installs the random resource") {
    Rig rig;
    Simulation sim(rig.world, rig.scheduler, SimulationOptions{.fixedStep = 50ms, .worldSeed = 9});
    REQUIRE(rig.world.tryResource<DeterministicRandom>() != nullptr);
    CHECK(rig.world.resource<DeterministicRandom>().worldSeed() == 9);
    REQUIRE(sim.step().has_value());
    REQUIRE(sim.step().has_value());
    CHECK(sim.tick() == 2);
    CHECK(rig.world.currentTick() == 2);
    CHECK(rig.world.resource<DeterministicRandom>().tick() == 2);
    CHECK(rig.ticks == std::vector<Tick>{1, 2});
    CHECK(rig.deltas[0] == doctest::Approx(0.05));
    CHECK(sim.statistics().steps == 2);
}

TEST_CASE("simulation: advance accumulates wall time into fixed ticks") {
    Rig rig;
    Simulation sim(rig.world, rig.scheduler, SimulationOptions{.fixedStep = 10ms, .maxCatchUpTicks = 4});
    CHECK(*sim.advance(5ms) == 0);
    CHECK(*sim.advance(6ms) == 1); // 누적 11ms
    CHECK(sim.interpolationAlpha() == doctest::Approx(0.1).epsilon(0.01));
    CHECK(*sim.advance(25ms) == 2);
    // 상한을 넘으면 남은 시간은 버린다
    CHECK(*sim.advance(1000ms) == 4);
    CHECK(sim.statistics().droppedNanoseconds > 0);
    CHECK(sim.tick() == 7);
    CHECK(*sim.advance(0ms) == 0);
}

TEST_CASE("simulation: pause stops advance; requested steps still run") {
    Rig rig;
    Simulation sim(rig.world, rig.scheduler, SimulationOptions{.fixedStep = 10ms, .maxCatchUpTicks = 2});
    sim.pause();
    CHECK(*sim.advance(100ms) == 0);
    sim.requestSteps(3);
    CHECK(*sim.advance(0ms) == 2); // 한 번에 최대 maxCatchUpTicks
    CHECK(*sim.advance(0ms) == 1);
    CHECK(sim.tick() == 3);
    sim.requestSteps(5);
    sim.resume();
    CHECK(sim.pendingSteps() == 0);
}

TEST_CASE("simulation: time scale changes tick spacing but never the fixed delta") {
    Rig rig;
    Simulation sim(rig.world, rig.scheduler, SimulationOptions{.fixedStep = 10ms});
    REQUIRE(sim.setTimeScale(2.0).has_value());
    CHECK(*sim.advance(10ms) == 2);
    for (const f64 d : rig.deltas) {
        CHECK(d == doctest::Approx(0.01));
    }
    CHECK_FALSE(sim.setTimeScale(0.0).has_value());
    CHECK_FALSE(sim.setTimeScale(-1.0).has_value());
    CHECK_FALSE(sim.setFixedTimestep(0ms).has_value());
    REQUIRE(sim.setFixedTimestep(20ms).has_value());
    CHECK(sim.fixedDeltaSeconds() == doctest::Approx(0.02));
}

TEST_CASE("simulation: restoreTick resumes numbering and the hash follows the world") {
    Rig rig;
    ComponentRegistry reg;
    REQUIRE(reg.add<Health>().has_value());
    Simulation sim(rig.world, rig.scheduler);
    rig.world.add<Health>(rig.world.create(), Health{4});
    sim.restoreTick(100);
    REQUIRE(sim.step().has_value());
    CHECK(rig.ticks.back() == 101);
    auto h = sim.worldHash(reg);
    REQUIRE(h.has_value());
    CHECK(*h == *computeWorldHash(rig.world, reg));
}

TEST_CASE("simulation: a scheduler error is reported and the tick still counts") {
    World world;
    Scheduler scheduler;
    REQUIRE(scheduler.addSystem("a").after("missing").run([](SystemContext&) {}).has_value());
    Simulation sim(world, scheduler);
    auto r = sim.step();
    REQUIRE_FALSE(r.has_value());
    CHECK(ecsErrorCode(r.error()) == EcsErrorCode::UnknownSystem);
    CHECK(sim.tick() == 1);
}
