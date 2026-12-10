#include <cytoryta/simulation/Simulation.hpp>

#include <algorithm>
#include <cmath>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

namespace {
axiontela::Duration toDuration(std::chrono::nanoseconds ns) {
    return std::chrono::duration_cast<axiontela::Duration>(ns);
}
} // namespace

Simulation::Simulation(World& world, Scheduler& scheduler, const SimulationOptions& options)
    : m_world(world), m_scheduler(scheduler), m_options(options),
      m_timestep(toDuration(options.fixedStep.count() > 0 ? options.fixedStep : std::chrono::nanoseconds(33'333'333)),
                 std::max<u32>(1, options.maxCatchUpTicks)) {
    if (m_options.fixedStep.count() <= 0) {
        m_options.fixedStep = std::chrono::nanoseconds(33'333'333);
    }
    if (!(m_options.timeScale > 0.0) || !std::isfinite(m_options.timeScale)) {
        m_options.timeScale = 1.0;
    }
    if (m_options.installRandom && m_world.tryResource<DeterministicRandom>() == nullptr) {
        m_world.emplaceResource<DeterministicRandom>(m_options.worldSeed);
    }
    m_tick = m_world.currentTick();
}

f64 Simulation::fixedDeltaSeconds() const noexcept {
    return std::chrono::duration<f64>(m_options.fixedStep).count();
}

EcsResult<void> Simulation::step() {
    const Tick next = m_tick + 1;
    m_world.setCurrentTick(next);
    m_world.clearTickLogs();
    if (auto* random = m_world.tryResource<DeterministicRandom>()) {
        random->setTick(next);
    }
    RunInfo info;
    info.tick = next;
    info.deltaSeconds = fixedDeltaSeconds();
    info.jobs = m_jobs;
    info.userData = m_userData;
    info.profiler = m_profiler;
    auto r = m_scheduler.update(m_world, info);
    m_tick = next; // 실패해도 틱은 지나갔다 (World 는 이미 이 틱의 변경 번호를 썼다)
    m_stats.tick = m_tick;
    if (!r) {
        return std::unexpected(std::move(r.error()));
    }
    ++m_stats.steps;
    m_stats.commands += *r;
    return {};
}

EcsResult<u32> Simulation::advance(std::chrono::nanoseconds realElapsed) {
    if (m_paused) {
        u32 ran = 0;
        while (m_pendingSteps > 0 && ran < m_options.maxCatchUpTicks) {
            --m_pendingSteps;
            if (auto r = step(); !r) {
                return std::unexpected(std::move(r.error()));
            }
            ++ran;
        }
        return ran;
    }
    const f64 scaled = static_cast<f64>(std::max<i64>(0, realElapsed.count())) * m_options.timeScale;
    const u32 steps = m_timestep.advance(toDuration(std::chrono::nanoseconds(static_cast<i64>(scaled))));
    m_stats.droppedNanoseconds = static_cast<u64>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(m_timestep.droppedTime()).count());
    for (u32 i = 0; i < steps; ++i) {
        if (auto r = step(); !r) {
            return std::unexpected(std::move(r.error()));
        }
    }
    return steps;
}

void Simulation::requestSteps(u32 n) noexcept {
    const u64 total = static_cast<u64>(m_pendingSteps) + n;
    m_pendingSteps = static_cast<u32>(std::min<u64>(total, m_options.maxPendingSteps));
}

void Simulation::resume() noexcept {
    m_paused = false;
    m_pendingSteps = 0; // 재개하면 남은 Step 은 의미가 없다 (Genesyra 와 같다)
}

EcsResult<void> Simulation::setTimeScale(f64 scale) {
    if (!(scale > 0.0) || !std::isfinite(scale)) {
        return makeEcsError(EcsErrorCode::InvalidArgument, "time scale must be a finite positive number");
    }
    m_options.timeScale = scale;
    return {};
}

EcsResult<void> Simulation::setFixedTimestep(std::chrono::nanoseconds step) {
    if (step.count() <= 0) {
        return makeEcsError(EcsErrorCode::InvalidArgument, "fixed timestep must be positive");
    }
    m_options.fixedStep = step;
    m_timestep = axiontela::FixedTimestep(toDuration(step), std::max<u32>(1, m_options.maxCatchUpTicks));
    return {};
}

void Simulation::restoreTick(Tick tick) noexcept {
    m_tick = tick;
    m_stats.tick = tick;
    m_world.setCurrentTick(tick);
    if (auto* random = m_world.tryResource<DeterministicRandom>()) {
        random->setTick(tick);
    }
}

void Simulation::setRunInfo(axiontela::JobSystem* jobs, void* userData, ISystemProfiler* profiler) noexcept {
    m_jobs = jobs;
    m_userData = userData;
    m_profiler = profiler;
}

EcsResult<u64> Simulation::worldHash(const ComponentRegistry& registry, const WorldHashOptions& options) const {
    return computeWorldHash(m_world, registry, options);
}

} // namespace cytoryta
