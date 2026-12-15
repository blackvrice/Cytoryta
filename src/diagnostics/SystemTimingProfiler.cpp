#include <cytoryta/diagnostics/SystemTimingProfiler.hpp>

#include <algorithm>
#include <format>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

void SystemTimingProfiler::beginSystem(usize executionIndex, std::string_view name) {
    const char* stablePtr = nullptr;
    {
        std::lock_guard lock(m_mutex);
        if (executionIndex >= m_samples.size()) {
            m_samples.resize(executionIndex + 1);
        }
        SystemTimingSample& s = m_samples[executionIndex];
        if (s.name != name) {
            s = SystemTimingSample{};
            s.name.assign(name);
        }
        stablePtr = s.name.c_str();
    }
    ThreadTiming& tt = threadTiming();
    tt.activeIndex = executionIndex;
    tt.namePtr = stablePtr;
    tt.startNs = axiontela::profiling::nowNanoseconds();
}

void SystemTimingProfiler::endSystem(usize executionIndex) {
    const u64 endNs = axiontela::profiling::nowNanoseconds();
    ThreadTiming& tt = threadTiming();
    if (executionIndex != tt.activeIndex) {
        return; // 짝이 맞지 않는 호출은 무시한다
    }
    const u64 dur = endNs >= tt.startNs ? (endNs - tt.startNs) : 0;
    const i64 ns = static_cast<i64>(dur);
    if (m_chromeTrace && tt.namePtr != nullptr) {
        axiontela::profiling::record(tt.namePtr, tt.startNs, dur);
    }
    tt.activeIndex = static_cast<usize>(-1);
    std::lock_guard lock(m_mutex);
    if (executionIndex >= m_samples.size()) {
        return;
    }
    SystemTimingSample& s = m_samples[executionIndex];
    s.minNanoseconds = s.calls == 0 ? ns : std::min(s.minNanoseconds, ns);
    s.maxNanoseconds = s.calls == 0 ? ns : std::max(s.maxNanoseconds, ns);
    s.lastNanoseconds = ns;
    s.totalNanoseconds += ns;
    ++s.calls;
}

i64 SystemTimingProfiler::totalNanoseconds() const noexcept {
    std::lock_guard lock(m_mutex);
    i64 total = 0;
    for (const auto& s : m_samples) {
        total += s.totalNanoseconds;
    }
    return total;
}

void SystemTimingProfiler::reset() noexcept {
    std::lock_guard lock(m_mutex);
    m_samples.clear();
    threadTiming().activeIndex = static_cast<usize>(-1);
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
    std::string out = std::format("scheduler: runs={} planBuilds={} parallelPhases={} tasksSubmitted={} "
                                  "commands(created={} destroyed={} added={} removed={} "
                                  "cancelled={} skipped={} limitFailures={})\n",
                                  st.runs, st.planBuilds, st.parallelPhases, st.tasksSubmitted, st.commands.created,
                                  st.commands.destroyed, st.commands.added, st.commands.removed, st.commands.cancelled,
                                  st.commands.skipped, st.commands.limitFailures);
    for (const auto& s : st.systems) {
        out += std::format("  [{:>5}] {:<32} runs={} skipped={} lastCommands={}\n", s.phase, s.name, s.runs, s.skipped,
                           s.lastCommandCount);
    }
    return out;
}

std::string formatSystemGraph(const SystemGraph& graph) {
    std::string out = std::format("system_graph: nodes={} edges={} phases={}\n", graph.nodeCount(), graph.edgeCount(),
                                  graph.phases().size());
    for (const auto& p : graph.phases()) {
        out += std::format("  phase {} [{}..{}) maxParallelism={}\n", p.phase, p.beginExecutionIndex,
                           p.endExecutionIndex, p.maxParallelism);
    }
    for (const auto& n : graph.nodes()) {
        out += std::format("  node[{}] {:<28} phase={} level={}{}\n", n.executionIndex, n.name, n.phase, n.level,
                           n.exclusive ? " (exclusive)" : "");
    }
    for (const auto& e : graph.edges()) {
        out += std::format("  edge {} -> {} ({})\n", e.fromExecutionIndex, e.toExecutionIndex,
                           e.kind == SystemDependencyKind::Explicit ? "explicit" : "hazard");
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
