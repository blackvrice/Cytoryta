#pragma once
// Genesyra bench/EcsBench.cpp 의 ecs.iterate · ecs.churn 과 같은 시나리오를 구현 독립적으로 (Backend 템플릿).
// 같은 컴포넌트 모양 · 같은 반복 수 · 같은 난수 → 두 구현의 수치를 나란히 비교할 수 있다.
// (Genesyra 원본은 Vec2 필드를 쓴다. 여기서는 두 쪽에 같은 타입을 등록하려고 float 두 개로 바꿨다 — 연산량은 같다.)

#include <cstdio>
#include <cstdlib>
#include <format>
#include <vector>

#include "BenchUtil.hpp"

namespace cybench {

struct BA {
    float x = 0;
    float y = 0;
};
struct BB {
    float x = 1.f;
    float y = 2.f;
};
struct BC {
    float x = 1.f;
};
struct BD {
    float y = 2.f;
};
template <class V>
void reflect(V& vis, BA& c) {
    vis.field("x", c.x);
    vis.field("y", c.y);
}
template <class V>
void reflect(V& vis, BB& c) {
    vis.field("x", c.x);
    vis.field("y", c.y);
}
template <class V>
void reflect(V& vis, BC& c) {
    vis.field("x", c.x);
}
template <class V>
void reflect(V& vis, BD& c) {
    vis.field("y", c.y);
}

struct Lcg {
    unsigned long long s;
    unsigned below(unsigned n) {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<unsigned>((s >> 33) % n);
    }
};

template <class B>
void populate(typename B::Registry& r, int n, int comps) {
    for (int i = 0; i < n; ++i) {
        const auto e = B::create(r);
        B::template add<BA>(r, e);
        if (comps >= 2) {
            B::template add<BB>(r, e);
        }
        if (comps >= 3) {
            B::template add<BC>(r, e);
        }
        if (comps >= 4) {
            B::template add<BD>(r, e);
        }
    }
}

template <class B>
void iterate(Context& ctx, int n, int comps) {
    typename B::Registry r;
    populate<B>(r, n, comps);
    constexpr float dt = 1.f / 30.f;
    const int passes = ctx.quick ? 2 : (n <= 1000 ? 2000 : (n <= 10000 ? 200 : 40));
    const auto samples = measure(ctx.repeats, [&] {
        for (int p = 0; p < passes; ++p) {
            B::iterate(r, comps, dt);
        }
        doNotOptimize(r);
    });
    const std::size_t visited = B::count(r, comps);
    if (visited != static_cast<std::size_t>(n)) {
        std::fprintf(stderr, "ecs.iterate (%s): visited %zu != %d\n", B::kName, visited, n);
        std::abort();
    }
    const double nsPerEntity = median(samples) / (static_cast<double>(passes) * n);
    ctx.results.push_back({B::kName, B::kIterateScenario, std::format("entities={} components={}", n, comps),
                           "ns_per_entity", nsPerEntity});
    std::printf("  %-9s %-16s entities=%-6d components=%d  %8.2f ns/entity\n", B::kName, B::kIterateScenario, n, comps,
                nsPerEntity);
}

// 틱마다 생존 엔티티의 1% 파괴 + 1% 생성(2 컴포넌트) + 1% 컴포넌트 추가/제거. 명령 버퍼 경유. (Genesyra 와 같다)
template <class B>
void churn(Context& ctx, int n) {
    const int ticks = ctx.quick ? 5 : 200;
    const auto samples = measure(ctx.repeats, [&] {
        typename B::Registry r;
        populate<B>(r, n, 2);
        std::vector<typename B::Entity> alive;
        B::forEachEntity(r, [&](typename B::Entity e) { alive.push_back(e); });
        Lcg rng{12345};
        const int perTick = std::max(1, n / 100);
        for (int t = 0; t < ticks; ++t) {
            typename B::Buffer ecb;
            for (int k = 0; k < perTick; ++k) {
                const unsigned i = rng.below(static_cast<unsigned>(alive.size()));
                B::destroy(ecb, alive[i]);
                alive[i] = alive.back();
                alive.pop_back();
                const auto p = B::createDeferred(ecb);
                B::template addDeferred<BA>(ecb, p, BA{});
                B::template addDeferred<BB>(ecb, p, BB{});
                const auto other = alive[rng.below(static_cast<unsigned>(alive.size()))];
                if (rng.below(2) == 0) {
                    B::template addLive<BC>(ecb, other, BC{});
                } else {
                    B::template removeLive<BC>(ecb, other);
                }
            }
            std::vector<typename B::Entity> created;
            B::apply(ecb, r, created);
            alive.insert(alive.end(), created.begin(), created.end());
            B::clearTickLogs(r);
        }
        doNotOptimize(r);
    });
    const double opsPerRun = static_cast<double>(ticks) * std::max(1, n / 100) * 5.0;
    const double nsPerOp = median(samples) / opsPerRun;
    ctx.results.push_back({B::kName, "ecs.churn", std::format("entities={} ticks={}", n, ticks), "ns_per_op", nsPerOp});
    std::printf("  %-9s %-16s entities=%-6d ticks=%d       %8.2f ns/op (populate 포함)\n", B::kName, "ecs.churn", n,
                ticks, nsPerOp);
}

inline std::vector<int> sizes(const Context& ctx) {
    return ctx.quick ? std::vector<int>{1000} : std::vector<int>{1000, 10000, 50000};
}

} // namespace cybench
