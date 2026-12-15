// Query 모듈 단독 (World 없이 ComponentPoolTable + StructuralState 로 만든다)
#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <vector>

#include <axiontela/task/JobSystem.hpp>

#include <cytoryta/query/ArchetypeQuery.hpp>
#include <cytoryta/query/Query.hpp>

#include "support/TestComponents.hpp"

using namespace cytoryta;
using namespace cytest;

namespace {
struct Fixture {
    ComponentPoolTable pools;
    StructuralState state;
    Tick tick = 1;

    template <class... Ts>
    Query<Ts...> query() {
        return Query<Ts...>(pools, state, tick);
    }
    void add(u32 i, bool pos, bool vel, bool dead) {
        const EntityId e = EntityId::make(i, 0);
        if (pos) {
            pools.ensure<Position>().emplace(e, tick, Position{static_cast<f32>(i), 0});
        }
        if (vel) {
            pools.ensure<Velocity>().emplace(e, tick, Velocity{1, 2});
        }
        if (dead) {
            pools.ensure<Dead>().emplace(e, tick);
        }
    }
};
} // namespace

TEST_CASE("query: requires every listed component and honours Exclude") {
    Fixture f;
    f.add(0, true, true, false);
    f.add(1, true, false, false);
    f.add(2, true, true, true);
    f.add(3, false, true, false);
    std::vector<u32> seen;
    f.query<Position, const Velocity>().each([&](EntityId e, Position&, const Velocity&) { seen.push_back(e.index()); });
    std::ranges::sort(seen);
    CHECK(seen == std::vector<u32>{0, 2});
    CHECK(f.query<Position, Exclude<Dead>>().count() == 2);
    CHECK(f.query<Position>().without<Dead>().count() == 2);
    CHECK(f.query<Position>().with<Velocity>().count() == 2);
    CHECK(f.query<const Position, With<Dead>>().count() == 1);
}

TEST_CASE("query: a missing pool yields an empty result") {
    Fixture f;
    f.add(0, true, false, false);
    CHECK(f.query<Position, Health>().empty());
    CHECK(f.query<Health>().count() == 0);
    int calls = 0;
    f.query<Health>().each([&](Health&) { ++calls; });
    CHECK(calls == 0);
}

TEST_CASE("query: optional access yields a pointer or nullptr") {
    Fixture f;
    f.add(0, true, true, false);
    f.add(1, true, false, false);
    int with = 0;
    int without = 0;
    f.query<const Position, Optional<Velocity>>().each([&](const Position&, const Velocity* v) {
        (v != nullptr ? with : without) += 1;
    });
    CHECK(with == 1);
    CHECK(without == 1);
}

TEST_CASE("query: write access stamps the changed tick, read access does not") {
    Fixture f;
    f.add(0, true, true, false);
    f.tick = 7;
    f.query<const Position, Velocity>().each([](const Position&, Velocity& v) { v.dx += 1; });
    CHECK(f.pools.find<Velocity>()->changedAt(0) == 7);
    CHECK(f.pools.find<Position>()->changedAt(0) == 1);
    CHECK(f.query<Velocity>().changedSince<Velocity>(6).count() == 1);
    CHECK(f.query<Position>().changedSince<Position>(6).count() == 0);
    CHECK(f.query<const Position>().addedSince<Position>(0).count() == 1);
    CHECK(f.query<const Position>().addedSince<Position>(1).count() == 0);
}

TEST_CASE("query: each locks the structure for the duration of the callback") {
    Fixture f;
    f.add(0, true, false, false);
    bool lockedInside = false;
    f.query<Position>().each([&](Position&) { lockedInside = f.state.locked(); });
    CHECK(lockedInside);
    CHECK_FALSE(f.state.locked());
}

TEST_CASE("query: range-for and each visit the same entities in the same order") {
    Fixture f;
    for (u32 i = 0; i < 50; ++i) {
        f.add(i, true, i % 3 != 0, i % 7 == 0);
    }
    std::vector<EntityId> a;
    std::vector<EntityId> b;
    for (auto [e, p, v] : f.query<Position, const Velocity>().without<Dead>()) {
        a.push_back(e);
        (void)p;
        (void)v;
    }
    f.query<Position, const Velocity>().without<Dead>().each([&](EntityId e, Position&, const Velocity&) { b.push_back(e); });
    CHECK(a == b);
    CHECK(a.size() == f.query<Position, const Velocity>().without<Dead>().count());
}

TEST_CASE("query: the smallest required pool drives iteration") {
    Fixture f;
    for (u32 i = 0; i < 100; ++i) {
        f.add(i, true, i < 3, false);
    }
    // 드라이버가 Velocity (3개) 면 순서는 Velocity dense 순서
    std::vector<u32> order;
    f.query<Position, Velocity>().each([&](EntityId e, Position&, Velocity&) { order.push_back(e.index()); });
    CHECK(order == std::vector<u32>{0, 1, 2});
}

TEST_CASE("query: parallelEach gives the same result for any worker count") {
    std::vector<f32> reference;
    for (const u32 workers : {0u, 1u, 2u, 4u, 8u}) {
        Fixture f;
        for (u32 i = 0; i < 20000; ++i) {
            f.add(i, true, true, false);
        }
        axiontela::JobSystem jobs(workers);
        f.query<Position, const Velocity>().parallelEach(&jobs, 256, [](Position& p, const Velocity& v) {
            p.x = p.x * 0.5f + v.dx;
            p.y += v.dy;
        });
        std::vector<f32> out;
        for (auto [e, p] : f.query<const Position>()) {
            (void)e;
            out.push_back(p.x + p.y);
        }
        if (reference.empty()) {
            reference = out;
        } else {
            CHECK(out == reference);
        }
    }
}

TEST_CASE("query: ArchetypeQuery with QueryCache, filters, chunk view, and parallelEach") {
    ArchetypeStorage storage(4096);
    QueryCache cache;
    StructuralState state;

    for (u32 i = 0; i < 1000; ++i) {
        const EntityId e = EntityId::make(i, 0);
        storage.attachEntity(e);
        storage.addComponent<Position>(e, 1, Position{static_cast<f32>(i), 0.0f});
        storage.addComponent<Velocity>(e, 1, Velocity{2.0f, 3.0f});
        if (i % 10 == 0) {
            storage.addComponent<Dead>(e, 1);
        }
        if (i % 2 == 0) {
            storage.addComponent<Health>(e, 2, Health{50});
        }
    }

    // 1) 첫 쿼리: 캐시 미스
    ArchetypeQuery<Position, const Velocity, Exclude<Dead>, Optional<Health>> q1(storage, cache, state, 3);
    CHECK(q1.count() == 900);
    CHECK(cache.statistics().misses == 1);
    CHECK(cache.statistics().hits == 0);

    // 2) 두 번째 쿼리: 캐시 히트
    usize visited = 0;
    usize withHealth = 0;
    q1.each([&](Position& p, const Velocity& v, const Health* h) {
        p.x += v.dx;
        p.y += v.dy;
        ++visited;
        if (h != nullptr) {
            ++withHealth;
        }
    });
    CHECK(visited == 900);
    CHECK(withHealth == 400); // 짝수 500 중 10의 배수(Dead) 100 제외
    CHECK(cache.statistics().hits >= 1);

    // 3) 새 Archetype 생성 시 증분 갱신 확인
    const EntityId extra = EntityId::make(2000, 0);
    storage.attachEntity(extra);
    storage.addComponent<Position>(extra, 4, Position{1.0f, 1.0f});
    storage.addComponent<Velocity>(extra, 4, Velocity{1.0f, 1.0f});
    storage.addComponent<Selected>(extra, 4);
    CHECK(q1.count() == 901);

    // 4) eachChunk 배치 접근 확인
    usize chunkEntities = 0;
    ArchetypeQuery<Position, const Velocity>(storage, cache, state, 5).eachChunk([&](ChunkView view) {
        auto pos = view.mutableColumn<Position>();
        auto vel = view.column<Velocity>();
        REQUIRE(pos.size() == vel.size());
        for (usize i = 0; i < pos.size(); ++i) {
            pos[i].x += vel[i].dx;
        }
        chunkEntities += view.count();
    });
    CHECK(chunkEntities == 1001);

    // 5) parallelEach 확인
    axiontela::JobSystem jobs(4);
    ArchetypeQuery<Position, const Velocity>(storage, cache, state, 6)
        .parallelEach(&jobs, 64, [](Position& p, const Velocity& v) { p.y += v.dy; });
    CHECK(storage.tryGet<Position>(EntityId::make(1, 0))->y == 6.0f);
}
