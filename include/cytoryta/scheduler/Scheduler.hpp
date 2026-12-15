#pragma once
// System 실행기 (Scheduler 모듈). 출처: Genesyra core/simulation/SystemScheduler — 기본 순서가 같다.
//
//   cytoryta::Scheduler scheduler;
//   scheduler.addSystem("game.movement")
//       .phase(cytoryta::phase::Update)
//       .read<Velocity>().write<Position>()
//       .run([](cytoryta::SystemContext& ctx) {
//           ctx.query<Position, const Velocity>().each([](Position& p, const Velocity& v) { p.x += v.x; });
//       });                                           // EcsResult<SystemId>
//   scheduler.update(world, {.tick = 1, .deltaSeconds = 1.0 / 30});
//
// 실행 순서 (ExecutionPlan)
//   1. PhaseId 오름차순.
//   2. 같은 phase 안에서는 before/after 제약을 지키는 위상 정렬, 제약이 정하지 않는 부분은 등록 순서.
//      제약이 없으면 (Genesyra 처럼) 정확히 (phase, 등록 순서) 다.
//   3. 다른 phase 의 System 을 가리키는 제약은 phase 순서와 맞아야 한다 (아니면 DependencyCycle). 없는 이름 → UnknownSystem.
//   순서는 등록 · 제약에서만 정해진다 — Worker 수 · 시간 · 주소와 무관 (결정론). 계획은 바뀔 때만 다시 만든다 (캐시).
//
// 실행 (run)
//   - System 마다 전용 CommandBuffer 를 주고, 실행 동안 World 구조를 잠그고 접근 감시 (AccessSet, Debug) 를 건다.
//   - 비활성 System · runIf 가 false 인 System 은 건너뛴다 (statistics 에 기록).
//   - 단일 스레드 (v0.1). [계획 v0.4] AccessSet 충돌 분석으로 독립 System 을 병렬 실행한다.
// 명령 적용 (applyCommands): System 실행 순서대로 각 버퍼를 적용한다 (Genesyra Stage 17 과 같다).
//   update() = run + 적용. CommandApplyPolicy 로 적용 시점을 고른다 (기본 AfterAllSystems = Genesyra).
// 스레드 안전: 없음 (한 스레드). System 이 예외를 던지면 잠금 · 감시는 풀리고 예외는 그대로 전파된다.

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <axiontela/task/TaskScheduler.hpp>

#include <cytoryta/base/Error.hpp>
#include <cytoryta/base/Limits.hpp>
#include <cytoryta/command/CommandBuffer.hpp>
#include <cytoryta/component/AccessSet.hpp>
#include <cytoryta/scheduler/SystemGraph.hpp>
#include <cytoryta/system/System.hpp>
#include <cytoryta/world/World.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

struct SystemOptions {
    std::vector<std::string> before; // 이 System 이 먼저 돌아야 하는 System 이름들
    std::vector<std::string> after;  // 이 System 보다 먼저 돌아야 하는 System 이름들
    bool enabled = true;
    axiontela::TaskPriority priority = axiontela::TaskPriority::Normal; // 병렬 실행 우선순위
    std::function<bool(const World&)> runIf; // 비어 있으면 항상
};

enum class CommandApplyPolicy : u8 {
    AfterAllSystems, // 모든 System 실행 뒤 한 번에 (Genesyra)
    AfterEachPhase,  // phase 가 끝날 때마다
    AfterEachSystem, // System 마다 (다음 System 이 바로 본다)
};

struct RunInfo {
    Tick tick = 0;
    f64 deltaSeconds = 0.0;
    axiontela::JobSystem* jobs = nullptr;
    void* userData = nullptr;
    ISystemProfiler* profiler = nullptr;
    axiontela::CancellationToken cancel{}; // 선택: 취소 토큰
};

struct SystemStatistics {
    std::string_view name;
    PhaseId phase = 0;
    u64 runs = 0;
    u64 skipped = 0; // 비활성 · runIf false
    usize lastCommandCount = 0;
};

struct SchedulerStatistics {
    u64 runs = 0;                 // run() 호출 수
    u64 planBuilds = 0;           // 실행 계획을 다시 만든 횟수
    u64 parallelPhases = 0;       // Axiontela TaskGraph 로 병렬 실행된 Phase 수
    u64 tasksSubmitted = 0;       // 병렬 실행에 제출된 System 작업 수
    CommandApplyStats commands{}; // 누적
    std::vector<SystemStatistics> systems; // 실행 순서
};

class Scheduler;

// scheduler.addSystem("name").phase(...).read<...>().write<...>().after("x").run(fn)
class SystemBuilder {
public:
    SystemBuilder(Scheduler& scheduler, std::string name) : m_scheduler(scheduler), m_name(std::move(name)) {}

    SystemBuilder& phase(PhaseId p) {
        m_phase = p;
        return *this;
    }
    template <Component... T>
    SystemBuilder& read() {
        m_access.read<T...>();
        return *this;
    }
    template <Component... T>
    SystemBuilder& write() {
        m_access.write<T...>();
        return *this;
    }
    SystemBuilder& access(AccessSet a) {
        m_access = std::move(a);
        return *this;
    }
    SystemBuilder& before(std::string name) {
        m_options.before.push_back(std::move(name));
        return *this;
    }
    SystemBuilder& after(std::string name) {
        m_options.after.push_back(std::move(name));
        return *this;
    }
    SystemBuilder& enabled(bool on) {
        m_options.enabled = on;
        return *this;
    }
    SystemBuilder& priority(axiontela::TaskPriority p) {
        m_options.priority = p;
        return *this;
    }
    SystemBuilder& exclusive(bool on = true) {
        m_access.setExclusive(on);
        return *this;
    }
    SystemBuilder& readResource(u64 key) {
        m_access.readResource(key);
        return *this;
    }
    SystemBuilder& writeResource(u64 key) {
        m_access.writeResource(key);
        return *this;
    }
    SystemBuilder& runIf(std::function<bool(const World&)> condition) {
        m_options.runIf = std::move(condition);
        return *this;
    }
    // 등록한다. 같은 이름이 있으면 DuplicateSystem.
    EcsResult<SystemId> run(FunctionSystem::Fn fn);

private:
    Scheduler& m_scheduler;
    std::string m_name;
    PhaseId m_phase = phase::Update;
    AccessSet m_access;
    SystemOptions m_options;
};

class Scheduler {
public:
    Scheduler() = default;
    Scheduler(const Scheduler&) = delete;
    Scheduler& operator=(const Scheduler&) = delete;
    Scheduler(Scheduler&&) noexcept = default;
    Scheduler& operator=(Scheduler&&) noexcept = default;
    ~Scheduler() = default;

    // --- 등록 ------------------------------------------------------------------------------------------------------
    EcsResult<SystemId> add(PhaseId phase, std::unique_ptr<ISystem> system, SystemOptions options = {});
    template <class S, class... Args>
    EcsResult<S*> emplace(PhaseId phase, Args&&... args) {
        auto system = std::make_unique<S>(std::forward<Args>(args)...);
        S* raw = system.get();
        auto id = add(phase, std::move(system));
        if (!id) {
            return std::unexpected(std::move(id.error()));
        }
        return raw;
    }
    [[nodiscard]] SystemBuilder addSystem(std::string name) { return SystemBuilder(*this, std::move(name)); }
    // phase 이름 (진단 · Inspector 용, 선택)
    void setPhaseName(PhaseId phase, std::string name);
    [[nodiscard]] std::string_view phaseName(PhaseId phase) const noexcept;

    [[nodiscard]] ISystem* find(std::string_view name) noexcept;
    [[nodiscard]] SystemId idOf(std::string_view name) const noexcept;
    EcsResult<void> setEnabled(std::string_view name, bool enabled);
    [[nodiscard]] bool isEnabled(std::string_view name) const noexcept;
    void setCommandApplyPolicy(CommandApplyPolicy policy) noexcept { m_policy = policy; }
    [[nodiscard]] CommandApplyPolicy commandApplyPolicy() const noexcept { return m_policy; }
    void setExecutionPolicy(ExecutionPolicy policy) noexcept { m_executionPolicy = policy; }
    [[nodiscard]] ExecutionPolicy executionPolicy() const noexcept { return m_executionPolicy; }
    [[nodiscard]] usize size() const noexcept { return m_entries.size(); }

    // --- 실행 계획 · 의존성 그래프 --------------------------------------------------------------------------------
    // 계획을 (필요하면) 다시 만든다. 순환 · 없는 이름 → 오류 (실행하지 않는다)
    EcsResult<void> buildPlan();
    [[nodiscard]] const SystemGraph& graph() const noexcept { return m_graph; }
    // 실행 순서의 System 이름 (계획이 유효해야 한다 — 아니면 빈 목록)
    [[nodiscard]] std::vector<std::string_view> executionOrder();
    // 실행 순서 i 번째의 정보
    [[nodiscard]] std::string_view nameAt(usize executionIndex) const noexcept;
    [[nodiscard]] PhaseId phaseAt(usize executionIndex) const noexcept;
    [[nodiscard]] const AccessSet& accessAt(usize executionIndex) const noexcept;

    // --- 실행 ------------------------------------------------------------------------------------------------------
    EcsResult<void> initialize(World& world);
    EcsResult<void> shutdown(World& world);
    // System 을 실행 순서대로 돌린다 (명령은 적용하지 않는다)
    EcsResult<void> run(World& world, const RunInfo& info = {});
    // 모든 System 의 명령 버퍼를 실행 순서대로 적용한다
    EcsResult<CommandApplyStats> applyCommands(World& world);
    // run + 명령 적용 (CommandApplyPolicy)
    EcsResult<CommandApplyStats> update(World& world, const RunInfo& info = {});

    [[nodiscard]] const SchedulerStatistics& statistics();

private:
    struct Entry {
        SystemId id = kInvalidSystemId; // 등록 순번
        PhaseId phase = 0;
        std::unique_ptr<ISystem> system;
        CommandBuffer commands;
        AccessSet access; // 등록 때 한 번
        SystemOptions options;
        u64 runs = 0;
        u64 skipped = 0;
        usize lastCommandCount = 0;
    };

    EcsResult<void> ensurePlan();
    void buildDependencyGraph(const std::vector<std::vector<usize>>& explicitEdgesByEntry);
    [[nodiscard]] bool shouldUseParallel(const RunInfo& info, const SystemPhaseBatch& batch) const noexcept;
    bool shouldRun(const Entry& e, const World& world) const;
    void runOne(Entry& e, usize executionIndex, World& world, const RunInfo& info);
    EcsResult<void> runPhase(const SystemPhaseBatch& batch, World& world, const RunInfo& info);
    EcsResult<CommandApplyStats> applyRange(World& world, usize begin, usize end);

    std::vector<Entry> m_entries;   // 등록 순서
    std::vector<usize> m_plan;      // 실행 순서 → m_entries 인덱스
    SystemGraph m_graph;
    bool m_planDirty = true;
    CommandApplyPolicy m_policy = CommandApplyPolicy::AfterAllSystems;
    ExecutionPolicy m_executionPolicy = ExecutionPolicy::Auto;
    std::vector<std::pair<PhaseId, std::string>> m_phaseNames;
    SchedulerStatistics m_stats;
};

} // namespace cytoryta
