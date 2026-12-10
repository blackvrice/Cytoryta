# Changelog

## 0.1.0 — 2026-12-10

First release. The Genesyra (Sandbox) ECS was moved out of the game and generalised.

### Modules
- **Base**: `EcsErrorCode` built on Axiontela `Result`/`Error`, assertions, limits, generated version header.
- **Entity**: `EntityId` in the Genesyra layout, LIFO slot reuse, retirement of exhausted generations, entity limit, `createMany` (all or nothing), `EntityHandle`.
- **Component**: `CYTORYTA_COMPONENT`, flags, reflection, `HashVisitor` (byte-for-byte the same as Genesyra), `AccessSet`, `ComponentRegistry`.
- **Storage**: paged sparse-set pools with a strong exception guarantee. Tag (empty) components, move-only and over-aligned types are supported, and pools can be cloned.
- **Query**: `T`, `const T`, `With`, `Exclude`, `Optional` and `OptionalWrite`. `changedSince` and `addedSince` filters. Range-for, `each` (locks the structure) and `parallelEach`.
- **World**: resources, tick logs, `clone`, `cloneEntity`, `validate`, `statistics`, and `EntityHandle` world checks.
- **Command**: `CommandBuffer` with Genesyra semantics: create/destroy cancellation, skipping dead targets, recorded order.
- **System and Scheduler**: phases, `before`/`after` ordering, three command-apply policies, `runIf`, enabling and disabling systems, and Debug access guards.
- **Determinism**: `computeWorldHash` (options can reproduce the Genesyra layout) and `DeterministicRandom`.
- **Simulation**: fixed tick built on Axiontela `FixedTimestep`, with pause, single steps and time scale.
- **Diagnostics**: `SystemTimingProfiler` and statistics text.

### Verification
- **Windows MSVC 19.44.** Debug and Release CTest pass.
- **Oracle tests.** They compare against the real Sandbox ECS sources.

### Fixed during release preparation
- `World::create` and `destroy` grew the tick-log vectors one element at a time. That made creating n entities O(n²): `ecs.churn` at 50k was 7.3 times slower than Genesyra. Growth is now geometric.
- `ComponentRegistry` reported a second type registered under an existing name as `DuplicateComponent`. It now reports `StableIdCollision`.
