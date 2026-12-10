#pragma once
// 통합 시험용 작은 시뮬레이션: 이동 · 수명 · 무작위 생성/파괴 · 명령 버퍼 · DeterministicRandom.
// 같은 시드 · 같은 Worker 수 무관 → 같은 해시 시퀀스가 나와야 한다.

#include <vector>

#include <axiontela/task/JobSystem.hpp>

#include <cytoryta/determinism/WorldHash.hpp>
#include <cytoryta/simulation/Simulation.hpp>

#include "support/TestComponents.hpp"

namespace cytest {

struct Lifetime {
    cytoryta::u32 ticksLeft = 0;
};
template <class V>
void reflect(V& v, Lifetime& c) {
    v.field("ticksLeft", c.ticksLeft);
}

} // namespace cytest

CYTORYTA_COMPONENT(cytest::Lifetime, "test.lifetime", 1, cytoryta::ComponentFlags::Persistent);

namespace cytest {

inline constexpr cytoryta::u32 kPurposeSpawn = 1;
inline constexpr cytoryta::u32 kPurposeWander = 2;

inline cytoryta::ComponentRegistry scenarioRegistry() {
    cytoryta::ComponentRegistry reg;
    (void)reg.add<Position>();
    (void)reg.add<Velocity>();
    (void)reg.add<Health>();
    (void)reg.add<Lifetime>();
    (void)reg.add<Dead>();
    return reg;
}

// 시스템 등록. jobs 가 있으면 이동을 parallelEach 로 돌린다.
inline void addScenarioSystems(cytoryta::Scheduler& s, cytoryta::usize spawnPerTick) {
    using namespace cytoryta;
    (void)s.addSystem("spawn").phase(phase::PreUpdate).write<Position, Velocity, Lifetime, Health>().run(
        [spawnPerTick](SystemContext& ctx) {
            const auto& random = ctx.world.resource<DeterministicRandom>();
            auto rng = random.stream(kPurposeSpawn, 0);
            for (usize i = 0; i < spawnPerTick; ++i) {
                const DeferredEntity e = ctx.commands.create();
                ctx.commands.add(e, Position{rng.rangeF32(-100, 100), rng.rangeF32(-100, 100)});
                ctx.commands.add(e, Velocity{rng.rangeF32(-1, 1), rng.rangeF32(-1, 1)});
                ctx.commands.add(e, Lifetime{10 + rng.below(40)});
                ctx.commands.add(e, Health{static_cast<i32>(rng.below(100))});
            }
        });
    (void)s.addSystem("wander").phase(phase::FixedUpdate).write<Velocity>().run([](SystemContext& ctx) {
        const auto& random = ctx.world.resource<DeterministicRandom>();
        // 엔티티별 스트림 (키 = index) — 순회 순서 · 스레드와 무관
        ctx.query<Velocity>().parallelEach(ctx.jobs, 64, [&](EntityId e, Velocity& v) {
            auto rng = random.stream(kPurposeWander, e.index());
            v.dx = v.dx * 0.9f + rng.rangeF32(-0.1f, 0.1f);
            v.dy = v.dy * 0.9f + rng.rangeF32(-0.1f, 0.1f);
        });
    });
    (void)s.addSystem("move").phase(phase::Update).after("wander").read<Velocity>().write<Position>().run(
        [](SystemContext& ctx) {
            const f32 dt = static_cast<f32>(ctx.deltaSeconds);
            ctx.query<Position, const Velocity>().parallelEach(ctx.jobs, 64, [dt](Position& p, const Velocity& v) {
                p.x += v.dx * dt * 30.0f;
                p.y += v.dy * dt * 30.0f;
            });
        });
    (void)s.addSystem("age").phase(phase::PostUpdate).write<Lifetime>().run([](SystemContext& ctx) {
        ctx.query<Lifetime>().each([&](EntityId e, Lifetime& l) {
            if (l.ticksLeft == 0) {
                ctx.commands.destroy(e);
            } else {
                --l.ticksLeft;
            }
        });
    });
}

// ticks 틱을 돌리고 틱마다 WorldHash 를 모은다
inline std::vector<cytoryta::u64> runScenario(cytoryta::u64 seed, int ticks, cytoryta::u32 workers,
                                              cytoryta::usize spawnPerTick = 20) {
    using namespace cytoryta;
    World world;
    Scheduler scheduler;
    addScenarioSystems(scheduler, spawnPerTick);
    Simulation sim(world, scheduler, SimulationOptions{.worldSeed = seed});
    axiontela::JobSystem jobs(workers);
    sim.setRunInfo(workers == 0 ? nullptr : &jobs, nullptr, nullptr);
    const ComponentRegistry reg = scenarioRegistry();
    std::vector<u64> hashes;
    for (int t = 0; t < ticks; ++t) {
        if (!sim.step()) {
            return {};
        }
        auto h = sim.worldHash(reg);
        if (!h) {
            return {};
        }
        hashes.push_back(*h);
    }
    return hashes;
}

} // namespace cytest
