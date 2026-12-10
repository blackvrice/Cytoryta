# Cytoryta

Cytoryta is a standalone C++23 Entity Component System SDK, version 0.1.0, under the MIT license.

It started as the ECS of the Genesyra (Sandbox) game. That code was moved here, the game-specific parts were left behind, and the rest was generalised. Its behaviour stays identical to the original:
- entity ids;
- iteration order;
- command buffer results;
- component hashes;
- random streams.

The oracle tests compare it against the real Sandbox sources.

| | |
|---|---|
| Required dependency | [Axiontela](https://github.com/blackvrice/Axiontela) 0.1.0: binary package, version and SHA-256 pinned in `cytoryta.lock.json` |
| Optional | Serivexa: only for a future Serialization module; not linked in 0.1 |
| Modules | Base · Entity · Component · Storage · Query · World · Command · System · Scheduler · Determinism · Simulation · Diagnostics |
| Platforms | Windows x64 MSVC: built, tested and packaged. Linux and macOS: CI configuration only, not verified on a real machine |

```cpp
cytoryta::World world;
auto e = world.create();
world.add<Position>(e, {1, 2});
world.query<Position, const Velocity>().each([](Position& p, const Velocity& v) { p.x += v.dx; });
```

## Build

```bat
build.cmd --preset windows-msvc
build.cmd --build --preset windows-msvc-debug
build.cmd ctest --preset windows-msvc-debug
```

Options:

| Option | Purpose |
|---|---|
| `CYTORYTA_AXIONTELA_MODE=PACKAGE\|SYSTEM\|SOURCE` | How Axiontela is obtained |
| `CYTORYTA_BUILD_TESTS` | Build the tests |
| `CYTORYTA_BUILD_EXAMPLES` | Build the examples |
| `CYTORYTA_BUILD_BENCHMARKS` | Build the benchmarks |
| `CYTORYTA_SANDBOX_DIR=<Sandbox>` | Enables the Genesyra oracle tests and the baseline benchmark |

## Package

```bat
cmake -DPRESET=windows-msvc -P tools/package.cmake
cmake -DPACKAGE_DIR=out/packages/Cytoryta-0.1.0-windows-x64-msvc -P tools/test_consumer.cmake
```

## Documentation

| Topic | Documents |
|---|---|
| Getting started | [QUICKSTART](docs/QUICKSTART.md), [API](docs/API.md) |
| Design | [ARCHITECTURE](docs/ARCHITECTURE.md), [STORAGE_DESIGN](docs/STORAGE_DESIGN.md) |
| Runtime behaviour | [DETERMINISM](docs/DETERMINISM.md), [THREADING](docs/THREADING.md), [PERFORMANCE](docs/PERFORMANCE.md) |
| Dependencies and compatibility | [DEPENDENCIES](docs/DEPENDENCIES.md), [COMPATIBILITY](docs/COMPATIBILITY.md) |
| Moving from Genesyra | [MIGRATION](docs/MIGRATION.md), [Genesyra analysis](docs/analysis/GENESYRA_ECS_ANALYSIS.md) |
| Plans and history | [ROADMAP](docs/roadmap/ROADMAP.md), [CHANGELOG](CHANGELOG.md) |
