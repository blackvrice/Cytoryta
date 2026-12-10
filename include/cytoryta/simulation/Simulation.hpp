#pragma once
// 틱 기반 시뮬레이션 실행기 (Simulation 모듈). 출처: Genesyra SimulationClock (일시정지 · 단일 스텝 · 속도 규칙) 의 범용 부분.
// 실제 시간 누적은 Axiontela 의 FixedTimestep 을 그대로 쓴다. 게임 규칙 · 물리 · 렌더링은 상위 응용이 System 으로 넣는다.
//
//   cytoryta::World world;  cytoryta::Scheduler scheduler;  cytoryta::ComponentRegistry registry;
//   cytoryta::Simulation simulation(world, scheduler, {.fixedStep = std::chrono::milliseconds(24), .worldSeed = 42});
//   if (auto r = simulation.step(); !r) { ... }                  // 정확히 한 틱 (헤드리스 · 시험 · 리플레이)
//   if (auto n = simulation.advance(frameTime); !n) { ... }      // 벽시계 누적 → 0..maxCatchUpTicks 틱
//   auto hash = simulation.worldHash(registry);                   // EcsResult<u64>
//
// 틱 한 번 (step)
//   1. tick += 1, World::setCurrentTick(tick), World::clearTickLogs(), DeterministicRandom::setTick(tick)
//   2. Scheduler::update(world, {tick, fixedDeltaSeconds}) — System 실행 + 명령 적용
// 결정론 계약
//   - dt 는 고정이다 (fixedDeltaSeconds). 시간 배율 (timeScale) 은 틱 **간격** 만 바꾸고 dt 를 바꾸지 않는다 —
//     그래서 배율은 결과 · 해시에 들어가지 않는다. 측정된 벽시계 시간을 System 에 넘기지 않는다.
//   - 같은 초기 World · 같은 시드 · 같은 System 등록 · 같은 입력 (명령) 이면 같은 틱 시퀀스는 같은 WorldHash 를 만든다.
//     System 이 외부 상태 · 시계 · 비결정 부동소수 경로를 쓰면 보장하지 않는다 (docs/DETERMINISM.md).
// 일시정지: advance() 는 틱을 돌리지 않는다. requestSteps(n) 으로 일시정지 중 n 틱만 진행시킬 수 있다 (Genesyra StepSimulation).
// 스레드 안전: 없음 (한 스레드).

#include <chrono>
#include <optional>

#include <axiontela/time/FramePacer.hpp>

#include <cytoryta/base/Error.hpp>
#include <cytoryta/determinism/DeterministicRandom.hpp>
#include <cytoryta/determinism/WorldHash.hpp>
#include <cytoryta/scheduler/Scheduler.hpp>
#include <cytoryta/world/World.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

struct SimulationOptions {
    std::chrono::nanoseconds fixedStep = std::chrono::nanoseconds(33'333'333); // 30 Hz (Genesyra kTickRate)
    u32 maxCatchUpTicks = 8;      // advance() 한 번에 최대 틱 수 (죽음의 나선 방지 — 넘친 시간은 버린다)
    u64 worldSeed = 0;            // DeterministicRandom 리소스의 시드
    bool installRandom = true;    // World 에 DeterministicRandom 리소스를 넣는다 (없을 때만)
    f64 timeScale = 1.0;          // > 0. 틱 간격만 바꾼다
    u32 maxPendingSteps = 3600;   // requestSteps 누적 상한 (Genesyra kMaxPendingSteps)
};

struct SimulationStatistics {
    Tick tick = 0;
    u64 steps = 0;            // step() 성공 수
    u64 droppedNanoseconds = 0; // catch-up 한도로 버린 시간
    CommandApplyStats commands{};
};

class Simulation {
public:
    Simulation(World& world, Scheduler& scheduler, const SimulationOptions& options = {});
    Simulation(const Simulation&) = delete;
    Simulation& operator=(const Simulation&) = delete;

    // 정확히 한 틱 (일시정지와 무관)
    EcsResult<void> step();
    // 벽시계 경과를 더하고 돌릴 수 있는 만큼 틱을 돌린다 (일시정지면 requestSteps 로 쌓인 만큼만). 돌린 틱 수.
    EcsResult<u32> advance(std::chrono::nanoseconds realElapsed);
    // 일시정지 중 진행할 틱 수를 더한다 (상한 maxPendingSteps)
    void requestSteps(u32 n) noexcept;

    void pause() noexcept { m_paused = true; }
    void resume() noexcept;
    [[nodiscard]] bool paused() const noexcept { return m_paused; }
    [[nodiscard]] u32 pendingSteps() const noexcept { return m_pendingSteps; }

    // 시간 배율 (유한한 양수만). 틱 간격만 바꾼다.
    EcsResult<void> setTimeScale(f64 scale);
    [[nodiscard]] f64 timeScale() const noexcept { return m_options.timeScale; }
    // 틱 길이를 바꾼다 (누적 시간은 버린다)
    EcsResult<void> setFixedTimestep(std::chrono::nanoseconds step);
    [[nodiscard]] std::chrono::nanoseconds fixedTimestep() const noexcept { return m_options.fixedStep; }
    [[nodiscard]] f64 fixedDeltaSeconds() const noexcept;
    // 렌더 보간용 (남은 누적 / 틱 길이, [0,1))
    [[nodiscard]] f64 interpolationAlpha() const noexcept { return m_timestep.interpolationAlpha(); }

    [[nodiscard]] Tick tick() const noexcept { return m_tick; }
    // 세이브 로드 · 리플레이 시작점
    void restoreTick(Tick tick) noexcept;
    void setRunInfo(axiontela::JobSystem* jobs, void* userData, ISystemProfiler* profiler) noexcept;

    [[nodiscard]] World& world() noexcept { return m_world; }
    [[nodiscard]] Scheduler& scheduler() noexcept { return m_scheduler; }
    [[nodiscard]] const SimulationStatistics& statistics() const noexcept { return m_stats; }

    // 현재 World 의 해시 (기본 머리 = "CYTWH", 형식 버전, 틱)
    [[nodiscard]] EcsResult<u64> worldHash(const ComponentRegistry& registry, const WorldHashOptions& options = {}) const;

private:
    World& m_world;
    Scheduler& m_scheduler;
    SimulationOptions m_options;
    axiontela::FixedTimestep m_timestep;
    Tick m_tick = 0;
    u32 m_pendingSteps = 0;
    bool m_paused = false;
    axiontela::JobSystem* m_jobs = nullptr;
    void* m_userData = nullptr;
    ISystemProfiler* m_profiler = nullptr;
    SimulationStatistics m_stats;
};

} // namespace cytoryta
