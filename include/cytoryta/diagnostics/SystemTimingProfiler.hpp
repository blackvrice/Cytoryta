#pragma once
// 진단 (Diagnostics 모듈): System 실행 시간 측정 · 통계 문자열.
// 출처: Genesyra 는 System 시간을 Profiler 의 ProfileScope 로 쟀다 (게임 전용 Profiler). 여기서는 Scheduler 의
// ISystemProfiler 훅을 Axiontela Stopwatch 로 구현한 범용 측정기다. 측정값은 진단용이며 시뮬레이션에 돌려주지 않는다
// (벽시계 시간은 결정론적이지 않다).
//
//   cytoryta::SystemTimingProfiler profiler;
//   scheduler.update(world, {.tick = t, .deltaSeconds = dt, .profiler = &profiler});
//   for (const auto& s : profiler.samples()) { s.name, s.calls, s.totalNanoseconds, ... }
//   std::string text = cytoryta::formatSystemTimings(profiler);
//
// 스레드 안전: 없음. Scheduler 는 System 을 한 스레드에서 차례로 돌린다 (System 안의 병렬 작업은 한 System 의 시간에 포함).

#include <string>
#include <string_view>
#include <vector>

#include <axiontela/time/Stopwatch.hpp>

#include <cytoryta/base/Types.hpp>
#include <cytoryta/scheduler/Scheduler.hpp>
#include <cytoryta/system/System.hpp>
#include <cytoryta/world/WorldStatistics.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

struct SystemTimingSample {
    std::string name;
    u64 calls = 0;
    i64 totalNanoseconds = 0;
    i64 minNanoseconds = 0;
    i64 maxNanoseconds = 0;
    i64 lastNanoseconds = 0;

    [[nodiscard]] f64 averageNanoseconds() const noexcept {
        return calls == 0 ? 0.0 : static_cast<f64>(totalNanoseconds) / static_cast<f64>(calls);
    }
};

class SystemTimingProfiler final : public ISystemProfiler {
public:
    void beginSystem(usize executionIndex, std::string_view name) override;
    void endSystem(usize executionIndex) override;

    // 실행 순서 위치 (executionIndex) 별 누적. 실행 계획이 바뀌어 같은 위치에 다른 이름이 오면 그 칸을 새로 시작한다.
    [[nodiscard]] const std::vector<SystemTimingSample>& samples() const noexcept { return m_samples; }
    [[nodiscard]] i64 totalNanoseconds() const noexcept;
    void reset() noexcept;

private:
    std::vector<SystemTimingSample> m_samples;
    axiontela::Stopwatch m_stopwatch;
    usize m_active = static_cast<usize>(-1);
};

// 사람이 읽는 표 (한 줄 = 한 System). 마지막 줄에 합계.
[[nodiscard]] std::string formatSystemTimings(const SystemTimingProfiler& profiler);
[[nodiscard]] std::string formatSchedulerStatistics(const SchedulerStatistics& statistics);
[[nodiscard]] std::string formatWorldStatistics(const WorldStatistics& statistics);

} // namespace cytoryta
