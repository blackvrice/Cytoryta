# Changelog

## 0.3.0 — 2026-12-15

Parallel ECS & Advanced Scheduler release (built on Axiontela 0.3.0).

### Added
- **System Access Analysis (`AccessSet`)**: Resource read/write declarations (`readResource`, `writeResource`), `optionalRead`/`optionalWrite`, `exclusive`, `structural`, and `externalState` flags for safe conflict analysis.
- **System Dependency Graph (`SystemGraph`)**: Combines explicit `before`/`after` constraints with automatic `AccessHazard` edges per phase, topological level calculation, and `maxParallelism` analysis.
- **Parallel System Scheduler (`Scheduler`)**: Integrates Axiontela `TaskGraph` to run conflict-free systems concurrently within each phase. Supports `ExecutionPolicy` (`Sequential`, `Parallel`, `Deterministic`, `Auto`), `TaskPriority`, and `CancellationToken`.
- **Thread-safe `StructuralState`**: Atomic structural lock counter and `thread_local` per-system Debug access guards for concurrent system execution.
- **Parallel Query (`parallelReduce`)**: Deterministic parallel reduction on `Query` powered by `axiontela::parallelReduce`.
- **Deterministic Parallel CommandBuffer (`ParallelCommandBuffer`)**: Multi-threaded command recording keyed by `logicalOrderKey` (independent of worker ID or completion order), plus `CommandBuffer::mergeFrom` with automatic `DeferredEntity` remapping.
- **Diagnostics & Profiling**: Thread-safe `SystemTimingProfiler`, Axiontela `Profiling` Chrome Trace export (`setChromeTraceEnabled`, `exportChromeTrace`), and `formatSystemGraph`.

### Verification
- Windows x64 / MSVC 19.44: Debug (21/21), Release (21/21), MSVC AddressSanitizer (20/20), Sandbox Oracle, Parallel Determinism (workers 0/1/2/4/8/16), and external consumer package verification (`find_package` + `LOCKFILE`).

## 0.2.0 — 2026-12-15

Storage & Query Enhancement release (upgraded dependency to Axiontela 0.3.0).

### Added
- **Base**: Extended `EcsErrorCode` (preserving existing enum values), `MemoryBudget`, `StoragePolicy` (`LegacySparseSet`, `Archetype`), `ExecutionPolicy`, `EcsStatistics`, and chunk size limits (`4 KiB`–`64 KiB`, default `16 KiB`).
- **Entity**: `EntityLocation`, `EntityStatistics`, optimized `destroyMany`, `capacity()`, `shrinkFreeList()`.
- **Component**: `ComponentLifecycle` (type-erased construct/move/copy/destroy/relocate respecting non-trivial, move-only, over-aligned, and tag types), `ComponentMask` (Axiontela `DynamicBitSet`), `ComponentSignature` (FNV-1a hashed), and `ComponentRegistry::registerRuntime` / `findByTypeId`.
- **Sparse-set Storage**: `shrinkToFit`, `capacity`, `usedBytes`, `mutableData`, `emplaceBatch`, `removeBatch`.
- **Archetype & Chunk Storage**: SoA `ChunkStorage` (`ChunkLayout`, `Chunk`, `ChunkPool` with recycling, `ChunkView`) and `ArchetypeStorage` (`Archetype`, `ArchetypeTransitionCache` via Axiontela `FlatMap`, atomic transitions, full move-only/over-aligned/tag support).
- **QueryCache & ArchetypeQuery**: Incremental archetype matching cache (`QueryCache`) and high-throughput SoA `ArchetypeQuery` (`each`, `eachChunk`, `parallelEach`, `parallelChunks`).
- **World**: `StoragePolicy::Archetype` mode, Axiontela `TrackingResource` & `BudgetResource` memory tracking/budget enforcement, `structuralVersion()`, `addBatch`, `removeBatch`, `shrinkStorage()`.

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
