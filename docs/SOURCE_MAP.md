# Cytoryta Source Map (v0.3.0)

AI 에이전트 및 개발자가 필요한 모듈과 파일만 빠르게 탐색할 수 있도록 구성한 모듈별 소스 맵입니다.
모듈 의존성의 단일 진실원은 [cmake/CytorytaModuleGraph.cmake](../cmake/CytorytaModuleGraph.cmake)입니다.

| 모듈 | 공개 헤더 (`include/cytoryta/<mod>/`) | 구현 (`src/<mod>/`) | 핵심 책임 |
|---|---|---|---|
| **Base** | `Types.hpp`, `Error.hpp`, `Limits.hpp`, `Assert.hpp`, 생성 `Version.hpp` | `Error.cpp`, `Log.cpp` | `EcsErrorCode`, `EcsLimits`, `MemoryBudget`, `StoragePolicy`, `ExecutionPolicy`, ABI 네임스페이스 |
| **Entity** | `EntityId.hpp`, `EntityManager.hpp` | `EntityManager.cpp` | 64비트 세대형 `EntityId`, `EntityHandle`, `EntityLocation`, LIFO 슬롯 재사용, `destroyMany` |
| **Component** | `Component.hpp`, `ComponentLifecycle.hpp`, `ComponentSignature.hpp`, `ComponentRegistry.hpp`, `AccessSet.hpp`, `Reflection.hpp`, `HashVisitor.hpp` | `ComponentRegistry.cpp` | `CYTORYTA_COMPONENT`, 타입 소거 수명 테이블, `ComponentMask`(`DynamicBitSet`), `ComponentSignature`, 런타임 등록, `AccessSet` 충돌 분석 |
| **Storage** | `ComponentPool.hpp`, `ComponentPoolTable.hpp`, `ChunkStorage.hpp`, `ArchetypeStorage.hpp`, `StructuralState.hpp` | `ComponentPool.cpp`, `ArchetypeStorage.cpp` | Paged Sparse-set, SoA `ChunkStorage`/`ChunkPool`, `ArchetypeStorage` + Transition Cache, 스레드 안전 `StructuralState` |
| **Query** | `Access.hpp`, `Query.hpp`, `QueryCache.hpp`, `ArchetypeQuery.hpp` | (헤더 전용) | Sparse-set `Query` (`each`, `parallelEach`, `parallelReduce`), 증분 `QueryCache`, SoA `ArchetypeQuery` (`each`, `eachChunk`, `parallelChunks`) |
| **World** | `World.hpp`, `WorldResources.hpp`, `WorldStatistics.hpp` | `World.cpp` | `World` (`LegacySparseSet` / `Archetype` 정책), `TrackingResource`/`BudgetResource` 메모리 관리, 배치 API, `validate`/`statistics` |
| **Command** | `CommandBuffer.hpp`, `ParallelCommandBuffer.hpp` | `CommandBuffer.cpp` | 지연 구조 변경 버퍼, `mergeFrom`, `logicalOrderKey` 기반 결정론적 `ParallelCommandBuffer` |
| **System** | `System.hpp` | (헤더 전용) | `ISystem`, `FunctionSystem`, `SystemContext`, `PhaseId`, `ISystemProfiler` |
| **Scheduler** | `SystemGraph.hpp`, `Scheduler.hpp` | `Scheduler.cpp` | `SystemGraph` (Explicit + AccessHazard DAG), Axiontela `TaskGraph` 연동 병렬 스케줄러, `CancellationToken`, `TaskPriority` |
| **Determinism** | `WorldHash.hpp`, `DeterministicRandom.hpp` | `WorldHash.cpp` | 결정론적 64비트 `WorldHash` (Genesyra 호환), 엔티티별 결정론적 `CounterRng` 스트림 |
| **Simulation** | `Simulation.hpp` | `Simulation.cpp` | 고정 타임스텝 시뮬레이션 루프, 일시정지/단일 스텝/시간 배율 |
| **Diagnostics** | `SystemTimingProfiler.hpp` | `SystemTimingProfiler.cpp` | 멀티스레드 안전 `SystemTimingProfiler`, Axiontela Chrome Trace 내보내기, `formatSystemGraph` |
