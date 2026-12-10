# Determinism

## What is guaranteed

Two runs produce the same `WorldHash` sequence when all of the following are the same:
- the same Cytoryta build, from the same binary package;
- the same initial World;
- the same system registrations;
- the same commands (input);
- the same `worldSeed`.

This holds whatever the JobSystem worker count is. `tests/integration/test_parallel_determinism.cpp` checks it with workers 0, 1, 2, 4, 8 and 16.

| Item | Rule |
|---|---|
| Entity ids | Freed slots are reused LIFO, and a slot's generation goes up by 1 each time it is destroyed. A slot that reaches generation `0xFFFFFFFF` is retired. Same as Genesyra. |
| Pool order | Removal is swap-and-pop. The same sequence of operations gives the same dense order. |
| Query order | Results come in the driver pool's dense order. |
| Commands | Applied in recorded order, and buffers in system execution order. A create and a destroy of the same deferred entity cancel out, and commands on dead targets are skipped. |
| System order | `(phase, registration order)` plus `before`/`after`. Unaffected by wall-clock time or thread completion order. |
| Random numbers | `DeterministicRandom::stream(purpose, key)` depends only on `(worldSeed, tick, purpose, key)`. Using a key per entity (`entity.index()` or a save id) makes the result independent of iteration order and thread. |
| dt | `Simulation` always passes the fixed `fixedStep`. `timeScale` changes only how often ticks happen. |
| Floating point | Built with `/fp:precise` (MSVC) or `-ffp-contract=off -fno-fast-math` (GCC/Clang). Results across different compilers, CPUs or build settings are not guaranteed to match. |

## Not guaranteed (the application's responsibility)

- A system that reads the wall clock, global state, I/O or hash-map iteration order.
- `parallelEach` callbacks that write shared state, or depend on which thread finishes first.
- Bit-exact floating point across different machines and compilers.

## WorldHash layout (format 1)

```
FNV-1a 64 (Axiontela):
  header       default: string "CYTWH", u64 format(1), u64 tick           (replace with options.header)
  u64          number of entities included
  for each entity, by key ascending (default key = entity index, options.keyOf for a stable key):
      u64 key
      for each Hashed pool, by stableId ascending, that holds the entity:
          u64 stableId, u64 version, component fields (HashVisitor)
      u64 0xE0E0E0E0E0E0E0E0  (end marker)
  tail         options.tail (terrain and so on)
```

HashVisitor encodes fields as follows:
- **Floats** are encoded as `round(x × 1024)` in i64. NaN, infinity and out-of-range values become a fixed marker.
- **Integers** are widened to 64-bit little-endian.
- **Sequences** (`std::array`, `SmallVector`, `std::vector`, `FixedString`) put their length first.
- **Field names are not included**, so changing the field order changes the hash. Treat that as a version bump.

## Compatibility with Genesyra

Cytoryta can reproduce Genesyra's `computeWorldHash` byte for byte by setting the options:
- `header`: `"SBXWH"`, simVersion, tick, seed, paused;
- `keyOf`: the save id;
- `tail`: terrain and overlay.

`tests/compatibility/test_sandbox_oracle.cpp` checks this against the real Sandbox sources.
