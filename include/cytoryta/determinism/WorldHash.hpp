#pragma once
// WorldHash — World 상태의 64비트 지문 (Determinism 모듈). 출처: Genesyra core/replay/WorldHash — 엔티티 · 컴포넌트 부분의
// 바이트 배치가 같다. 게임 전용 부분 (머리의 simVersion · seed, 지형, 오버레이) 은 header/tail 콜백으로 응용이 넣는다.
//
// 입력 순서 (★ 바꾸면 해시 골든이 전부 바뀐다 — WorldHashOptions::formatVersion 과 docs/DETERMINISM.md 를 같이 고친다)
//   1. 머리:   options.header(h) — 없으면 기본 머리: string "CYTWH", u64 formatVersion(1), u64 world tick
//   2. u64 엔티티 수
//   3. 엔티티를 안정 키 오름차순으로:
//        u64 key
//        Hashed 컴포넌트 (ComponentFlags::Hashed) 를 stableId 오름차순으로 (그 엔티티에 있는 것만):
//            u64 stableId, u64 version, reflect(HashVisitor)
//        u64 끝 표식 0xE0E0E0E0E0E0E0E0
//   4. options.tail(h) (선택)
//   안정 키: 기본은 EntityId.index (같은 생성 · 파괴 시퀀스면 같다). 저장 · 로드 뒤에도 같아야 하면 응용이 keyOf 로
//   영구 키 (Genesyra saveId) 를 준다 — 키가 없는 엔티티는 MissingStableKey, 중복은 DuplicateStableKey (조용히 빼지 않는다).
//   제외: Hashed 가 아닌 컴포넌트, 리소스, EntityId 의 generation (키가 index 일 때), 틱 로그.
//   구조 오류 (Hashed 풀인데 ComponentRegistry 에 없거나 해시 함수가 없음) 는 해시를 만들지 않고 오류를 돌려준다.
//
// Genesyra 레거시 배치 재현: header = {"SBXWH", kSimVersion, tick, worldSeed, paused 바이트}, keyOf = saveId,
// tail = 지형 · 오버레이 (Genesyra 어댑터가 넣는다). docs/MIGRATION.md 참고.
//
// 해시 함수: Axiontela 의 동결된 FNV-1a 64 (정수는 리틀 엔디안 — 플랫폼 · 엔디안 독립).
// 부동소수: HashVisitor 가 round(x × 1024) 로 양자화한다 — 그래도 플랫폼 간 동일성은 연산 자체가 같아야 한다 (DETERMINISM.md).
// 스레드 안전: 구조가 바뀌지 않는 World 를 읽기만 한다 (동기화 지점에서 부른다).

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <axiontela/utility/Fnv1a.hpp>

#include <cytoryta/base/Error.hpp>
#include <cytoryta/component/ComponentRegistry.hpp>
#include <cytoryta/entity/EntityId.hpp>
#include <cytoryta/world/World.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

inline constexpr u64 kWorldHashEntityEndMarker = 0xE0E0'E0E0'E0E0'E0E0ull;
inline constexpr u64 kWorldHashFormatVersion = 1;

struct WorldHashOptions {
    // 머리를 직접 쓴다 (없으면 기본 머리)
    std::function<void(axiontela::Fnv1a64&)> header;
    // 엔티티의 안정 키. 비어 있으면 EntityId.index. nullopt = 키 없음 (오류)
    std::function<std::optional<u64>(const World&, EntityId)> keyOf;
    // 해시에 넣을 엔티티를 고른다 (비어 있으면 모두). 예: 영구 키 컴포넌트를 가진 엔티티만
    std::function<bool(const World&, EntityId)> includeEntity;
    // 엔티티 뒤에 덧붙일 것 (지형 등)
    std::function<void(axiontela::Fnv1a64&)> tail;
};

struct EntityHash {
    u64 key = 0;
    EntityId entity{};
    u64 hash = 0;
};

[[nodiscard]] EcsResult<u64> computeWorldHash(const World& world, const ComponentRegistry& registry,
                                              const WorldHashOptions& options = {});
// 진단용: 엔티티별 해시 (키 오름차순). 두 실행의 divergence 를 엔티티 단위로 좁힐 때 쓴다.
[[nodiscard]] EcsResult<std::vector<EntityHash>> computeEntityHashes(const World& world,
                                                                     const ComponentRegistry& registry,
                                                                     const WorldHashOptions& options = {});
// 컴포넌트 하나의 해시 (stableId · version 을 포함하지 않는 값 부분만)
[[nodiscard]] EcsResult<u64> computeComponentHash(const World& world, const ComponentRegistry& registry, EntityId entity,
                                                  StableId component);

// "0x0123456789abcdef"
[[nodiscard]] std::string formatHash(u64 hash);
[[nodiscard]] EcsResult<u64> parseHash(std::string_view text);

} // namespace cytoryta
