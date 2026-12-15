# Cytoryta Development Log

## 2026-12-15 — v0.2.0 & v0.3.0 업그레이드 완료

### 1. v0.1.0 기준선 확보
- Windows x64 / MSVC 19.44 Release 빌드 및 21/21 CTest(Sandbox Oracle 포함) 통과 확인.
- 벤치마크 기준선: `ecs.iterate` (50k, 2 comps) 3.94 ns/entity, `ecs.iterate.each` 2.97 ns/entity, `ecs.churn` (50k) 54.41 ns/op.

### 2. v0.2.0 — Storage & Query Enhancement (`dev/v0.2.0`)
- Axiontela 의존성을 v0.1.0 → **v0.3.0**으로 업그레이드(로컬 검증 패키지 `SYSTEM` 모드 + `SOURCE` 모드 ASan 검증).
- `Base`, `Entity`, `Component` 확장(`ComponentLifecycle`, `ComponentMask` with `DynamicBitSet`, `ComponentSignature`, `registerRuntime`).
- Sparse-set `ComponentPool` 배치/축소 최적화(`shrinkToFit`, `emplaceBatch`, `removeBatch`, `mutableData`).
- SoA `ChunkStorage` / `ChunkPool` (재활용 풀) 및 `ArchetypeStorage` (Axiontela `FlatMap` Transition Cache, 원자적 Transition, Move-only/Over-aligned/Tag 지원) 구현.
- 증분 `QueryCache` 및 `ArchetypeQuery` (`each`, `eachChunk`, `parallelEach`, `parallelChunks`) 구현.
- `World`에 `StoragePolicy::Archetype`, `TrackingResource`/`BudgetResource` 메모리 예산 관리, 배치 API 통합.
- 검증: Debug 21/21, Release 21/21, Sandbox Oracle 통과, `Cytoryta-0.2.0-windows-x64-msvc.zip` 패키징 및 소비자 검증(`find_package` + `LOCKFILE`) 통과.

### 3. v0.3.0 — Parallel ECS & Advanced Scheduler (`dev/v0.3.0`)
- `AccessSet` 리소스/Exclusive/ExternalState 충돌 분석 확장.
- `StructuralState` 원자적 잠금 + `thread_local` AccessGuard로 멀티스레드 안전화.
- `SystemGraph` (Explicit + AccessHazard DAG) 및 Axiontela `TaskGraph` 연동 `Scheduler` 병렬 실행 구현(`ExecutionPolicy`, `TaskPriority`, `CancellationToken`).
- `CommandBuffer::mergeFrom` 및 `logicalOrderKey` 기반 결정론적 `ParallelCommandBuffer` 구현.
- `Query::parallelReduce` 추가.
- `SystemTimingProfiler` 멀티스레드 안전화 + Axiontela `Profiling` Chrome Trace 내보내기 및 `formatSystemGraph` 추가.
- 검증: Debug 21/21, Release 21/21, **MSVC AddressSanitizer 20/20**, Parallel Determinism (Worker 0/1/2/4/8/16 비트 단위 동일 WorldHash), `Cytoryta-0.3.0-windows-x64-msvc.zip` 패키징 및 소비자 검증 통과.
