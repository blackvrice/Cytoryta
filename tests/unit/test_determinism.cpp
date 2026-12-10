#include <doctest/doctest.h>

#include <optional>

#include <cytoryta/determinism/DeterministicRandom.hpp>
#include <cytoryta/determinism/WorldHash.hpp>

#include "support/TestComponents.hpp"

using namespace cytoryta;
using namespace cytest;

namespace {
ComponentRegistry makeRegistry() {
    ComponentRegistry reg;
    REQUIRE(reg.add<Position>().has_value());
    REQUIRE(reg.add<Velocity>().has_value());
    REQUIRE(reg.add<Health>().has_value());
    REQUIRE(reg.add<Dead>().has_value());
    REQUIRE(reg.add<Scratch>().has_value());
    return reg;
}
} // namespace

TEST_CASE("world hash: identical worlds hash equal, any hashed change differs") {
    const ComponentRegistry reg = makeRegistry();
    auto build = [](f32 x) {
        World w;
        const EntityId a = w.create();
        w.add<Position>(a, Position{x, 2});
        w.add<Health>(a, Health{50});
        const EntityId b = w.create();
        w.add<Velocity>(b, Velocity{1, 1});
        w.add<Dead>(b);
        return w;
    };
    World w1 = build(1);
    World w2 = build(1);
    World w3 = build(1.5f);
    const u64 h1 = *computeWorldHash(w1, reg);
    CHECK(h1 == *computeWorldHash(w2, reg));
    CHECK(h1 != *computeWorldHash(w3, reg));
    // Hashed 가 아닌 컴포넌트는 해시에 들어가지 않는다
    w2.add<Scratch>(w2.current(0), Scratch{77});
    CHECK(h1 == *computeWorldHash(w2, reg));
    // 틱은 기본 머리에 들어간다
    w2.setCurrentTick(1);
    CHECK(h1 != *computeWorldHash(w2, reg));
}

TEST_CASE("world hash: insertion order of components does not matter") {
    const ComponentRegistry reg = makeRegistry();
    World a;
    World b;
    const EntityId ea = a.create();
    const EntityId eb = b.create();
    a.add<Position>(ea, Position{1, 1});
    a.add<Health>(ea, Health{3});
    b.add<Health>(eb, Health{3});
    b.add<Position>(eb, Position{1, 1});
    CHECK(*computeWorldHash(a, reg) == *computeWorldHash(b, reg));
}

TEST_CASE("world hash: the documented byte layout") {
    const ComponentRegistry reg = makeRegistry();
    World w;
    w.setCurrentTick(5);
    const EntityId e = w.create();
    w.add<Health>(e, Health{3});
    axiontela::Fnv1a64 h;
    h.string("CYTWH").u64le(kWorldHashFormatVersion).u64le(5);
    h.u64le(1);                                // 엔티티 수
    h.u64le(e.index());                        // 기본 키 = index
    h.u64le(stableIdOf<Health>).u64le(1);      // stableId, version
    h.i64le(3);                                // 필드
    h.u64le(kWorldHashEntityEndMarker);
    CHECK(*computeWorldHash(w, reg) == h.value());
}

TEST_CASE("world hash: custom keys, missing and duplicate keys") {
    const ComponentRegistry reg = makeRegistry();
    World w;
    const EntityId a = w.create();
    const EntityId b = w.create();
    w.add<Health>(a);
    w.add<Health>(b);
    std::optional<u64> keys[2] = {20, 10};
    WorldHashOptions opt;
    opt.keyOf = [&](const World&, EntityId e) { return keys[e.index()]; };
    auto byKey = computeEntityHashes(w, reg, opt);
    REQUIRE(byKey.has_value());
    REQUIRE(byKey->size() == 2);
    CHECK((*byKey)[0].key == 10);
    CHECK((*byKey)[0].entity == b);
    keys[0] = std::nullopt;
    auto missing = computeWorldHash(w, reg, opt);
    REQUIRE_FALSE(missing.has_value());
    CHECK(ecsErrorCode(missing.error()) == EcsErrorCode::MissingStableKey);
    keys[0] = 10;
    auto dup = computeWorldHash(w, reg, opt);
    REQUIRE_FALSE(dup.has_value());
    CHECK(ecsErrorCode(dup.error()) == EcsErrorCode::DuplicateStableKey);
    opt.includeEntity = [&](const World&, EntityId e) { return e == a; };
    CHECK(computeWorldHash(w, reg, opt).has_value());
}

TEST_CASE("world hash: a Hashed pool missing from the registry is an error") {
    ComponentRegistry reg;
    World w;
    w.add<Health>(w.create());
    auto r = computeWorldHash(w, reg);
    REQUIRE_FALSE(r.has_value());
    CHECK(ecsErrorCode(r.error()) == EcsErrorCode::ComponentNotRegistered);
}

TEST_CASE("world hash: component hash and text format") {
    const ComponentRegistry reg = makeRegistry();
    World w;
    const EntityId e = w.create();
    w.add<Position>(e, Position{1, 0});
    auto c = computeComponentHash(w, reg, e, stableIdOf<Position>);
    REQUIRE(c.has_value());
    axiontela::Fnv1a64 h;
    hashComponent(h, Position{1, 0});
    CHECK(*c == h.value());
    const std::string text = formatHash(0x0123456789abcdefull);
    CHECK(text == "0x0123456789abcdef");
    CHECK(*parseHash("0123456789ABCDEF") == 0x0123456789abcdefull);
    CHECK(*parseHash(text) == 0x0123456789abcdefull);
    CHECK_FALSE(parseHash("xyz").has_value());
}

TEST_CASE("deterministic random: streams depend only on (seed, tick, purpose, key)") {
    DeterministicRandom r(42);
    r.setTick(7);
    auto a = r.stream(1, 100);
    auto b = r.stream(1, 100);
    CHECK(a.nextU64() == b.nextU64());
    auto c = r.stream(2, 100);
    auto d = r.stream(1, 101);
    const u64 base = r.stream(1, 100).nextU64();
    CHECK(c.nextU64() != base);
    CHECK(d.nextU64() != base);
    r.setTick(8);
    CHECK(r.stream(1, 100).nextU64() != base);
    // 정의: mixSeed(mixSeed(mixSeed(seed, tick), purpose), key)
    CounterRng expect(mixSeed(mixSeed(mixSeed(42, 7), 1), 100));
    r.setTick(7);
    CHECK(r.stream(1, 100).nextU64() == expect.nextU64());
}
