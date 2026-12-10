#pragma once
// System 의 컴포넌트 접근 선언 (Component 모듈). 출처: Genesyra core/ecs/AccessSet.hpp.
//
//   AccessSet::declare().read<Velocity>().write<Position>()
//
// restricted 이면 World 의 접근 (has · tryGet · get · tryWrite · write · Query 의 Read/Write/With/Without · poolByStableId)
// 이 선언 안이어야 한다 — Debug (CYTORYTA_ENABLE_ASSERTS) 에서 Scheduler 가 System 을 돌리는 동안 World 에 걸어 두고, 밖이면
// 로그 후 단언한다. Release 는 검사하지 않는다 (비용 0). 선언하지 않은 System (기본 AccessSet{}) 은 무엇이든 접근한다.
// 쓰기 선언은 읽기도 허락한다.
//
// ★ 이 선언은 컴포넌트 접근만 다룬다. System 이 선언하지 않은 외부 상태 (전역 변수, 파일, 다른 World, 캡처한 포인터)
//   를 바꾸면 Scheduler 는 안전성을 보장할 수 없다 (docs/THREADING.md). v0.1 Scheduler 는 단일 스레드이고, 병렬 실행
//   (v0.4) 이 이 선언으로 충돌을 판정할 계획이다.

#include <algorithm>
#include <vector>

#include <cytoryta/component/Component.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

struct AccessSet {
    bool restricted = false;     // false = 선언 없음 (무엇이든)
    std::vector<StableId> reads; // 읽기만
    std::vector<StableId> writes;

    [[nodiscard]] static AccessSet declare() {
        AccessSet a;
        a.restricted = true;
        return a;
    }
    template <Component... T>
    AccessSet& read() {
        restricted = true;
        (reads.push_back(stableIdOf<T>), ...);
        return *this;
    }
    template <Component... T>
    AccessSet& write() {
        restricted = true;
        (writes.push_back(stableIdOf<T>), ...);
        return *this;
    }
    AccessSet& readId(StableId id) {
        restricted = true;
        reads.push_back(id);
        return *this;
    }
    AccessSet& writeId(StableId id) {
        restricted = true;
        writes.push_back(id);
        return *this;
    }
    [[nodiscard]] bool canWrite(StableId id) const noexcept {
        return !restricted || std::ranges::find(writes, id) != writes.end();
    }
    [[nodiscard]] bool canRead(StableId id) const noexcept {
        return canWrite(id) || std::ranges::find(reads, id) != reads.end();
    }
    // 두 선언이 같은 컴포넌트를 동시에 만져도 되는가 (읽기+읽기만 허용). 선언 없는 쪽이 있으면 충돌로 본다.
    [[nodiscard]] bool conflictsWith(const AccessSet& other) const noexcept {
        if (!restricted || !other.restricted) {
            return true;
        }
        for (const StableId w : writes) {
            if (other.canRead(w)) {
                return true;
            }
        }
        for (const StableId w : other.writes) {
            if (canRead(w)) {
                return true;
            }
        }
        return false;
    }
};

} // namespace cytoryta
