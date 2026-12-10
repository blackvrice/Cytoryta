// 기준선 비교: Genesyra (Sandbox) ECS 와 Cytoryta 를 같은 바이너리 · 같은 컴파일 설정에서 같은 시나리오로 잰다.
//   CytorytaBenchCompareGenesyra [--quick] [--repeats N] [--json out.json]
// CYTORYTA_SANDBOX_DIR 이 설정된 빌드에서만 만들어진다.

#include <cstdio>
#include <map>
#include <string>

#include "core/ecs/EntityCommandBuffer.hpp"
#include "core/ecs/Registry.hpp"

#include "CytorytaBackend.hpp"

SBX_COMPONENT(cybench::BA, "bench.a", 1, sbx::ecs::ComponentFlags::Hashed);
SBX_COMPONENT(cybench::BB, "bench.b", 1, sbx::ecs::ComponentFlags::Hashed);
SBX_COMPONENT(cybench::BC, "bench.c", 1, sbx::ecs::ComponentFlags::None);
SBX_COMPONENT(cybench::BD, "bench.d", 1, sbx::ecs::ComponentFlags::None);

namespace cybench {

struct GenesyraBackend {
    static constexpr const char* kName = "genesyra";
    static constexpr const char* kIterateScenario = "ecs.iterate";
    using Registry = sbx::ecs::Registry;
    using Entity = sbx::ecs::EntityId;
    using Buffer = sbx::ecs::EntityCommandBuffer;

    static Entity create(Registry& r) { return r.create(); }
    template <class T>
    static void add(Registry& r, Entity e) {
        r.emplace<T>(e);
    }
    static void iterate(Registry& r, int comps, float dt) {
        using namespace sbx::ecs;
        if (comps == 1) {
            for (auto [e, a] : r.view<Write<BA>>()) {
                a.x += dt;
            }
        } else if (comps == 2) {
            for (auto [e, a, b] : r.view<Write<BA>, Read<BB>>()) {
                a.x += b.x * dt;
                a.y += b.y * dt;
            }
        } else {
            for (auto [e, a, b, c, d] : r.view<Write<BA>, Read<BB>, Read<BC>, Read<BD>>()) {
                const float k = c.x * d.y * dt;
                a.x += b.x * k;
                a.y += b.y * k;
            }
        }
    }
    static std::size_t count(Registry& r, int comps) {
        using namespace sbx::ecs;
        return comps == 1   ? r.view<Read<BA>>().count()
               : comps == 2 ? r.view<Read<BA>, Read<BB>>().count()
                            : r.view<Read<BA>, Read<BB>, Read<BC>, Read<BD>>().count();
    }
    template <class Fn>
    static void forEachEntity(Registry& r, Fn&& fn) {
        r.forEachEntityByIndex(fn);
    }
    static void destroy(Buffer& b, Entity e) { b.destroy(e); }
    static sbx::ecs::PendingEntity createDeferred(Buffer& b) { return b.createEmpty(); }
    template <class T>
    static void addDeferred(Buffer& b, sbx::ecs::PendingEntity p, T v) {
        b.emplace(p, v);
    }
    template <class T>
    static void addLive(Buffer& b, Entity e, T v) {
        b.emplace(e, v);
    }
    template <class T>
    static void removeLive(Buffer& b, Entity e) {
        b.remove<T>(e);
    }
    static void apply(Buffer& b, Registry& r, std::vector<Entity>& created) { (void)b.apply(r, &created); }
    static void clearTickLogs(Registry& r) { r.clearTickLogs(); }
};

} // namespace cybench

using namespace cybench;

int main(int argc, char** argv) {
    std::string json;
    Context ctx = parseArgs(argc, argv, &json);
    std::printf("Genesyra vs Cytoryta (repeats=%d%s)\n", ctx.repeats, ctx.quick ? ", quick" : "");
    for (const int n : sizes(ctx)) {
        for (const int comps : {1, 2, 4}) {
            iterate<GenesyraBackend>(ctx, n, comps);
            iterate<CytorytaBackend>(ctx, n, comps);
        }
    }
    for (const int n : sizes(ctx)) {
        churn<GenesyraBackend>(ctx, n);
        churn<CytorytaBackend>(ctx, n);
    }
    // 비율 표 (cytoryta / genesyra — 1 보다 작으면 Cytoryta 가 빠르다)
    std::printf("\n  %-12s %-28s %10s %10s %7s\n", "scenario", "params", "genesyra", "cytoryta", "ratio");
    std::map<std::string, double> base;
    for (const Result& r : ctx.results) {
        if (r.implementation == "genesyra") {
            base[r.scenario + "|" + r.params] = r.value;
        }
    }
    for (const Result& r : ctx.results) {
        if (r.implementation != "cytoryta") {
            continue;
        }
        const double g = base[r.scenario + "|" + r.params];
        std::printf("  %-12s %-28s %10.2f %10.2f %7.2f\n", r.scenario.c_str(), r.params.c_str(), g, r.value,
                    g > 0 ? r.value / g : 0.0);
    }
    writeJson(ctx, json);
    return 0;
}
