#pragma once
// World 단위 결정론 난수 서비스 (Determinism 모듈). 출처: Genesyra core/random/RandomService — 같은 시드 공식.
// 생성기는 Axiontela 의 동결된 CounterRng (SplitMix64) 를 그대로 쓴다.
//
//   auto rng = world.resource<cytoryta::DeterministicRandom>().stream(kPurposeWander, stableKey);
//   float r = rng.unitF32();
//
// seed = mixSeed(mixSeed(mixSeed(worldSeed, tick), purpose), key). 상태는 (worldSeed, tick) 뿐이다 — 세이브 · 리플레이가
// 난수 상태를 저장할 필요가 없다. 키는 EntityId 가 아니라 응용의 안정 키를 권장한다 (로드 후에도 같은 수열).
// 같은 (틱, 목적, 키) 로 두 번 stream() 을 열면 같은 수열이 나온다: 한 틱에 같은 목적 · 키로 한 번만 연다.
// 목적 번호 (purpose) 의 의미는 응용이 정한다 (Genesyra 의 rnd::Purpose 값을 그대로 쓸 수 있다).
// <random> 의 분포 객체는 표준 라이브러리마다 결과가 달라 쓰지 않는다.

#include <axiontela/random/CounterRng.hpp>

#include <cytoryta/base/Types.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

using axiontela::random::CounterRng;
using axiontela::random::mixSeed;
using axiontela::random::splitMix64;

class DeterministicRandom {
public:
    explicit DeterministicRandom(u64 worldSeed) noexcept : m_worldSeed(worldSeed) {}

    void setTick(Tick t) noexcept { m_tick = t; }
    [[nodiscard]] Tick tick() const noexcept { return m_tick; }
    [[nodiscard]] u64 worldSeed() const noexcept { return m_worldSeed; }

    [[nodiscard]] CounterRng stream(u32 purpose, u64 key) const noexcept {
        u64 s = mixSeed(m_worldSeed, m_tick);
        s = mixSeed(s, static_cast<u64>(purpose));
        s = mixSeed(s, key);
        return CounterRng(s);
    }

private:
    u64 m_worldSeed;
    Tick m_tick = 0;
};

} // namespace cytoryta
