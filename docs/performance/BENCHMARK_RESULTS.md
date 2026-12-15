# Cytoryta Benchmark Results (v0.1.0 → v0.2.0 → v0.3.0)

## 측정 환경
- **OS / CPU / Compiler**: Windows x64, MSVC 19.44 (`cl.exe`), Release (`/O2 /Ob2 /fp:precise`)
- **Axiontela**: v0.1.0 (v0.1.0 기준선) → v0.3.0 (v0.2.0 / v0.3.0)
- **실행 바이너리**: `build/windows-msvc/benchmarks/Release/CytorytaBench.exe` (`repeats=5`, 중앙값 기준)

## 1. 컴포넌트 순회 성능 (50,000 엔티티, 2개 컴포넌트)

| 모드 / API | v0.1.0 | v0.2.0 | v0.3.0 | v0.1.0 대비 |
|---|---:|---:|---:|---:|
| Sparse-set `ecs.iterate` (range-for) | 3.94 ns/entity | 3.92 ns/entity | 3.91 ns/entity | 1.01x |
| Sparse-set `ecs.iterate.each` | 2.97 ns/entity | 2.96 ns/entity | 2.96–5.76 ns/entity | 동등 |
| **Archetype `archetype.each` (16 KiB)** | N/A | **1.73 ns/entity** | **1.79 ns/entity** | **2.2x 빠름** |
| **Archetype `archetype.chunk` (16 KiB SoA)** | N/A | **0.54 ns/entity** | **0.49 ns/entity** | **8.0x 빠름** |

## 2. Archetype Chunk 크기별 비교 (50,000 엔티티, 2개 컴포넌트, v0.3.0)

| Chunk 크기 | `archetype.each` | `archetype.chunk` (SoA `ChunkView`) |
|---|---:|---:|
| 4 KiB | 1.88 ns/entity | 0.67 ns/entity |
| 8 KiB | 1.80 ns/entity | 0.54 ns/entity |
| **16 KiB (기본값)** | **1.79 ns/entity** | **0.49 ns/entity** |
| 32 KiB | 1.77 ns/entity | 0.51 ns/entity |
| 64 KiB | 1.72 ns/entity | 0.50 ns/entity |

> **결론**: 16 KiB 청크가 4K/8K 대비 뚜렷한 처리량 향상을 제공하면서 32K/64K와 대등한 성능 및 더 낮은 미사용 메모리 오버헤드를 보이므로 `EcsLimits::kDefaultChunkBytes = 16 KiB`로 채택했습니다.

## 3. 멀티코어 병렬 확장성 (v0.3.0)

### 3.1 `query.parallelEach` (200,000 엔티티)

| Workers | 처리 시간 | 속도 향상 |
|---|---:|---:|
| 0 (순차) | 11.52 ns/entity | 1.00x |
| 2 | 4.13 ns/entity | 2.79x |
| 4 | 2.74 ns/entity | 4.20x |
| 27 | 1.42 ns/entity | **8.11x** |

### 3.2 `scheduler.parallel` (100,000 엔티티, 충돌 없는 4개 System, Axiontela `TaskGraph`)

| Workers | 처리 시간 | 속도 향상 |
|---|---:|---:|
| 0 (순차) | 28.18 ns/entity | 1.00x |
| 2 | 14.79 ns/entity | 1.91x |
| 4 | 10.10 ns/entity | 2.79x |
| 27 | 9.38 ns/entity | **3.00x** |

## 4. 기타 기준선 (v0.3.0)
- `ecs.churn` (50,000 엔티티, 200 ticks): **54.20 ns/op** (v0.1.0: 54.41 ns/op — 회귀 없음)
- `world.hash` (50,000 엔티티, 2개 Hashed 컴포넌트): **62.13 ns/entity** (v0.1.0: 60.20 ns/entity)
- `scheduler.update` (빈 System 20개, profiler=off): **15.55 ns/system**
