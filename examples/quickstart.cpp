// docs/QUICKSTART.md 의 코드: 컴포넌트 정의 · 엔티티 · Query · CommandBuffer
#include <cstdio>

#include <cytoryta/command/CommandBuffer.hpp>
#include <cytoryta/world/World.hpp>

struct Position {
    float x = 0;
    float y = 0;
};
struct Velocity {
    float dx = 0;
    float dy = 0;
};
struct Frozen {}; // 태그 (값을 저장하지 않는다)

template <class V>
void reflect(V& v, Position& c) {
    v.field("x", c.x);
    v.field("y", c.y);
}
template <class V>
void reflect(V& v, Velocity& c) {
    v.field("dx", c.dx);
    v.field("dy", c.dy);
}

CYTORYTA_COMPONENT(Position, "example.position", 1, cytoryta::ComponentFlags::Persistent);
CYTORYTA_COMPONENT(Velocity, "example.velocity", 1, cytoryta::ComponentFlags::Hashed);
CYTORYTA_COMPONENT(Frozen, "example.frozen", 1, cytoryta::ComponentFlags::None);

int main() {
    cytoryta::World world;

    for (int i = 0; i < 5; ++i) {
        const cytoryta::EntityId e = world.create();
        world.add<Position>(e, Position{static_cast<float>(i), 0});
        world.add<Velocity>(e, Velocity{1, 0.5f});
        if (i == 2) {
            world.add<Frozen>(e);
        }
    }

    // T& = 쓰기, const T& = 읽기, without<> = 제외
    world.query<Position, const Velocity>().without<Frozen>().each([](Position& p, const Velocity& v) {
        p.x += v.dx;
        p.y += v.dy;
    });

    // 순회 중에는 구조를 바꾸지 않는다 → CommandBuffer 에 기록하고 나중에 적용
    cytoryta::CommandBuffer commands;
    world.query<const Position>().each([&](cytoryta::EntityId e, const Position& p) {
        if (p.x > 4.0f) {
            commands.destroy(e);
        }
    });
    if (auto r = commands.apply(world); !r) {
        std::printf("apply failed: %s\n", r.error().message.c_str());
        return 1;
    }

    for (auto [e, p] : world.query<const Position>()) {
        std::printf("entity %u:%u at (%.1f, %.1f)\n", e.index(), e.generation(), p.x, p.y);
    }
    std::printf("alive: %zu\n", world.aliveCount());
    return world.aliveCount() == 4 ? 0 : 1;
}
