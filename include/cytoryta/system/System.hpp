#pragma once
// System 인터페이스 (System 모듈). 출처: Genesyra core/simulation/System.hpp — ISystem · SystemContext · 프로파일러 훅.
// Genesyra 의 게임 전용 문맥 (SpatialIndex · WorldGrid · ContentDatabase · Intent · Spawn …) 은 Genesyra 에 남고, 범용
// 문맥만 여기 있다. 응용 문맥은 SystemContext::user<T>() 로 넘긴다.
//
//   class Movement final : public cytoryta::ISystem {
//   public:
//       std::string_view name() const noexcept override { return "game.movement"; }
//       cytoryta::AccessSet access() const override { return cytoryta::AccessSet::declare().read<Velocity>().write<Position>(); }
//       void run(cytoryta::SystemContext& ctx) override {
//           ctx.query<Position, const Velocity>().each([](Position& p, const Velocity& v) { p.x += v.x; });
//       }
//   };
//
// 규칙
// - System 은 다른 System 을 부르지 않는다. 소통은 컴포넌트 · 리소스 · CommandBuffer 로만.
// - 실행 중에는 World 가 구조 잠금 상태다 — 생성 · 파괴 · 추가 · 제거는 ctx.commands 로만 한다.
// - Debug 빌드에서 access() 선언 밖 컴포넌트 접근은 단언한다 (AccessSet). 선언하지 않은 외부 상태 (전역, 파일, 시계)
//   를 바꾸거나 읽으면 Scheduler 는 안전성 · 결정론을 보장할 수 없다.

#include <functional>
#include <string>
#include <string_view>
#include <utility>

#include <axiontela/task/JobSystem.hpp>

#include <cytoryta/base/Types.hpp>
#include <cytoryta/command/CommandBuffer.hpp>
#include <cytoryta/component/AccessSet.hpp>
#include <cytoryta/world/World.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

// 실행 단계. 값 = 실행 순서 (작은 값이 먼저). 사용자가 자유롭게 정한다 — 아래는 편의용 기본값일 뿐 강제하지 않는다.
// Genesyra 의 Stage 값 (5~16) 을 그대로 PhaseId 로 쓸 수 있다.
using PhaseId = u32;
namespace phase {
inline constexpr PhaseId PreUpdate = 1000;
inline constexpr PhaseId FixedUpdate = 2000;
inline constexpr PhaseId Update = 3000;
inline constexpr PhaseId PostUpdate = 4000;
inline constexpr PhaseId LateUpdate = 5000;
} // namespace phase

using SystemId = u32;
inline constexpr SystemId kInvalidSystemId = 0xFFFF'FFFFu;

struct SystemContext {
    World& world;
    CommandBuffer& commands;     // 이 System 전용. Scheduler 가 System 실행 순서대로 적용한다
    Tick tick = 0;               // 시뮬레이션 틱 (World::currentTick 과 같다)
    f64 deltaSeconds = 0.0;      // 이번 실행의 시간 간격 (고정 틱이면 항상 같은 값)
    axiontela::JobSystem* jobs = nullptr; // Worker 풀 (없을 수 있다). System 안 병렬은 결과가 Worker 수와 무관할 때만
    void* userData = nullptr;    // 응용 문맥 (Scheduler::RunInfo::userData)
    std::string_view systemName; // 실행 중인 System

    template <class... Ts>
    [[nodiscard]] auto query() {
        return world.template query<Ts...>();
    }
    template <class T>
    [[nodiscard]] T& user() const noexcept {
        return *static_cast<T*>(userData);
    }
};

class ISystem {
public:
    ISystem() = default;
    ISystem(const ISystem&) = delete;
    ISystem& operator=(const ISystem&) = delete;
    ISystem(ISystem&&) = delete;
    ISystem& operator=(ISystem&&) = delete;
    virtual ~ISystem() = default;

    [[nodiscard]] virtual std::string_view name() const noexcept = 0; // 메트릭 · 로그 · 순서 제약의 키
    virtual void run(SystemContext& ctx) = 0;
    // 읽기 · 쓰기 컴포넌트 선언. 기본 = 선언 없음 (무엇이든)
    [[nodiscard]] virtual AccessSet access() const { return {}; }
    // Scheduler::initialize / shutdown 에서 한 번 (실행 순서 / 역순). 구조 잠금 없이 불린다.
    virtual void initialize(World& /*world*/) {}
    virtual void shutdown(World& /*world*/) {}
};

// 함수 기반 System
class FunctionSystem final : public ISystem {
public:
    using Fn = std::function<void(SystemContext&)>;
    FunctionSystem(std::string name, AccessSet access, Fn fn)
        : m_name(std::move(name)), m_access(std::move(access)), m_fn(std::move(fn)) {}

    [[nodiscard]] std::string_view name() const noexcept override { return m_name; }
    void run(SystemContext& ctx) override { m_fn(ctx); }
    [[nodiscard]] AccessSet access() const override { return m_access; }

private:
    std::string m_name;
    AccessSet m_access;
    Fn m_fn;
};

// 시간 측정 훅. Cytoryta 핵심은 벽시계를 쓰지 않으므로 (결정론) 측정은 호출자가 주입한다
// (Diagnostics 모듈의 SystemTimingProfiler).
class ISystemProfiler {
public:
    ISystemProfiler() = default;
    ISystemProfiler(const ISystemProfiler&) = delete;
    ISystemProfiler& operator=(const ISystemProfiler&) = delete;
    ISystemProfiler(ISystemProfiler&&) = delete;
    ISystemProfiler& operator=(ISystemProfiler&&) = delete;
    virtual ~ISystemProfiler() = default;

    virtual void beginSystem(usize executionIndex, std::string_view name) = 0;
    virtual void endSystem(usize executionIndex) = 0;
};

} // namespace cytoryta
