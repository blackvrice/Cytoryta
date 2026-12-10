#include <doctest/doctest.h>

#include <cytoryta/system/System.hpp>

#include "support/TestComponents.hpp"

using namespace cytoryta;
using namespace cytest;

TEST_CASE("system: FunctionSystem runs with its context and declares its access") {
    World w;
    const EntityId e = w.create();
    w.add<Position>(e, Position{0, 0});
    w.add<Velocity>(e, Velocity{2, 3});
    AccessSet access;
    access.write<Position>().read<Velocity>();
    FunctionSystem move("move", access, [](SystemContext& ctx) {
        ctx.query<Position, const Velocity>().each([&](Position& p, const Velocity& v) {
            p.x += v.dx * static_cast<f32>(ctx.deltaSeconds);
            p.y += v.dy * static_cast<f32>(ctx.deltaSeconds);
        });
        ctx.commands.add(ctx.commands.create(), Health{static_cast<i32>(ctx.tick)});
    });
    CHECK(move.name() == "move");
    CHECK(move.access().canWrite(stableIdOf<Position>));
    CHECK_FALSE(move.access().canWrite(stableIdOf<Velocity>));

    CommandBuffer commands;
    int user = 5;
    SystemContext ctx{w, commands, 9, 0.5, nullptr, &user, move.name()};
    move.run(ctx);
    CHECK(w.get<Position>(e) == Position{1.0f, 1.5f});
    CHECK(ctx.user<int>() == 5);
    REQUIRE(commands.apply(w).has_value());
    CHECK(w.count<Health>() == 1);
}

TEST_CASE("system: phases are ordered") {
    CHECK(phase::PreUpdate < phase::FixedUpdate);
    CHECK(phase::FixedUpdate < phase::Update);
    CHECK(phase::Update < phase::PostUpdate);
    CHECK(phase::PostUpdate < phase::LateUpdate);
}
