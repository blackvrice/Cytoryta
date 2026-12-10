# Quick start

## 1. Connect it (CMake)

Copy `lib/cmake/Cytoryta/consumer/{CytorytaDependency.cmake, AxiontelaDependency.cmake}` from the package into your repository, then create a lock file. `lib/cmake/Cytoryta/consumer/cytoryta.lock.json` in the package is an example to start from.

```cmake
include(cmake/CytorytaDependency.cmake)
cytoryta_dependency(MODE PACKAGE LOCKFILE ${CMAKE_SOURCE_DIR}/cytoryta.lock.json COMPONENTS World Command)
target_link_libraries(app PRIVATE Cytoryta::World Cytoryta::Command)   # or Cytoryta::Core for everything
```

In PACKAGE mode, `cytoryta_dependency`:
- downloads the exact version and platform package that the lock file pins;
- checks it against the pinned SHA-256;
- caches it.

Axiontela is resolved the same way from `sdks.Axiontela` in the same lock file.

The other modes:
- **SYSTEM** uses an SDK that is already installed (`CMAKE_PREFIX_PATH`).
- **SOURCE** builds from a checkout (`SOURCE_DIR`), for SDK development.

## 2. Code

The code below is `examples/quickstart.cpp` from the source repository.

```cpp
#include <cytoryta/command/CommandBuffer.hpp>
#include <cytoryta/world/World.hpp>

struct Position { float x = 0, y = 0; };
struct Velocity { float dx = 0, dy = 0; };
struct Frozen {};                                     // tag
template <class V> void reflect(V& v, Position& c) { v.field("x", c.x); v.field("y", c.y); }
template <class V> void reflect(V& v, Velocity& c) { v.field("dx", c.dx); v.field("dy", c.dy); }
CYTORYTA_COMPONENT(Position, "example.position", 1, cytoryta::ComponentFlags::Persistent);
CYTORYTA_COMPONENT(Velocity, "example.velocity", 1, cytoryta::ComponentFlags::Hashed);
CYTORYTA_COMPONENT(Frozen,   "example.frozen",   1, cytoryta::ComponentFlags::None);

int main() {
    cytoryta::World world;
    const cytoryta::EntityId e = world.create();
    world.add<Position>(e, Position{1, 2});
    world.add<Velocity>(e, Velocity{1, 0.5f});

    world.query<Position, const Velocity>().without<Frozen>().each([](Position& p, const Velocity& v) {
        p.x += v.dx;
        p.y += v.dy;
    });

    cytoryta::CommandBuffer commands;          // structural changes while iterating go through a buffer
    world.query<const Position>().each([&](cytoryta::EntityId id, const Position& p) {
        if (p.x > 100) commands.destroy(id);
    });
    if (auto r = commands.apply(world); !r) { /* r.error().message */ }
}
```

## 3. Fixed-tick simulation

`examples/simulation.cpp` puts the following together:
- `Scheduler` with phases and `before`/`after` ordering;
- `Simulation` (`advance(frameTime)`);
- `DeterministicRandom` (`stream(purpose, entity.index())`);
- `computeWorldHash`;
- `SystemTimingProfiler`.

The rules for getting the same result on every run are in DETERMINISM.md.
