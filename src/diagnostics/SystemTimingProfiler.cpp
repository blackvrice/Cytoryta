#include <cytoryta/diagnostics/SystemTimingProfiler.hpp>

#include <algorithm>
#include <format>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

void SystemTimingProfiler::beginSystem(usize executionIndex, std::string_view name) {
    if (executionIndex >= m_samples.size()) {
        m_samples.resize(executionIndex + 1);
    }
    SystemTimingSample& s = m_samples[executionIndex];
    if (s.name != name) {
        s = SystemTimingSample{};
        s.name.assign(name);
    }
    m_active = executionIndex;
    m_stopwatch.restart();
}

void SystemTimingProfiler::endSystem(usize executionIndex) {
    const i64 ns = m_stopwatch.elapsedNanoseconds();
    if (executionIndex != m_active || executionIndex >= m_samples.size()) {
        return; // 짝이 맞지 않는 호출은 무시한다
    }
    m_active = static_cast<usize>(-1);
    SystemTimingSample& s = m_samples[executionIndex];
    s.minNanoseconds = s.calls == 0 ? ns : std::min(s.minNanoseconds, ns);
    s.maxNanoseconds = s.calls == 0 ? ns : std::max(s.maxNanoseconds, ns);
    s.lastNanoseconds = ns;
    s.totalNanoseconds += ns;
    ++s.calls;
}

i64 SystemTimingProfiler::totalNanoseconds() const noexcept {
    i64 total = 0;
    for (const auto& s : m_samples) {
        total += s.totalNanoseconds;
    }
    return total;
}

void SystemTimingProfiler::reset() noexcept {
    m_samples.clear();
    m_active = static_cast<usize>(-1);
}

std::string formatSystemTimings(const SystemTimingProfiler& profiler) {
    std::string out = std::format("{:<32} {:>8} {:>12} {:>12} {:>12}\n", "system", "calls", "avg us", "min us", "max us");
    for (const auto& s : profiler.samples()) {
        if (s.calls == 0) {
            continue;
        }
        out += std::format("{:<32} {:>8} {:>12.3f} {:>12.3f} {:>12.3f}\n", s.name, s.calls,
                           s.averageNanoseconds() / 1000.0, static_cast<f64>(s.minNanoseconds) / 1000.0,
                           static_cast<f64>(s.maxNanoseconds) / 1000.0);
    }
    out += std::format("{:<32} {:>8} {:>12.3f}\n", "total", "", static_cast<f64>(profiler.totalNanoseconds()) / 1000.0);
    return out;
}

std::string formatSchedulerStatistics(const SchedulerStatistics& st) {
    std::string out = std::format("scheduler: runs={} planBuilds={} commands(created={} destroyed={} added={} removed={} "
                                  "cancelled={} skipped={} limitFailures={})\n",
                                  st.runs, st.planBuilds, st.commands.created, st.commands.destroyed, st.commands.added,
                                  st.commands.removed, st.commands.cancelled, st.commands.skipped,
                                  st.commands.limitFailures);
    for (const auto& s : st.systems) {
        out += std::format("  [{:>5}] {:<32} runs={} skipped={} lastCommands={}\n", s.phase, s.name, s.runs, s.skipped,
                           s.lastCommandCount);
    }
    return out;
}

std::string formatWorldStatistics(const WorldStatistics& st) {
    std::string out = std::format(
        "world {}: tick={} alive={} slots={} free={} retired={} pools={} components={} resources={} "
        "entityMem={}B componentMem={}B used={}B utilization={:.1f}%\n",
        st.worldId, st.tick, st.aliveEntities, st.entitySlots, st.freeSlots, st.retiredSlots, st.componentPools,
        st.components, st.resources, st.entityMemoryBytes, st.componentMemoryBytes, st.componentUsedBytes,
        st.componentUtilization * 100.0);
    for (const auto& c : st.perComponent) {
        out += std::format("  {:<32} {:016x} count={} size={} mem={}B used={}B pages={}{}\n", c.name, c.stableId, c.count,
                           c.valueSize, c.memoryBytes, c.usedBytes, c.sparsePages, c.tag ? " tag" : "");
    }
    return out;
}

} // namespace cytoryta
