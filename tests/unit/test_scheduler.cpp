#include <doctest/doctest.h>

#include <string>
#include <vector>

#include <cytoryta/scheduler/Scheduler.hpp>

#include "support/AssertCatcher.hpp"
#include "support/TestComponents.hpp"

using namespace cytoryta;
using namespace cytest;

namespace {
std::vector<std::string> names(Scheduler& s) {
    std::vector<std::string> out;
    for (std::string_view n : s.executionOrder()) {
        out.emplace_back(n);
    }
    return out;
}
FunctionSystem::Fn noop() {
    return [](SystemContext&) {};
}
} // namespace

TEST_CASE("scheduler: order is (phase, registration order) like Genesyra") {
    Scheduler s;
    REQUIRE(s.addSystem("late").phase(phase::LateUpdate).run(noop()).has_value());
    REQUIRE(s.addSystem("a").phase(phase::Update).run(noop()).has_value());
    REQUIRE(s.addSystem("pre").phase(phase::PreUpdate).run(noop()).has_value());
    REQUIRE(s.addSystem("b").phase(phase::Update).run(noop()).has_value());
    CHECK(names(s) == std::vector<std::string>{"pre", "a", "b", "late"});
}

TEST_CASE("scheduler: before/after constraints reorder within a phase") {
    Scheduler s;
    REQUIRE(s.addSystem("a").run(noop()).has_value());
    REQUIRE(s.addSystem("b").run(noop()).has_value());
    REQUIRE(s.addSystem("c").before("a").run(noop()).has_value());
    REQUIRE(s.addSystem("d").after("b").run(noop()).has_value());
    REQUIRE(s.buildPlan().has_value());
    // 위상 정렬 중 준비된 System 은 (phase, 등록 순서) 가 작은 것부터: 준비 {b, c} → b, c → a → d
    CHECK(names(s) == std::vector<std::string>{"b", "c", "a", "d"});
}

TEST_CASE("scheduler: cycles, cross-phase contradictions, unknown names and duplicates are errors") {
    {
        Scheduler s;
        REQUIRE(s.addSystem("a").after("b").run(noop()).has_value());
        REQUIRE(s.addSystem("b").after("a").run(noop()).has_value());
        auto r = s.buildPlan();
        REQUIRE_FALSE(r.has_value());
        CHECK(ecsErrorCode(r.error()) == EcsErrorCode::DependencyCycle);
    }
    {
        Scheduler s;
        REQUIRE(s.addSystem("early").phase(phase::PreUpdate).after("late").run(noop()).has_value());
        REQUIRE(s.addSystem("late").phase(phase::PostUpdate).run(noop()).has_value());
        auto r = s.buildPlan();
        REQUIRE_FALSE(r.has_value());
        CHECK(ecsErrorCode(r.error()) == EcsErrorCode::DependencyCycle);
    }
    {
        Scheduler s;
        REQUIRE(s.addSystem("a").after("ghost").run(noop()).has_value());
        auto r = s.buildPlan();
        REQUIRE_FALSE(r.has_value());
        CHECK(ecsErrorCode(r.error()) == EcsErrorCode::UnknownSystem);
    }
    {
        Scheduler s;
        REQUIRE(s.addSystem("a").run(noop()).has_value());
        auto r = s.addSystem("a").run(noop());
        REQUIRE_FALSE(r.has_value());
        CHECK(ecsErrorCode(r.error()) == EcsErrorCode::DuplicateSystem);
    }
}

TEST_CASE("scheduler: commands apply after all systems by default (Genesyra)") {
    World w;
    Scheduler s;
    usize seenByLater = 99;
    REQUIRE(s.addSystem("spawn").phase(phase::Update).run([](SystemContext& ctx) {
        ctx.commands.add(ctx.commands.create(), Health{});
    }).has_value());
    REQUIRE(s.addSystem("count").phase(phase::PostUpdate).run([&](SystemContext& ctx) {
        seenByLater = ctx.world.count<Health>();
    }).has_value());
    auto r = s.update(w, RunInfo{.tick = 1});
    REQUIRE(r.has_value());
    CHECK(r->created == 1);
    CHECK(seenByLater == 0);
    CHECK(w.count<Health>() == 1);
}

TEST_CASE("scheduler: AfterEachPhase and AfterEachSystem make commands visible sooner") {
    for (const auto policy : {CommandApplyPolicy::AfterEachPhase, CommandApplyPolicy::AfterEachSystem}) {
        World w;
        Scheduler s;
        s.setCommandApplyPolicy(policy);
        usize nextPhase = 99;
        usize samePhase = 99;
        REQUIRE(s.addSystem("spawn").phase(phase::Update).run([](SystemContext& ctx) {
            ctx.commands.add(ctx.commands.create(), Health{});
        }).has_value());
        REQUIRE(s.addSystem("same").phase(phase::Update).run([&](SystemContext& ctx) {
            samePhase = ctx.world.count<Health>();
        }).has_value());
        REQUIRE(s.addSystem("next").phase(phase::PostUpdate).run([&](SystemContext& ctx) {
            nextPhase = ctx.world.count<Health>();
        }).has_value());
        auto r = s.update(w, RunInfo{.tick = 1});
        REQUIRE(r.has_value());
        CHECK(nextPhase == 1);
        CHECK(samePhase == (policy == CommandApplyPolicy::AfterEachSystem ? 1u : 0u));
    }
}

TEST_CASE("scheduler: disabled systems and runIf are skipped and counted") {
    World w;
    Scheduler s;
    int runs = 0;
    REQUIRE(s.addSystem("off").enabled(false).run([&](SystemContext&) { ++runs; }).has_value());
    REQUIRE(s.addSystem("cond").runIf([](const World& world) { return world.currentTick() % 2 == 0; }).run(
                [&](SystemContext&) { ++runs; }).has_value());
    for (Tick t = 1; t <= 4; ++t) {
        w.setCurrentTick(t);
        REQUIRE(s.update(w, RunInfo{.tick = t}).has_value());
    }
    CHECK(runs == 2);
    CHECK_FALSE(s.isEnabled("off"));
    REQUIRE(s.setEnabled("off", true).has_value());
    w.setCurrentTick(5);
    REQUIRE(s.update(w, RunInfo{.tick = 5}).has_value());
    CHECK(runs == 3);
    const SchedulerStatistics& st = s.statistics();
    REQUIRE(st.systems.size() == 2);
    CHECK(st.runs == 5);
    auto missing = s.setEnabled("ghost", true);
    REQUIRE_FALSE(missing.has_value());
    CHECK(ecsErrorCode(missing.error()) == EcsErrorCode::UnknownSystem);
}

TEST_CASE("scheduler: the structure is locked while a system runs") {
    World w;
    Scheduler s;
    bool locked = false;
    REQUIRE(s.addSystem("probe").run([&](SystemContext& ctx) { locked = ctx.world.structureLocked(); }).has_value());
    REQUIRE(s.update(w).has_value());
    CHECK(locked);
    CHECK_FALSE(w.structureLocked());
}

TEST_CASE("scheduler: emplace custom ISystem with initialize/shutdown") {
    struct Counter final : ISystem {
        int initialized = 0;
        int ran = 0;
        int shut = 0;
        std::string_view name() const noexcept override { return "counter"; }
        void run(SystemContext&) override { ++ran; }
        void initialize(World&) override { ++initialized; }
        void shutdown(World&) override { ++shut; }
    };
    World w;
    Scheduler s;
    auto c = s.emplace<Counter>(phase::Update);
    REQUIRE(c.has_value());
    REQUIRE(s.initialize(w).has_value());
    REQUIRE(s.update(w).has_value());
    REQUIRE(s.shutdown(w).has_value());
    CHECK((*c)->initialized == 1);
    CHECK((*c)->ran == 1);
    CHECK((*c)->shut == 1);
    CHECK(s.find("counter") == *c);
}

#if CYTORYTA_ENABLE_ASSERTS
TEST_CASE("scheduler: undeclared component access is reported in Debug builds") {
    World w;
    const EntityId e = w.create();
    w.add<Position>(e);
    w.add<Health>(e);
    Scheduler s;
    REQUIRE(s.addSystem("sneaky").read<Position>().run([&](SystemContext& ctx) {
        (void)ctx.world.tryGet<Health>(e); // Health 를 선언하지 않았다
    }).has_value());
    AssertCatcher asserts;
    REQUIRE(s.update(w).has_value());
    CHECK(asserts.fired() == 1);
}
#endif

TEST_CASE("scheduler: SystemGraph detects parallelizable systems and access hazards") {
    Scheduler s;
    REQUIRE(s.addSystem("move").read<Velocity>().write<Position>().run([](SystemContext&) {}).has_value());
    REQUIRE(s.addSystem("heal").write<Health>().run([](SystemContext&) {}).has_value());
    REQUIRE(s.addSystem("audit_pos").read<Position>().run([](SystemContext&) {}).has_value());

    REQUIRE(s.buildPlan().has_value());
    const SystemGraph& g = s.graph();
    CHECK(g.nodeCount() == 3);
    REQUIRE(g.phases().size() == 1);
    // move 와 heal 은 충돌이 없으므로 maxParallelism >= 2
    CHECK(g.phases()[0].maxParallelism == 2);
    // move(write Position) -> audit_pos(read Position) 는 AccessHazard 간선이 있어야 함
    bool hasHazard = false;
    for (const auto& e : g.edges()) {
        if (e.fromExecutionIndex == 0 && e.toExecutionIndex == 2 && e.kind == SystemDependencyKind::AccessHazard) {
            hasHazard = true;
        }
    }
    CHECK(hasHazard);
}

TEST_CASE("scheduler: parallel execution via Axiontela TaskGraph respects hazards and cancellation") {
    World w;
    for (int i = 0; i < 200; ++i) {
        const EntityId e = w.create();
        w.add<Position>(e, Position{static_cast<f32>(i), 0.0f});
        w.add<Velocity>(e, Velocity{1.0f, 2.0f});
        w.add<Health>(e, Health{10});
    }

    Scheduler s;
    s.setExecutionPolicy(ExecutionPolicy::Parallel);
    std::atomic<int> phase1Done{0};
    REQUIRE(s.addSystem("move").read<Velocity>().write<Position>().run([&](SystemContext& ctx) {
        ctx.query<Position, const Velocity>().each([](Position& p, const Velocity& v) { p.x += v.dx; });
        phase1Done.fetch_add(1, std::memory_order_release);
    }).has_value());
    REQUIRE(s.addSystem("heal").write<Health>().run([&](SystemContext& ctx) {
        ctx.query<Health>().each([](Health& h) { h.value += 5; });
        phase1Done.fetch_add(1, std::memory_order_release);
    }).has_value());
    REQUIRE(s.addSystem("verify_after_move").read<Position>().run([&](SystemContext& ctx) {
        f32 sum = 0.0f;
        ctx.query<const Position>().each([&](const Position& p) { sum += p.x; });
        CHECK(sum > 0.0f);
    }).has_value());

    axiontela::JobSystem jobs(4);
    auto r = s.update(w, RunInfo{.tick = 1, .jobs = &jobs});
    REQUIRE(r.has_value());
    CHECK(phase1Done.load() == 2);
    CHECK(s.statistics().parallelPhases >= 1);
    CHECK(s.statistics().tasksSubmitted >= 3);
    CHECK(w.get<Health>(w.current(0)).value == 15);

    // 취소 토큰 검증
    axiontela::CancellationSource cancel;
    cancel.requestCancel();
    auto cancelled = s.update(w, RunInfo{.tick = 2, .jobs = &jobs, .cancel = cancel.token()});
    REQUIRE_FALSE(cancelled.has_value());
    CHECK(ecsErrorCode(cancelled.error()) == EcsErrorCode::Cancelled);
}
