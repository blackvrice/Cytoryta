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

## Tests

- **Deterministic results across worker counts.** `tests/unit/test_query.cpp` and `tests/integration/test_parallel_determinism.cpp` check that 0, 1, 2, 4, 8 and 16 workers give the same result.
- **ThreadSanitizer.** The CI `tsan` job runs both tests with ThreadSanitizer on Linux Clang. It has not been run locally on Windows, because MSVC has no TSan.

## Future (not in 0.1)

- A scheduler that uses `AccessSet` to run systems with no read/write conflicts in parallel.
- Per-thread command buffers.

Both are in `roadmap/ROADMAP.md`.
