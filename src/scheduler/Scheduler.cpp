#include <cytoryta/scheduler/Scheduler.hpp>

#include <algorithm>
#include <format>
#include <map>
#include <queue>

#include <cytoryta/base/Limits.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

namespace {

// System 실행 동안 World 의 접근 감시를 건다 (예외가 나도 풀린다)
class AccessGuardScope {
public:
    AccessGuardScope(World& world, const AccessSet* access, std::string_view who) noexcept : m_world(world) {
        m_world.setAccessGuard(access, who);
    }
    ~AccessGuardScope() { m_world.setAccessGuard(nullptr, {}); }
    AccessGuardScope(const AccessGuardScope&) = delete;
    AccessGuardScope& operator=(const AccessGuardScope&) = delete;

private:
    World& m_world;
};

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// SystemBuilder

EcsResult<SystemId> SystemBuilder::run(FunctionSystem::Fn fn) {
    if (!fn) {
        return makeEcsError(EcsErrorCode::InvalidArgument, "system '" + m_name + "' has no function");
    }
    auto system = std::make_unique<FunctionSystem>(m_name, m_access, std::move(fn));
    return m_scheduler.add(m_phase, std::move(system), std::move(m_options));
}

// ---------------------------------------------------------------------------------------------------------------------
// 등록

EcsResult<SystemId> Scheduler::add(PhaseId phase, std::unique_ptr<ISystem> system, SystemOptions options) {
    if (system == nullptr) {
        return makeEcsError(EcsErrorCode::InvalidArgument, "Scheduler::add: null system");
    }
    const std::string_view name = system->name();
    if (name.empty() || name.size() > EcsLimits::kMaxNameLength) {
        return makeEcsError(EcsErrorCode::InvalidArgument, "system name must be 1..128 bytes");
    }
    if (find(name) != nullptr) {
        return makeEcsError(EcsErrorCode::DuplicateSystem, std::format("system '{}' is already registered", name));
    }
    Entry e;
    e.id = static_cast<SystemId>(m_entries.size());
    e.phase = phase;
    e.access = system->access();
    e.system = std::move(system);
    e.options = std::move(options);
    m_entries.push_back(std::move(e));
    m_planDirty = true;
    return m_entries.back().id;
}

void Scheduler::setPhaseName(PhaseId phase, std::string name) {
    for (auto& [p, n] : m_phaseNames) {
        if (p == phase) {
            n = std::move(name);
            return;
        }
    }
    m_phaseNames.emplace_back(phase, std::move(name));
}

std::string_view Scheduler::phaseName(PhaseId phase) const noexcept {
    for (const auto& [p, n] : m_phaseNames) {
        if (p == phase) {
            return n;
        }
    }
    switch (phase) {
    case phase::PreUpdate:
        return "PreUpdate";
    case phase::FixedUpdate:
        return "FixedUpdate";
    case phase::Update:
        return "Update";
    case phase::PostUpdate:
        return "PostUpdate";
    case phase::LateUpdate:
        return "LateUpdate";
    default:
        return {};
    }
}

ISystem* Scheduler::find(std::string_view name) noexcept {
    for (Entry& e : m_entries) {
        if (e.system->name() == name) {
            return e.system.get();
        }
    }
    return nullptr;
}

SystemId Scheduler::idOf(std::string_view name) const noexcept {
    for (const Entry& e : m_entries) {
        if (e.system->name() == name) {
            return e.id;
        }
    }
    return kInvalidSystemId;
}

EcsResult<void> Scheduler::setEnabled(std::string_view name, bool enabled) {
    for (Entry& e : m_entries) {
        if (e.system->name() == name) {
            e.options.enabled = enabled;
            return {};
        }
    }
    return makeEcsError(EcsErrorCode::UnknownSystem, std::format("no system named '{}'", name));
}

bool Scheduler::isEnabled(std::string_view name) const noexcept {
    for (const Entry& e : m_entries) {
        if (e.system->name() == name) {
            return e.options.enabled;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// 실행 계획

EcsResult<void> Scheduler::buildPlan() {
    m_planDirty = true;
    return ensurePlan();
}

EcsResult<void> Scheduler::ensurePlan() {
    if (!m_planDirty) {
        return {};
    }
    const usize n = m_entries.size();
    std::map<std::string_view, usize> byName; // 조회 전용 (순서는 결과에 들어가지 않는다)
    for (usize i = 0; i < n; ++i) {
        byName.emplace(m_entries[i].system->name(), i);
    }
    std::vector<std::vector<usize>> out(n); // 같은 phase 안의 간선 u → v (u 먼저)
    std::vector<usize> indegree(n, 0);
    const auto addEdge = [&](usize u, usize v) -> EcsResult<void> {
        const PhaseId pu = m_entries[u].phase;
        const PhaseId pv = m_entries[v].phase;
        if (pu > pv) {
            return makeEcsError(EcsErrorCode::DependencyCycle,
                                std::format("'{}' must run before '{}', but its phase ({}) is later ({})",
                                            m_entries[u].system->name(), m_entries[v].system->name(), pu, pv));
        }
        if (pu == pv) {
            out[u].push_back(v);
            ++indegree[v];
        }
        return {};
    };
    for (usize i = 0; i < n; ++i) {
        const Entry& e = m_entries[i];
        for (const std::string& b : e.options.before) {
            const auto it = byName.find(b);
            if (it == byName.end()) {
                return makeEcsError(EcsErrorCode::UnknownSystem,
                                    std::format("system '{}' declares before('{}'), which is not registered",
                                                e.system->name(), b));
            }
            if (auto r = addEdge(i, it->second); !r) {
                return r;
            }
        }
        for (const std::string& a : e.options.after) {
            const auto it = byName.find(a);
            if (it == byName.end()) {
                return makeEcsError(EcsErrorCode::UnknownSystem,
                                    std::format("system '{}' declares after('{}'), which is not registered",
                                                e.system->name(), a));
            }
            if (auto r = addEdge(it->second, i); !r) {
                return r;
            }
        }
    }

    // 위상 정렬: 준비된 것 중 (phase, 등록 순번) 이 가장 작은 것 먼저 — 제약이 없으면 Genesyra 순서와 같다
    const auto later = [&](usize a, usize b) {
        const Entry& x = m_entries[a];
        const Entry& y = m_entries[b];
        return x.phase != y.phase ? x.phase > y.phase : x.id > y.id;
    };
    std::priority_queue<usize, std::vector<usize>, decltype(later)> ready(later);
    for (usize i = 0; i < n; ++i) {
        if (indegree[i] == 0) {
            ready.push(i);
        }
    }
    std::vector<usize> plan;
    plan.reserve(n);
    while (!ready.empty()) {
        const usize u = ready.top();
        ready.pop();
        plan.push_back(u);
        for (const usize v : out[u]) {
            if (--indegree[v] == 0) {
                ready.push(v);
            }
        }
    }
    if (plan.size() != n) {
        std::string names;
        for (usize i = 0; i < n; ++i) {
            if (indegree[i] != 0) {
                if (!names.empty()) {
                    names += ", ";
                }
                names += m_entries[i].system->name();
            }
        }
        return makeEcsError(EcsErrorCode::DependencyCycle, "system order constraints form a cycle among: " + names);
    }
    m_plan = std::move(plan);
    m_planDirty = false;
    ++m_stats.planBuilds;
    return {};
}

std::vector<std::string_view> Scheduler::executionOrder() {
    std::vector<std::string_view> names;
    if (!ensurePlan()) {
        return names;
    }
    names.reserve(m_plan.size());
    for (const usize i : m_plan) {
        names.push_back(m_entries[i].system->name());
    }
    return names;
}

std::string_view Scheduler::nameAt(usize executionIndex) const noexcept {
    return m_entries[m_plan[executionIndex]].system->name();
}
PhaseId Scheduler::phaseAt(usize executionIndex) const noexcept {
    return m_entries[m_plan[executionIndex]].phase;
}
const AccessSet& Scheduler::accessAt(usize executionIndex) const noexcept {
    return m_entries[m_plan[executionIndex]].access;
}

// ---------------------------------------------------------------------------------------------------------------------
// 실행

EcsResult<void> Scheduler::initialize(World& world) {
    if (auto r = ensurePlan(); !r) {
        return r;
    }
    for (const usize i : m_plan) {
        m_entries[i].system->initialize(world);
    }
    return {};
}

EcsResult<void> Scheduler::shutdown(World& world) {
    if (auto r = ensurePlan(); !r) {
        return r;
    }
    for (auto it = m_plan.rbegin(); it != m_plan.rend(); ++it) {
        m_entries[*it].system->shutdown(world);
    }
    return {};
}

bool Scheduler::shouldRun(const Entry& e, const World& world) const {
    if (!e.options.enabled) {
        return false;
    }
    return !e.options.runIf || e.options.runIf(world);
}

void Scheduler::runOne(Entry& e, usize executionIndex, World& world, const RunInfo& info) {
    SystemContext ctx{world, e.commands, info.tick, info.deltaSeconds, info.jobs, info.userData, e.system->name()};
    if (info.profiler != nullptr) {
        info.profiler->beginSystem(executionIndex, e.system->name());
    }
    {
        const StructuralLockGuard lock(world.structuralState());
        const AccessGuardScope guard(world, e.access.restricted ? &e.access : nullptr, e.system->name());
        e.system->run(ctx);
    }
    if (info.profiler != nullptr) {
        info.profiler->endSystem(executionIndex);
    }
    ++e.runs;
    e.lastCommandCount = e.commands.commandCount();
}

EcsResult<void> Scheduler::run(World& world, const RunInfo& info) {
    if (auto r = ensurePlan(); !r) {
        return r;
    }
    ++m_stats.runs;
    for (usize k = 0; k < m_plan.size(); ++k) {
        Entry& e = m_entries[m_plan[k]];
        if (!shouldRun(e, world)) {
            ++e.skipped;
            continue;
        }
        runOne(e, k, world, info);
    }
    return {};
}

EcsResult<CommandApplyStats> Scheduler::applyRange(World& world, usize begin, usize end) {
    CommandApplyStats total;
    for (usize k = begin; k < end; ++k) {
        CommandBuffer& cmds = m_entries[m_plan[k]].commands;
        if (cmds.empty()) {
            continue;
        }
        auto r = cmds.apply(world);
        if (!r) {
            return std::unexpected(std::move(r.error()));
        }
        total += *r;
    }
    m_stats.commands += total;
    return total;
}

EcsResult<CommandApplyStats> Scheduler::applyCommands(World& world) {
    if (auto r = ensurePlan(); !r) {
        return std::unexpected(std::move(r.error()));
    }
    return applyRange(world, 0, m_plan.size());
}

EcsResult<CommandApplyStats> Scheduler::update(World& world, const RunInfo& info) {
    if (m_policy == CommandApplyPolicy::AfterAllSystems) {
        if (auto r = run(world, info); !r) {
            return std::unexpected(std::move(r.error()));
        }
        return applyRange(world, 0, m_plan.size());
    }
    if (auto r = ensurePlan(); !r) {
        return std::unexpected(std::move(r.error()));
    }
    ++m_stats.runs;
    CommandApplyStats total;
    usize phaseBegin = 0;
    for (usize k = 0; k < m_plan.size(); ++k) {
        Entry& e = m_entries[m_plan[k]];
        if (shouldRun(e, world)) {
            runOne(e, k, world, info);
        } else {
            ++e.skipped;
        }
        const bool lastOfPhase = k + 1 == m_plan.size() || m_entries[m_plan[k + 1]].phase != e.phase;
        if (m_policy == CommandApplyPolicy::AfterEachSystem || lastOfPhase) {
            const usize from = m_policy == CommandApplyPolicy::AfterEachSystem ? k : phaseBegin;
            auto r = applyRange(world, from, k + 1);
            if (!r) {
                return r;
            }
            total += *r;
        }
        if (lastOfPhase) {
            phaseBegin = k + 1;
        }
    }
    return total;
}

const SchedulerStatistics& Scheduler::statistics() {
    m_stats.systems.clear();
    if (ensurePlan()) {
        for (const usize i : m_plan) {
            const Entry& e = m_entries[i];
            m_stats.systems.push_back(SystemStatistics{e.system->name(), e.phase, e.runs, e.skipped, e.lastCommandCount});
        }
    }
    return m_stats;
}

} // namespace cytoryta
