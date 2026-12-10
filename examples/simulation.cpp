// 고정 틱 시뮬레이션: Scheduler (phase · before/after) + Simulation + DeterministicRandom + WorldHash + 진단
#include <cstdio>

#include <cytoryta/determinism/WorldHash.hpp>
#include <cytoryta/diagnostics/SystemTimingProfiler.hpp>
#include <cytoryta/simulation/Simulation.hpp>

struct Position {
    float x = 0;
    float y = 0;
};
struct Energy {
    int value = 0;
};
template <class V>
void reflect(V& v, Position& c) {
    v.field("x", c.x);
    v.field("y", c.y);
}
template <class V>
void reflect(V& v, Energy& c) {
    v.field("value", c.value);
}
CYTORYTA_COMPONENT(Position, "example.position", 1, cytoryta::ComponentFlags::Persistent);
CYTORYTA_COMPONENT(Energy, "example.energy", 1, cytoryta::ComponentFlags::Persistent);

namespace {
constexpr cytoryta::u32 kPurposeSpawn = 1;
constexpr cytoryta::u32 kPurposeWalk = 2;
} // namespace

int main() {
    using namespace cytoryta;
    World world;
    Scheduler scheduler;
    ComponentRegistry registry;
    (void)registry.add<Position>();
    (void)registry.add<Energy>();

    (void)scheduler.addSystem("spawn").phase(phase::PreUpdate).run([](SystemContext& ctx) {
        auto rng = ctx.world.resource<DeterministicRandom>().stream(kPurposeSpawn, 0);
        if (rng.below(4) == 0) {
            const DeferredEntity e = ctx.commands.create();
            ctx.commands.add(e, Position{rng.rangeF32(-10, 10), rng.rangeF32(-10, 10)});
            ctx.commands.add(e, Energy{static_cast<int>(5 + rng.below(20))});
        }
    });
    (void)scheduler.addSystem("walk").phase(phase::Update).write<Position>().read<Energy>().run([](SystemContext& ctx) {
        const auto& random = ctx.world.resource<DeterministicRandom>();
        ctx.query<Position, const Energy>().each([&](EntityId e, Position& p, const Energy&) {
            auto rng = random.stream(kPurposeWalk, e.index()); // 엔티티별 스트림 → 순서 무관
            p.x += rng.rangeF32(-1, 1);
            p.y += rng.rangeF32(-1, 1);
        });
    });
    (void)scheduler.addSystem("drain").phase(phase::Update).after("walk").write<Energy>().run([](SystemContext& ctx) {
        ctx.query<Energy>().each([&](EntityId e, Energy& en) {
            if (--en.value <= 0) {
                ctx.commands.destroy(e);
            }
        });
    });

    Simulation simulation(world, scheduler, SimulationOptions{.fixedStep = std::chrono::milliseconds(20), .worldSeed = 7});
    SystemTimingProfiler profiler;
    simulation.setRunInfo(nullptr, nullptr, &profiler);

    for (int frame = 0; frame < 60; ++frame) {
        // 실제 응용은 측정한 프레임 시간을 넘긴다. 여기서는 16.6 ms 고정.
        if (auto r = simulation.advance(std::chrono::microseconds(16'667)); !r) {
            std::printf("tick failed: %s\n", r.error().message.c_str());
            return 1;
        }
    }
    auto hash = simulation.worldHash(registry);
    if (!hash) {
        std::printf("hash failed: %s\n", hash.error().message.c_str());
        return 1;
    }
    std::printf("tick %llu, alive %zu, world hash %s\n", static_cast<unsigned long long>(simulation.tick()),
                world.aliveCount(), formatHash(*hash).c_str());
    std::printf("%s", formatSystemTimings(profiler).c_str());
    std::printf("%s", formatWorldStatistics(world.statistics()).c_str());
    return 0;
}
