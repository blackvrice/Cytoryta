#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <cmath>
#include <limits>
#include <vector>

#include <cytoryta/component/AccessSet.hpp>
#include <cytoryta/component/ComponentRegistry.hpp>
#include <cytoryta/component/HashVisitor.hpp>

#include "support/TestComponents.hpp"

using namespace cytoryta;
using namespace cytest;

namespace cytest {
struct Unreflected {
    int a = 0;
};
struct Nested {
    Position p{};
    std::array<i32, 3> values{};
    std::vector<u32> list;
    EntityId target{};
};
template <class V>
void reflect(V& v, Nested& c) {
    v.field("p", c.p);
    v.field("values", c.values);
    v.field("list", c.list);
    v.field("target", c.target);
}
} // namespace cytest
namespace cytest {
enum class GameHint : std::uint8_t { None = 0, PrefabRef = 6 }; // 응용 전용 힌트 (Genesyra 의 sbx::ecs::Hint 처럼)
struct AppHinted {
    std::uint64_t prefab = 0;
    f32 speed = 0;
};
template <class V>
void reflect(V& v, AppHinted& c) {
    v.field("prefab", c.prefab, GameHint::PrefabRef);
    v.field("speed", c.speed, GameHint::None, cytoryta::FieldMeta::range(0, 10));
}
} // namespace cytest
CYTORYTA_COMPONENT(cytest::AppHinted, "test.app_hinted", 1, cytoryta::ComponentFlags::Hashed);
CYTORYTA_COMPONENT(cytest::Unreflected, "test.unreflected", 1, cytoryta::ComponentFlags::Hashed);
CYTORYTA_COMPONENT(cytest::Nested, "test.nested", 1, cytoryta::ComponentFlags::Hashed);
// 다른 이름 · 같은 해시 충돌은 실제로 만들기 어렵다 — 같은 이름을 다른 타입에 붙여 stableId 충돌을 만든다
namespace cytest {
struct PositionAlias {
    f32 x = 0;
};
template <class V>
void reflect(V& v, PositionAlias& c) {
    v.field("x", c.x);
}
} // namespace cytest
CYTORYTA_COMPONENT(cytest::PositionAlias, "test.position", 1, cytoryta::ComponentFlags::None);

TEST_CASE("component: stableId is FNV-1a 64 of the name (Genesyra rule)") {
    CHECK(stableIdOf<Position> == axiontela::fnv1a64("test.position"));
    CHECK(ComponentTraits<Velocity>::kVersion == 2);
    // FNV-1a 64 의 알려진 값 (빈 문자열 = offset basis, "a")
    CHECK(stableIdFromName("") == 0xcbf29ce484222325ull);
    CHECK(stableIdFromName("a") == 0xaf63dc4c8601ec8cull);
}

TEST_CASE("component: Persistent implies Hashed unless NotHashed") {
    CHECK(hasFlag(ComponentTraits<Position>::kFlags, ComponentFlags::Hashed));
    CHECK(hasFlag(effectiveFlags(ComponentFlags::Persistent | ComponentFlags::NotHashed), ComponentFlags::Persistent));
    CHECK_FALSE(hasFlag(effectiveFlags(ComponentFlags::Persistent | ComponentFlags::NotHashed), ComponentFlags::Hashed));
    CHECK_FALSE(hasFlag(ComponentTraits<Scratch>::kFlags, ComponentFlags::Hashed));
}

TEST_CASE("component: flag bit values match Genesyra") {
    CHECK(static_cast<u32>(ComponentFlags::Replicated) == 1u);
    CHECK(static_cast<u32>(ComponentFlags::Persistent) == 2u);
    CHECK(static_cast<u32>(ComponentFlags::Hashed) == 4u);
    CHECK(static_cast<u32>(ComponentFlags::EditorVisible) == 8u);
    CHECK(static_cast<u32>(ComponentFlags::ServerOnly) == 16u);
    CHECK(static_cast<u32>(ComponentFlags::ClientOnly) == 32u);
    CHECK(static_cast<u32>(ComponentFlags::NotHashed) == 64u);
    CHECK(static_cast<u32>(ComponentFlags::Singleton) == 128u);
}

TEST_CASE("component: name rules") {
    CHECK(isValidComponentName("core.position"));
    CHECK(isValidComponentName("a.b_c.d9"));
    CHECK_FALSE(isValidComponentName("nodot"));
    CHECK_FALSE(isValidComponentName("Upper.case"));
    CHECK_FALSE(isValidComponentName(".lead"));
    CHECK_FALSE(isValidComponentName("trail."));
    CHECK_FALSE(isValidComponentName("double..dot"));
    CHECK_FALSE(isValidComponentName(std::string(129, 'a') + ".b"));
}

TEST_CASE("component: concept accepts move-only, over-aligned and non-default types; tags are detected") {
    static_assert(Component<Owned>);
    static_assert(Component<Wide>);
    static_assert(Component<NoDefault>);
    static_assert(!Component<int>); // 특수화 없음
    static_assert(kIsTagComponent<Dead>);
    static_assert(!kIsTagComponent<Position>);
    CHECK(componentTypeId<Position>() != componentTypeId<Velocity>());
    CHECK(componentTypeId<Position>() == componentTypeId<Position>());
}

TEST_CASE("registry: describes a component and its reflected fields") {
    ComponentRegistry reg;
    REQUIRE(reg.add<Position>().has_value());
    REQUIRE(reg.add<Health>().has_value());
    REQUIRE(reg.add<Dead>().has_value());
    REQUIRE(reg.add<Owned>().has_value());
    const ComponentDescriptor* d = reg.find<Position>();
    REQUIRE(d != nullptr);
    CHECK(d->name == "test.position");
    CHECK(d->size == sizeof(Position));
    CHECK(d->reflectable);
    CHECK(d->hash != nullptr);
    REQUIRE(d->fields.size() == 2);
    CHECK(d->fields[0].name == "x");
    CHECK(d->fields[0].kind == FieldKind::Float);
    const ComponentDescriptor* h = reg.find("test.health");
    REQUIRE(h != nullptr);
    REQUIRE(h->fields.size() == 1);
    CHECK(h->fields[0].kind == FieldKind::SignedInt);
    CHECK(h->fields[0].meta.hasRange);
    CHECK(h->fields[0].meta.max == 1000.0);
    CHECK(reg.find<Dead>()->tag);
    CHECK_FALSE(reg.find<Owned>()->copyable);
    // 전체 목록은 stableId 오름차순
    StableId prev = 0;
    for (const ComponentDescriptor& c : reg.all()) {
        CHECK(c.stableId > prev);
        prev = c.stableId;
    }
}

TEST_CASE("registry: rejects duplicates, stableId collisions and Hashed types without reflect") {
    ComponentRegistry reg;
    REQUIRE(reg.add<Position>().has_value());
    auto dup = reg.add<Position>();
    REQUIRE_FALSE(dup.has_value());
    CHECK(ecsErrorCode(dup.error()) == EcsErrorCode::DuplicateComponent);
    auto collide = reg.add<PositionAlias>();
    REQUIRE_FALSE(collide.has_value());
    CHECK(ecsErrorCode(collide.error()) == EcsErrorCode::StableIdCollision);
    auto unreflected = reg.add<Unreflected>();
    REQUIRE_FALSE(unreflected.has_value());
    CHECK(reg.size() == 1);
}

TEST_CASE("hash visitor: floats are quantised to 1/1024 and -0 equals +0") {
    auto hashOf = [](Position p) {
        axiontela::Fnv1a64 h;
        hashComponent(h, p);
        return h.value();
    };
    CHECK(hashOf({0.0f, 1.0f}) == hashOf({-0.0f, 1.0f}));
    CHECK(hashOf({1.0f, 2.0f}) != hashOf({2.0f, 1.0f})); // 순서가 구조
    CHECK(hashOf({1.0f, 2.0f}) == hashOf({1.0f + 1e-5f, 2.0f})); // 1/1024 보다 작은 차이
    CHECK(hashOf({std::numeric_limits<f32>::quiet_NaN(), 0}) == hashOf({std::numeric_limits<f32>::infinity(), 0}));
    // 명시 인코딩: round(1.5*1024)=1536, round(-2*1024)=-2048 를 i64 LE 로
    axiontela::Fnv1a64 expected;
    expected.i64le(1536).i64le(-2048);
    CHECK(hashOf({1.5f, -2.0f}) == expected.value());
}

TEST_CASE("hash visitor: integers widen to 64 bit and sequences are length-prefixed") {
    Nested n;
    n.p = {1.0f, 0.0f};
    n.values = {1, -2, 3};
    n.list = {7, 8};
    n.target = EntityId::make(4, 2);
    axiontela::Fnv1a64 h;
    hashComponent(h, n);
    axiontela::Fnv1a64 e;
    e.i64le(1024).i64le(0);                     // p
    e.u64le(3).i64le(1).i64le(-2).i64le(3);     // array
    e.u64le(2).u64le(7).u64le(8);               // vector
    e.u64le(EntityId::make(4, 2).raw);          // entity
    CHECK(h.value() == e.value());
}

TEST_CASE("access set: declarations, implicit read on write and conflicts") {
    AccessSet a;
    CHECK_FALSE(a.restricted);
    CHECK(a.canWrite(stableIdOf<Position>)); // 선언 없음 = 무엇이든
    a.write<Position>().read<Velocity>();
    CHECK(a.restricted);
    CHECK(a.canWrite(stableIdOf<Position>));
    CHECK(a.canRead(stableIdOf<Position>));
    CHECK(a.canRead(stableIdOf<Velocity>));
    CHECK_FALSE(a.canWrite(stableIdOf<Velocity>));
    CHECK_FALSE(a.canRead(stableIdOf<Health>));
    AccessSet b;
    b.read<Position>();
    AccessSet c;
    c.read<Velocity>();
    CHECK(a.conflictsWith(b)); // 쓰기 · 읽기
    CHECK_FALSE(a.conflictsWith(c)); // 둘 다 읽기
}

TEST_CASE("reflection: application-defined hint enums are accepted by the built-in visitors") {
    static_assert(HasReflect<AppHinted>);
    ComponentRegistry reg;
    REQUIRE(reg.add<AppHinted>().has_value());
    const ComponentDescriptor* d = reg.find<AppHinted>();
    REQUIRE(d->fields.size() == 2);
    CHECK(static_cast<int>(d->fields[0].hint) == 6);
    CHECK(d->fields[1].meta.hasRange);
    axiontela::Fnv1a64 h;
    hashComponent(h, AppHinted{42, 1.0f});
    axiontela::Fnv1a64 e;
    e.u64le(42).i64le(1024);
    CHECK(h.value() == e.value());
}
