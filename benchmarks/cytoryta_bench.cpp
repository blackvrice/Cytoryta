// Cytoryta 벤치마크: Genesyra 와 같은 ecs.iterate · ecs.churn + Cytoryta 전용 (each · parallelEach · Scheduler · 해시)
//   CytorytaBench [--quick] [--repeats N] [--json out.json]
// 수치는 기계 · 빌드 설정에 따라 다르다. docs/PERFORMANCE.md 에 측정 환경과 함께 기록한다. Release 로 돌린다.

#include <cstdio>
#include <format>
#include <string>
#include <thread>

#include <axiontela/task/JobSystem.hpp>

#include <cytoryta/determinism/WorldHash.hpp>
#include <cytoryta/diagnostics/SystemTimingProfiler.hpp>
#include <cytoryta/scheduler/Scheduler.hpp>

#include "CytorytaBackend.hpp"

using namespace cybench;

namespace {

void parallel(Context& ctx, int n) {
    const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
    for (const unsigned workers : {0u, 2u, 4u, hw > 1 ? hw - 1 : 1u}) {
        cytoryta::World w;
        populate<CytorytaBackend>(w, n, 2);
        axiontela::JobSystem jobs(workers);
        const int passes = ctx.quick ? 2 : 40;
        const auto samples = measure(ctx.repeats, [&] {
            for (int p = 0; p < passes; ++p) {
                w.query<BA, const BB>().parallelEach(workers == 0 ? nullptr : &jobs, 4096, [](BA& a, const BB& b) {
                    // 엔티티당 일이 조금 있는 커널 (병렬 이득이 보이도록)
                    for (int k = 0; k < 16; ++k) {
                        a.x = a.x * 0.999f + b.x * 0.001f;
                        a.y = a.y * 0.999f + b.y * 0.001f;
                    }
                });
            }
            doNotOptimize(w);
        });
        const double ns = median(samples) / (static_cast<double>(passes) * n);
        ctx.results.push_back({"cytoryta", "query.parallelEach", std::format("entities={} workers={}", n, workers),
                               "ns_per_entity", ns});
        std::printf("  %-9s %-16s entities=%-6d workers=%-3u  %8.2f ns/entity\n", "cytoryta", "query.parallelEach", n,
                    workers, ns);
    }
}

// Scheduler 오버헤드: 빈 System 20 개 × 틱. 프로파일러 있을 때 · 없을 때
void scheduler(Context& ctx) {
    for (const bool profiled : {false, true}) {
        cytoryta::World w;
        cytoryta::Scheduler s;
        for (int i = 0; i < 20; ++i) {
            (void)s.addSystem(std::format("system{}", i)).phase(static_cast<cytoryta::PhaseId>(1000 * (1 + i % 5)))
                .run([](cytoryta::SystemContext&) {});
        }
        cytoryta::SystemTimingProfiler profiler;
        const int ticks = ctx.quick ? 100 : 20000;
        const auto samples = measure(ctx.repeats, [&] {
            for (int t = 0; t < ticks; ++t) {
                (void)s.update(w, cytoryta::RunInfo{.tick = static_cast<cytoryta::Tick>(t),
                                                    .profiler = profiled ? &profiler : nullptr});
            }
        });
        const double ns = median(samples) / (static_cast<double>(ticks) * 20.0);
        ctx.results.push_back({"cytoryta", "scheduler.update", std::format("systems=20 profiler={}", profiled),
                               "ns_per_system", ns});
        std::printf("  %-9s %-16s systems=20 profiler=%-5s     %8.2f ns/system\n", "cytoryta", "scheduler.update",
                    profiled ? "on" : "off", ns);
    }
}

// WorldHash: 엔티티당 Hashed 컴포넌트 2 개
void worldHash(Context& ctx, int n) {
    cytoryta::World w;
    populate<CytorytaBackend>(w, n, 2);
    cytoryta::ComponentRegistry reg;
    (void)reg.add<BA>();
    (void)reg.add<BB>();
    const int passes = ctx.quick ? 1 : (n <= 10000 ? 50 : 10);
    cytoryta::u64 h = 0;
    const auto samples = measure(ctx.repeats, [&] {
        for (int p = 0; p < passes; ++p) {
            h ^= *cytoryta::computeWorldHash(w, reg);
        }
    });
    doNotOptimize(h);
    const double ns = median(samples) / (static_cast<double>(passes) * n);
    ctx.results.push_back({"cytoryta", "world.hash", std::format("entities={} hashed=2", n), "ns_per_entity", ns});
    std::printf("  %-9s %-16s entities=%-6d hashed=2      %8.2f ns/entity\n", "cytoryta", "world.hash", n, ns);
}

// Archetype SoA 순회 및 Chunk 크기별 벤치마크
void archetypeIterate(Context& ctx, int n, cytoryta::usize chunkBytes) {
    cytoryta::World w(cytoryta::WorldOptions{
        .reserveEntities = static_cast<cytoryta::usize>(n),
        .storagePolicy = cytoryta::StoragePolicy::Archetype,
        .chunkBytes = chunkBytes,
    });
    std::vector<cytoryta::EntityId> ids;
    (void)w.createMany(static_cast<cytoryta::usize>(n), ids);
    w.addBatch<BA>(ids, BA{1.0f, 2.0f});
    w.addBatch<BB>(ids, BB{0.5f, -0.5f});

    const int passes = ctx.quick ? 5 : (n <= 10000 ? 500 : 100);
    const auto samplesEach = measure(ctx.repeats, [&] {
        for (int p = 0; p < passes; ++p) {
            w.archetypeQuery<BA, const BB>().each([](BA& a, const BB& b) {
                a.x += b.x;
                a.y += b.y;
            });
        }
        doNotOptimize(w);
    });
    const double nsEach = median(samplesEach) / (static_cast<double>(passes) * n);
    ctx.results.push_back({"cytoryta", "archetype.each",
                           std::format("entities={} chunk={}KiB", n, chunkBytes / 1024), "ns_per_entity", nsEach});
    std::printf("  %-9s %-16s entities=%-6d chunk=%2zuKiB  %8.2f ns/entity\n", "cytoryta", "archetype.each", n,
                chunkBytes / 1024, nsEach);

    const auto samplesChunk = measure(ctx.repeats, [&] {
        for (int p = 0; p < passes; ++p) {
            w.archetypeQuery<BA, const BB>().eachChunk([](cytoryta::ChunkView view) {
                auto a = view.mutableColumn<BA>();
                auto b = view.column<BB>();
                for (cytoryta::usize i = 0; i < a.size(); ++i) {
                    a[i].x += b[i].x;
                    a[i].y += b[i].y;
                }
            });
        }
        doNotOptimize(w);
    });
    const double nsChunk = median(samplesChunk) / (static_cast<double>(passes) * n);
    ctx.results.push_back({"cytoryta", "archetype.chunk",
                           std::format("entities={} chunk={}KiB", n, chunkBytes / 1024), "ns_per_entity", nsChunk});
    std::printf("  %-9s %-16s entities=%-6d chunk=%2zuKiB  %8.2f ns/entity\n", "cytoryta", "archetype.chunk", n,
                chunkBytes / 1024, nsChunk);
}

// Parallel System Scheduler 확장성 벤치마크 (충돌 없는 4개 System 병렬 실행)
void parallelScheduler(Context& ctx, int n) {
    const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
    for (const unsigned workers : {0u, 2u, 4u, hw > 1 ? hw - 1 : 1u}) {
        cytoryta::World w;
        populate<CytorytaBackend>(w, n, 4);
        cytoryta::Scheduler s;
        s.setExecutionPolicy(workers == 0 ? cytoryta::ExecutionPolicy::Sequential : cytoryta::ExecutionPolicy::Parallel);
        auto work1 = [](float& v) {
            for (int k = 0; k < 16; ++k) {
                v = v * 0.999f + 0.001f;
            }
        };
        (void)s.addSystem("sysA").write<BA>().run([&](cytoryta::SystemContext& sc) {
            sc.query<BA>().each([&](BA& a) { work1(a.x); work1(a.y); });
        });
        (void)s.addSystem("sysB").write<BB>().run([&](cytoryta::SystemContext& sc) {
            sc.query<BB>().each([&](BB& b) { work1(b.x); work1(b.y); });
        });
        (void)s.addSystem("sysC").write<BC>().run([&](cytoryta::SystemContext& sc) {
            sc.query<BC>().each([&](BC& c) { work1(c.x); });
        });
        (void)s.addSystem("sysD").write<BD>().run([&](cytoryta::SystemContext& sc) {
            sc.query<BD>().each([&](BD& d) { work1(d.y); });
        });

        axiontela::JobSystem jobs(workers);
        const int ticks = ctx.quick ? 2 : 20;
        const auto samples = measure(ctx.repeats, [&] {
            for (int t = 0; t < ticks; ++t) {
                (void)s.update(w, cytoryta::RunInfo{.tick = static_cast<cytoryta::Tick>(t),
                                                    .jobs = workers == 0 ? nullptr : &jobs});
            }
            doNotOptimize(w);
        });
        const double ns = median(samples) / (static_cast<double>(ticks) * n);
        ctx.results.push_back({"cytoryta", "scheduler.parallel", std::format("entities={} workers={}", n, workers),
                               "ns_per_entity", ns});
        std::printf("  %-9s %-16s entities=%-6d workers=%-3u  %8.2f ns/entity\n", "cytoryta", "scheduler.parallel", n,
                    workers, ns);
    }
}

} // namespace

int main(int argc, char** argv) {
    std::string json;
    Context ctx = parseArgs(argc, argv, &json);
    std::printf("Cytoryta benchmarks (repeats=%d%s)\n", ctx.repeats, ctx.quick ? ", quick" : "");
    for (const int n : sizes(ctx)) {
        for (const int comps : {1, 2, 4}) {
            iterate<CytorytaBackend>(ctx, n, comps);
            iterate<CytorytaEachBackend>(ctx, n, comps);
        }
    }
    for (const cytoryta::usize chunkKiB : {4u, 8u, 16u, 32u, 64u}) {
        archetypeIterate(ctx, ctx.quick ? 10000 : 50000, chunkKiB * 1024);
    }
    for (const int n : sizes(ctx)) {
        churn<CytorytaBackend>(ctx, n);
    }
    parallel(ctx, ctx.quick ? 10000 : 200000);
    parallelScheduler(ctx, ctx.quick ? 10000 : 100000);
    scheduler(ctx);
    for (const int n : sizes(ctx)) {
        worldHash(ctx, n);
    }
    writeJson(ctx, json);
    return 0;
}
