// 결정론: Worker 수 (0 = 호출 스레드만, 1/2/4/8/16) 와 무관하게 같은 해시 시퀀스
#include <doctest/doctest.h>

#include <cytoryta/command/ParallelCommandBuffer.hpp>
#include <cytoryta/determinism/WorldHash.hpp>
#include <cytoryta/diagnostics/SystemTimingProfiler.hpp>
#include <cytoryta/scheduler/Scheduler.hpp>

#include "integration/SimScenario.hpp"

using namespace cytoryta;
using namespace cytest;

TEST_CASE("determinism: hash sequence is independent of the worker count") {
    const auto reference = runScenario(2026, 150, 0, 40);
    REQUIRE(reference.size() == 150);
    for (const u32 workers : {1u, 2u, 4u, 8u, 16u}) {
        CAPTURE(workers);
        const auto hashes = runScenario(2026, 150, workers, 40);
        REQUIRE(hashes.size() == reference.size());
        for (usize i = 0; i < hashes.size(); ++i) {
            CAPTURE(i);
            REQUIRE(hashes[i] == reference[i]);
        }
    }
}

TEST_CASE("determinism: repeated runs with many workers are stable") {
    const auto a = runScenario(99, 80, 8, 60);
    for (int run = 0; run < 3; ++run) {
        CHECK(runScenario(99, 80, 8, 60) == a);
    }
}

TEST_CASE("determinism: parallel Scheduler + ParallelCommandBuffer + parallelReduce match across worker counts") {
    auto runParallelEcs = [](u32 workers) -> std::pair<u64, i64> {
        World w;
        ComponentRegistry reg;
        REQUIRE(reg.add<Position>().has_value());
        REQUIRE(reg.add<Velocity>().has_value());
        REQUIRE(reg.add<Health>().has_value());

        for (int i = 0; i < 400; ++i) {
            const EntityId e = w.create();
            w.add<Position>(e, Position{static_cast<f32>(i), static_cast<f32>(i % 7)});
            w.add<Velocity>(e, Velocity{0.5f, -0.25f});
            w.add<Health>(e, Health{100 + (i % 50)});
        }

        Scheduler s;
        s.setExecutionPolicy(ExecutionPolicy::Deterministic);
        s.setCommandApplyPolicy(CommandApplyPolicy::AfterEachPhase);

        // 충돌 없는 두 System 이 병렬 실행되고, 각자 CommandBuffer 에 엔티티 생성 기록
        REQUIRE(s.addSystem("integrate").phase(phase::Update).read<Velocity>().write<Position>().run(
            [](SystemContext& ctx) {
                ctx.query<Position, const Velocity>().parallelEach(ctx.jobs, 64, [](Position& p, const Velocity& v) {
                    p.x += v.dx;
                    p.y += v.dy;
                });
                if (ctx.tick % 5 == 0) {
                    auto de = ctx.commands.create();
                    ctx.commands.add(de, Position{static_cast<f32>(ctx.tick), 1.0f});
                    ctx.commands.add(de, Velocity{0.25f, 0.25f});
                }
            }).has_value());

        REQUIRE(s.addSystem("regen").phase(phase::Update).write<Health>().run([](SystemContext& ctx) {
            ParallelCommandBuffer pcmd;
            ctx.query<Health>().parallelEach(ctx.jobs, 64, [&](EntityId e, Health& h) {
                h.value += 1;
                if (e.index() < 4 && ctx.tick == 10) {
                    auto& wr = pcmd.writerFor(e.index());
                    auto spawned = wr.create();
                    wr.add(spawned, Health{77});
                }
            });
            pcmd.mergeInto(ctx.commands);
        }).has_value());

        axiontela::JobSystem jobs(workers);
        SystemTimingProfiler profiler;
        for (Tick t = 1; t <= 20; ++t) {
            w.setCurrentTick(t);
            w.clearTickLogs();
            REQUIRE(s.update(w, RunInfo{.tick = t, .jobs = workers == 0 ? nullptr : &jobs, .profiler = &profiler})
                        .has_value());
        }
        const i64 healthSum = w.query<const Health>().parallelReduce(
            workers == 0 ? nullptr : &jobs, 32, i64{0},
            [](i64& acc, const Health& h) { acc += h.value; },
            [](i64 a, i64 b) { return a + b; });
        const auto h = computeWorldHash(w, reg);
        REQUIRE(h.has_value());
        return {*h, healthSum};
    };

    const auto ref = runParallelEcs(0);
    for (const u32 workers : {1u, 2u, 4u, 8u, 16u}) {
        CAPTURE(workers);
        const auto cur = runParallelEcs(workers);
        CHECK(cur.first == ref.first);
        CHECK(cur.second == ref.second);
    }
}
