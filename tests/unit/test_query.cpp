// Query 모듈 단독 (World 없이 ComponentPoolTable + StructuralState 로 만든다)
#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <vector>

#include <axiontela/task/JobSystem.hpp>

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
