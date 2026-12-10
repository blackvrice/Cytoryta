// Cytoryta::Core (모든 모듈) 를 링크한 소비자: Scheduler + Simulation + WorldHash 를 두 번 돌려 같은 해시인지
#include <cytoryta/determinism/WorldHash.hpp>
#include <cytoryta/diagnostics/SystemTimingProfiler.hpp>
#include <cytoryta/simulation/Simulation.hpp>

#include <cstdio>

struct Pos {
    float x = 0;
};
template <class V>
void reflect(V& v, Pos& c) {
    v.field("x", c.x);
}
CYTORYTA_COMPONENT(Pos, "consumer.pos", 1, cytoryta::ComponentFlags::Persistent);

static cytoryta::u64 run() {
    using namespace cytoryta;
    World world;
    Scheduler scheduler;
    ComponentRegistry registry;
    (void)registry.add<Pos>();
    (void)scheduler.addSystem("spawn").phase(phase::PreUpdate).run([](SystemContext& ctx) {
        auto rng = ctx.world.resource<DeterministicRandom>().stream(1, 0);
        ctx.commands.add(ctx.commands.create(), Pos{rng.rangeF32(0, 1)});
    });
    (void)scheduler.addSystem("move").write<Pos>().run([](SystemContext& ctx) {
        ctx.query<Pos>().each([&](Pos& p) { p.x += static_cast<float>(ctx.deltaSeconds); });
    });
    Simulation sim(world, scheduler, SimulationOptions{.worldSeed = 3});
    SystemTimingProfiler profiler;
    sim.setRunInfo(nullptr, nullptr, &profiler);
    for (int i = 0; i < 30; ++i) {
        if (!sim.step()) {
            return 0;
        }
    }
    auto h = sim.worldHash(registry);
    return h ? *h : 0;
}

int main() {
    const cytoryta::u64 a = run();
    const cytoryta::u64 b = run();
    std::printf("consumer_core: hash %s\n", cytoryta::formatHash(a).c_str());
    return (a != 0 && a == b) ? 0 : 1;
}
