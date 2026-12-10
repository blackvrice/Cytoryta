#include <doctest/doctest.h>

#include <unordered_set>
#include <vector>

#include <cytoryta/entity/EntityManager.hpp>

using namespace cytoryta;

TEST_CASE("entity id: bit layout is [generation:32 | index:32] (Genesyra)") {
    const EntityId e = EntityId::make(7, 3);
    CHECK(e.raw == ((u64{3} << 32) | 7u));
    CHECK(e.index() == 7);
    CHECK(e.generation() == 3);
    CHECK(e.valid());
    CHECK_FALSE(kNullEntity.valid());
    CHECK(kNullEntity.raw == ~u64{0});
    CHECK(std::hash<EntityId>{}(e) == std::hash<EntityId>{}(EntityId::make(7, 3)));
}

TEST_CASE("entity manager: create hands out sequential indices with generation 0") {
    EntityManager m;
    for (u32 i = 0; i < 10; ++i) {
        const EntityId e = m.create();
        CHECK(e.index() == i);
        CHECK(e.generation() == 0);
        CHECK(m.alive(e));
    }
    CHECK(m.aliveCount() == 10);
    CHECK(m.slotCount() == 10);
}

TEST_CASE("entity manager: destroyed slots are reused LIFO with a bumped generation") {
    EntityManager m;
    std::vector<EntityId> e;
    for (int i = 0; i < 5; ++i) {
        e.push_back(m.create());
    }
    CHECK(m.destroy(e[1]));
    CHECK(m.destroy(e[3]));
    CHECK_FALSE(m.destroy(e[3])); // 두 번 파괴는 거부
    CHECK_FALSE(m.alive(e[1]));
    const EntityId a = m.create(); // 마지막에 해제된 3 번이 먼저
    const EntityId b = m.create();
    CHECK(a == EntityId::make(3, 1));
    CHECK(b == EntityId::make(1, 1));
    CHECK_FALSE(m.alive(e[3])); // 옛 핸들은 죽은 채로 남는다
    CHECK(m.current(3) == a);
}

TEST_CASE("entity manager: a slot whose generation is exhausted is retired") {
    EntityManager m;
    const EntityId e = m.create();
    m.debugSetGeneration(e.index(), 0xFFFF'FFFFu);
    const EntityId last = m.current(e.index());
    REQUIRE(last.generation() == 0xFFFF'FFFFu);
    CHECK(m.destroy(last));
    CHECK(m.retiredCount() == 1);
    CHECK(m.freeCount() == 0);
    const EntityId next = m.create();
    CHECK(next.index() == 1); // 퇴역한 슬롯은 다시 쓰지 않는다
}

TEST_CASE("entity manager: the alive limit rejects creation without changing state") {
    EntityManager m(3);
    std::vector<EntityId> out;
    REQUIRE(m.createMany(3, out).has_value());
    CHECK(out.size() == 3);
    CHECK_FALSE(m.create().valid());
    auto r = m.tryCreate();
    REQUIRE_FALSE(r.has_value());
    CHECK(ecsErrorCode(r.error()) == EcsErrorCode::EntityLimitReached);
    m.destroy(out[0]);
    std::vector<EntityId> more;
    auto many = m.createMany(2, more); // 전부 아니면 아무것도
    REQUIRE_FALSE(many.has_value());
    CHECK(more.empty());
    CHECK(m.aliveCount() == 2);
    CHECK(m.tryCreate().has_value());
}

TEST_CASE("entity manager: clear forgets every slot") {
    EntityManager m;
    for (int i = 0; i < 100; ++i) {
        (void)m.create();
    }
    m.clear();
    CHECK(m.aliveCount() == 0);
    CHECK(m.slotCount() == 0);
    CHECK(m.create() == EntityId::make(0, 0));
}

TEST_CASE("entity manager: random create/destroy never yields a duplicate live id") {
    EntityManager m;
    std::vector<EntityId> alive;
    std::unordered_set<u64> seen;
    u64 s = 12345;
    for (int step = 0; step < 20000; ++step) {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        if (alive.empty() || (s >> 33) % 3 != 0) {
            const EntityId e = m.create();
            CHECK(seen.insert(e.raw).second); // 같은 (index, generation) 은 다시 나오지 않는다
            alive.push_back(e);
        } else {
            const usize i = static_cast<usize>((s >> 20) % alive.size());
            CHECK(m.destroy(alive[i]));
            alive[i] = alive.back();
            alive.pop_back();
        }
    }
    CHECK(m.aliveCount() == alive.size());
    for (const EntityId e : alive) {
        CHECK(m.alive(e));
    }
}
