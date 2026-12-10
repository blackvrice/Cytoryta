# Cytoryta API (v0.1.0)

Namespace `cytoryta` (ABI inline namespace `abi_v0_1`). Headers live under `<cytoryta/<module>/...>`. CMake targets are `Cytoryta::<Module>`, or `Cytoryta::Core` for every module.
Errors are returned as `EcsResult<T>`, which is `axiontela::Result<T>` (`std::expected<T, axiontela::Error>`). `ecsErrorCode(error)` turns it back into an `EcsErrorCode`.
Functions that return a reference (such as `World::get` or `emplace`) stop with `CYTORYTA_VERIFY` when a precondition is broken. The `try*` variants return an error instead.

## Modules

| Module | Header | Contents |
|---|---|---|
| Base | `base/Types.hpp`, `Error.hpp`, `Assert.hpp`, `Limits.hpp`, `Version.hpp` | Type aliases, `EcsErrorCode`, assertions, limits, version |
| Entity | `entity/EntityId.hpp`, `EntityManager.hpp` | `EntityId` (generation 32 bits, index 32 bits), `EntityHandle`, slot management |
| Component | `component/Component.hpp`, `Reflection.hpp`, `HashVisitor.hpp`, `AccessSet.hpp`, `ComponentRegistry.hpp` | `CYTORYTA_COMPONENT`, flags, reflection, hashing, access declarations, runtime descriptors |
| Storage | `storage/ComponentPool.hpp`, `ComponentPoolTable.hpp`, `StructuralState.hpp` | Paged sparse-set pools, the pool table, the structure lock |
| Query | `query/Access.hpp`, `Query.hpp` | Access tokens and `Query<...>` |
| World | `world/World.hpp`, `WorldResources.hpp`, `WorldStatistics.hpp` | Entities, components, resources, clone, statistics |
| Command | `command/CommandBuffer.hpp` | Deferred structural changes |
| System | `system/System.hpp` | `ISystem`, `SystemContext`, `FunctionSystem`, phases |
| Scheduler | `scheduler/Scheduler.hpp` | Registration, ordering, command-apply policies, statistics |
| Determinism | `determinism/WorldHash.hpp`, `DeterministicRandom.hpp` | World hashing and seeded random streams |
| Simulation | `simulation/Simulation.hpp` | Fixed-tick runner: pause, single step, time scale |
| Diagnostics | `diagnostics/SystemTimingProfiler.hpp` | System timing and statistics text |

## Components

```cpp
struct Health { int value = 100; };
template <class V> void reflect(V& v, Health& c) { v.field("value", c.value); }
CYTORYTA_COMPONENT(Health, "game.health", 1, cytoryta::ComponentFlags::Persistent);
```

- **Names.** Lower-case letters, digits, `_` and `.`. A name must contain at least one dot, may not start or end with one, may not have two in a row, and is at most 128 bytes. `stableId = FNV-1a 64(name)` and never changes once data uses it.
- **Flags.** `Replicated=1`, `Persistent=2`, `Hashed=4`, `EditorVisible=8`, `ServerOnly=16`, `ClientOnly=32`, `NotHashed=64`, `Singleton=128`. `Persistent` implies `Hashed` unless `NotHashed` is also set.
- **Type requirements.** A component must be move-constructible and move-assignable. Default construction is optional. Empty types are tags and store no values. Over-aligned types are supported.
- **Hashed components.** A component with `Hashed` needs `reflect()` (or must be empty). `ComponentRegistry::add<T>()` rejects it otherwise.

## World

| Kind | Methods |
|---|---|
| Create | `create()` returns `kNullEntity` at the limit. `tryCreate()` returns an `EcsResult`. `createMany(n, out)` creates all or nothing. |
| Destroy | `destroy(e)`, `destroyMany(span)`, `cloneEntity(e)` |
| Liveness | `alive(e)`, `alive(EntityHandle)`, `handle(e)`, `resolve(handle)` (reports `WrongWorld` or `StaleEntity`) |
| Add | `add`/`emplace<T>(e, args...)` VERIFY. `tryAdd<T>` returns `EcsResult<T*>`. `emplaceOrReplace<T>`, `replace<T>` |
| Read | `get<T>`, `tryGet<T>`, `has<T>`, `count<T>` |
| Write | `write<T>` and `tryWrite<T>` (both stamp the changed tick), `markChanged<T>` |
| Remove | `remove<T>` |
| Query | `query<Ts...>()` and `view<Access...>()` (the Genesyra form) |
| Resources | `emplaceResource<R>(args...)`, `tryResource<R>()`, `resource<R>()` |
| Ticks | `setCurrentTick(t)`, `currentTick()`, `createdThisTick()`, `destroyedThisTick()`, `clearTickLogs()` |
| Structure | `lockStructure()`, `unlockStructure()`, `structureLocked()`, `setAccessGuard(access, who)` |
| Whole world | `clear()`, `clone()` (new `WorldId`; returns `NotCopyable` when a move-only pool holds values), `validate()`, `statistics()` |

Structural changes (create, destroy, add, remove) are refused while the structure is locked:
- the `try*` functions return `StructureLocked`;
- the others assert in Debug and do nothing.

## Query

```cpp
world.query<Position, const Velocity>()          // Position&: write, const Velocity&: read
     .with<Active>().without<Dead>()
     .changedSince<Position>(baselineTick)
     .each([](cytoryta::EntityId e, Position& p, const Velocity& v) { ... });   // the EntityId argument is optional
for (auto [e, p, v] : world.query<Position, const Velocity>()) { ... }
world.query<Position, const Velocity>().parallelEach(jobs, 1024, fn);
```

**Access tokens**

| Token | Callback argument | Notes |
|---|---|---|
| `T` or `Write<T>` | `T&` | Stamps the changed tick |
| `const T` or `Read<T>` | `const T&` | |
| `With<T>` | none | Must be present |
| `Exclude<T>` (also `Without<T>`) | none | Must be absent |
| `Optional<T>` | `const T*` | `nullptr` when absent |
| `OptionalWrite<T>` | `T*` | `nullptr` when absent |

**Iteration rules**
- **Driver.** The smallest required pool drives iteration, and results come in its dense order.
- **`each` and `parallelEach`.** Both lock the structure while they run.
- **Range-for.** It does not lock, but asserts in Debug if the driver pool changes size.
- **`parallelEach`.** The callback may change only the components of the entity it was given.

## CommandBuffer

`create()` returns a `DeferredEntity`. The other commands are `destroy(target)`, `add`/`set<T>(target, value)` and `remove<T>(target)`. `apply(world, &resolved)` returns `EcsResult<CommandApplyStats>` with the fields `created`, `destroyed`, `added`, `removed`, `cancelled`, `skipped` and `limitFailures`.

`apply` follows these rules:
- Commands run in the order they were recorded.
- A create and a destroy of the same deferred entity in one buffer cancel each other out.
- Commands whose target is dead are skipped.
- `apply` is refused while the structure is locked.

## Scheduler

```cpp
scheduler.addSystem("move").phase(cytoryta::phase::Update).write<Position>().read<Velocity>()
         .after("input").run([](cytoryta::SystemContext& ctx) { ... });
scheduler.update(world, {.tick = t, .deltaSeconds = dt, .jobs = &jobs, .profiler = &profiler});
```

- **Order.** Systems run by `(phase, registration order)`, adjusted by `before`/`after` with a topological sort. When several systems are ready at once, the smallest `(phase, id)` goes first.
- **Errors.** A cycle, or a contradiction across phases, returns `DependencyCycle`. A name that is not registered returns `UnknownSystem`.
- **Structure lock.** The World structure is locked while a system runs. In Debug, touching a component that is not in the system's `AccessSet` asserts.
- **Command apply policy.** `AfterAllSystems` (the default, Genesyra behaviour), `AfterEachPhase` or `AfterEachSystem`.

## Determinism and Simulation

- **`computeWorldHash(world, registry, options)`.** See DETERMINISM.md for the layout. `options` sets `header`, `keyOf`, `includeEntity` and `tail`.
- **`DeterministicRandom(seed).stream(purpose, key)`.** Equivalent to `CounterRng(mixSeed(mixSeed(mixSeed(seed, tick), purpose), key))`.
- **`Simulation(world, scheduler, {fixedStep, maxCatchUpTicks, worldSeed, timeScale})`.**
  - `step()`, `advance(realElapsed)`
  - `pause()`, `resume()`, `requestSteps(n)`
  - `setTimeScale()`, `restoreTick()`, `worldHash()`

## Error codes

| Code | Meaning |
|---|---|
| `InvalidEntity` | Null entity |
| `StaleEntity` | The entity is not alive |
| `WrongWorld` | The handle belongs to another world |
| `EntityLimitReached` | The entity limit was reached |
| `ComponentMissing` | The entity does not have the component |
| `ComponentAlreadyPresent` | The entity already has the component |
| `ComponentNotRegistered` | A Hashed pool is not in the `ComponentRegistry` |
| `DuplicateComponent` | The same type was registered twice |
| `StableIdCollision` | Another type uses the same stableId |
| `InvalidComponentName` | The name breaks the naming rules |
| `StructureLocked` | Structural change while the structure is locked |
| `AccessViolation` | Access to a component outside the system's `AccessSet` |
| `DuplicateSystem` | A system with this name is already registered |
| `UnknownSystem` | No system with this name |
| `DependencyCycle` | Ordering cycle, or a contradiction across phases |
| `NotCopyable` | A move-only component blocks the copy |
| `InvalidArgument` | Bad argument |
| `ValidationFailed` | `validate()` found a broken invariant |
| `MissingStableKey` | `keyOf` returned no key |
| `DuplicateStableKey` | Two entities have the same key |
