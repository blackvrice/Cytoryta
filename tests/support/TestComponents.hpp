#pragma once
// 테스트 공용 컴포넌트. Genesyra tests/unit/ecs/TestComponents.hpp 와 같은 모양 (Position · Velocity · Health · 태그).
// 테스트 이름 규칙: "<주제>: <행동> <조건>"

#include <memory>

#include <axiontela/math/Vec2.hpp>

#include <cytoryta/component/Component.hpp>
#include <cytoryta/component/Reflection.hpp>

namespace cytest {

using cytoryta::f32;
using cytoryta::i32;
using cytoryta::u32;

struct Position {
    f32 x = 0.0f;
    f32 y = 0.0f;
    friend bool operator==(const Position&, const Position&) = default;
};
template <class V>
void reflect(V& v, Position& c) {
    v.field("x", c.x);
    v.field("y", c.y);
}

struct Velocity {
    f32 dx = 0.0f;
    f32 dy = 0.0f;
    friend bool operator==(const Velocity&, const Velocity&) = default;
};
template <class V>
void reflect(V& v, Velocity& c) {
    v.field("dx", c.dx);
    v.field("dy", c.dy);
}

struct Health {
    i32 value = 100;
    friend bool operator==(const Health&, const Health&) = default;
};
template <class V>
void reflect(V& v, Health& c) {
    v.field("value", c.value, cytoryta::Hint::None, cytoryta::FieldMeta::range(0.0, 1000.0));
}

// 해시 대상이 아닌 일시 컴포넌트
struct Scratch {
    u32 counter = 0;
};

// 태그 (빈 타입)
struct Dead {};
struct Selected {};

// 복사 불가 (move-only)
struct Owned {
    std::unique_ptr<int> value;
    Owned() = default;
    explicit Owned(int v) : value(std::make_unique<int>(v)) {}
};

// 과정렬 (over-aligned)
struct alignas(64) Wide {
    f32 lanes[16]{};
};

// 기본 생성자 없음
struct NoDefault {
    explicit NoDefault(int v) : value(v) {}
    int value;
};

struct Body {
    axiontela::Vec2 position{};
    axiontela::Vec2 velocity{};
};
template <class V>
void reflect(V& v, Body& c) {
    v.field("position", c.position);
    v.field("velocity", c.velocity);
}

} // namespace cytest

CYTORYTA_COMPONENT(cytest::Position, "test.position", 1, cytoryta::ComponentFlags::Persistent);
CYTORYTA_COMPONENT(cytest::Velocity, "test.velocity", 2, cytoryta::ComponentFlags::Hashed);
CYTORYTA_COMPONENT(cytest::Health, "test.health", 1, cytoryta::ComponentFlags::Persistent);
CYTORYTA_COMPONENT(cytest::Scratch, "test.scratch", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(cytest::Dead, "test.dead", 1, cytoryta::ComponentFlags::Hashed);
CYTORYTA_COMPONENT(cytest::Selected, "test.selected", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(cytest::Owned, "test.owned", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(cytest::Wide, "test.wide", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(cytest::NoDefault, "test.no_default", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(cytest::Body, "test.body", 1, cytoryta::ComponentFlags::Hashed);
