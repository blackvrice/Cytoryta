# Threading

## Default: one thread

A `World`, a `Scheduler`, a `CommandBuffer` and a `Simulation` are not thread-safe. Use each one from a single thread.

Only one thing may run in parallel: work that a system starts **inside its own run**, such as `Query::parallelEach` or the application's own `axiontela::parallelFor`.

## parallelEach

```cpp
ctx.query<Position, const Velocity>().parallelEach(ctx.jobs, 1024, [](Position& p, const Velocity& v) { ... });
```

`parallelEach` splits the driver range into chunks and runs them on the `axiontela::JobSystem` workers and the calling thread.

- **No parallelism** when `jobs == nullptr`, when there are 0 workers, or when the range is small. It then behaves exactly like `each`.
- **Structure lock.** The World structure is locked throughout, so create, destroy, add and remove are refused.
- **What the callback may do.** It may change only the components of the entity it was given. Shared state (counters, containers, resources) must not be written. Collect results per entity, or use the system's `CommandBuffer` after the parallel section.
- **Random numbers.** Use a per-entity stream, `random.stream(purpose, e.index())`. A single shared `CounterRng` would make the result depend on thread order.

## Parallel System Scheduler (v0.3.0)

`Scheduler` builds a `SystemGraph` combining explicit `before`/`after` dependencies and `AccessSet` conflict analysis (Read/Write component & resource hazards, `exclusive` and `externalState` flags).

- Within each `PhaseId`, conflict-free systems are executed concurrently through `axiontela::TaskGraph` when `ExecutionPolicy` is `Parallel`, `Deterministic`, or `Auto` and an `axiontela::JobSystem` with workers > 0 is provided.
- `StructuralState` uses an atomic lock depth counter and `thread_local` Debug access guards so concurrent systems are validated independently.
- Commands recorded in each system's `CommandBuffer` are always applied in deterministic `executionOrder()` at the phase/tick sync point.

## ParallelCommandBuffer (v0.3.0)

When recording structural commands inside `parallelEach` / `parallelChunks`, use `ParallelCommandBuffer::writerFor(logicalOrderKey)`. Buffers are merged strictly in ascending `logicalOrderKey` order—never by worker ID or completion order—guaranteeing identical results across worker counts (0, 1, 2, 4, 8, 16).

## Tests

- **Deterministic results across worker counts.** `tests/unit/test_query.cpp` and `tests/integration/test_parallel_determinism.cpp` verify that 0, 1, 2, 4, 8 and 16 workers produce identical `WorldHash` sequences and `parallelReduce` sums.
- **AddressSanitizer (Windows MSVC).** Verified locally with `windows-msvc-asan` preset (20/20 passed).
- **ThreadSanitizer.** Configured in CI for Linux Clang (not available on Windows MSVC).
