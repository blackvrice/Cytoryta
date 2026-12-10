#include <doctest/doctest.h>

#include <string>

#include <cytoryta/diagnostics/SystemTimingProfiler.hpp>

#include "support/TestComponents.hpp"

using namespace cytoryta;
using namespace cytest;

TEST_CASE("diagnostics: the timing profiler records every system run in execution order") {
    World w;
    Scheduler s;
    REQUIRE(s.addSystem("first").run([](SystemContext&) {}).has_value());
    REQUIRE(s.addSystem("second").run([](SystemContext& ctx) {
        for (int i = 0; i < 100; ++i) {
            ctx.commands.add(ctx.commands.create(), Health{i});
        }
    }).has_value());
    SystemTimingProfiler profiler;
    for (Tick t = 1; t <= 3; ++t) {
        REQUIRE(s.update(w, RunInfo{.tick = t, .profiler = &profiler}).has_value());
    }
    REQUIRE(profiler.samples().size() == 2);
    CHECK(profiler.samples()[0].name == "first");
    CHECK(profiler.samples()[1].name == "second");
    CHECK(profiler.samples()[1].calls == 3);
    CHECK(profiler.samples()[1].minNanoseconds <= profiler.samples()[1].maxNanoseconds);
    CHECK(profiler.totalNanoseconds() >= 0);
    const std::string text = formatSystemTimings(profiler);
    CHECK(text.find("second") != std::string::npos);
    profiler.reset();
    CHECK(profiler.samples().empty());
}

TEST_CASE("diagnostics: unmatched end calls are ignored") {
    SystemTimingProfiler p;
    p.endSystem(3);
    CHECK(p.samples().empty());
    p.beginSystem(0, "x");
    p.endSystem(1);
    CHECK(p.samples()[0].calls == 0);
}

TEST_CASE("diagnostics: statistics are formatted") {
    World w;
    const EntityId e = w.create();
    w.add<Position>(e);
    w.add<Dead>(e);
    const std::string world = formatWorldStatistics(w.statistics());
    CHECK(world.find("test.position") != std::string::npos);
    CHECK(world.find("tag") != std::string::npos);
    Scheduler s;
    REQUIRE(s.addSystem("sys").run([](SystemContext&) {}).has_value());
    REQUIRE(s.update(w).has_value());
    const std::string sched = formatSchedulerStatistics(s.statistics());
    CHECK(sched.find("sys") != std::string::npos);
}
