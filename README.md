# Cytoryta

Cytoryta is a standalone C++23 Entity Component System SDK, version 0.3.0, under the MIT license.

It started as the ECS of the Genesyra (Sandbox) game and evolved into a general-purpose, data-oriented, high-performance ECS SDK supporting both Genesyra-compatible Paged Sparse-set storage (`LegacySparseSet`) and cache-friendly SoA Archetype/Chunk storage (`Archetype`), along with `TaskGraph`-based parallel system scheduling and deterministic parallel execution.

| | |
|---|---|
| Required dependency | [Axiontela](https://github.com/blackvrice/Axiontela) 0.3.0 (pinned in `cytoryta.lock.json`; `SYSTEM` or `SOURCE` mode until public 0.3.0 release assets are published) |
| Optional | Serivexa: only for the planned `Cytoryta::Serialization` module (v0.5); not linked in 0.3 |
| Modules | Base · Entity · Component · Storage · Query · World · Command · System · Scheduler · Determinism · Simulation · Diagnostics |
| Platforms | Windows x64 MSVC: built, tested (Debug, Release, ASan, Sandbox Oracle, Parallel Determinism), packaged and consumer-verified. Linux and macOS: CI configuration only, not verified on a real machine |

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
