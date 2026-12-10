#pragma once
// 컴포넌트 정의 (Component 모듈). 출처: Genesyra core/ecs/Component.hpp — 이름 · stableId · 플래그 비트가 같다.
//
//   struct Position { float x = 0, y = 0; };
//   template <class V> void reflect(V& v, Position& c) { v.field("x", c.x); v.field("y", c.y); }   // 선택
//   CYTORYTA_COMPONENT(Position, "game.position", 1, cytoryta::ComponentFlags::Persistent);         // 전역 네임스페이스에서
//
// 식별자 세 가지
//   ComponentTypeId  런타임 배열 인덱스. 처음 쓰인 순서로 매겨진다 → 저장 · 전송 · 해시에 절대 쓰지 않는다.
//   StableId         fnv1a64(name) (Axiontela 의 동결된 FNV-1a). 영구. 세이브 · 네트워크 · 해시 · 리플레이.
//   name             "game.position". JSON · 로그 · 에디터.
// 컴파일러 RTTI (typeid) 나 등록 순서를 영구 식별자로 쓰지 않는다.
//
// 타입 요구 (concept Component)
//   - 이동 생성 · 이동 대입 가능 (move-only 가능). 복사 가능은 선택 (World::clone 만 요구).
//   - 기본 생성은 선택 (World::emplaceDefaultRaw · 태그 저장 최적화만 요구).
//   - over-aligned 타입 가능 (std::vector 의 정렬 할당). 빈 타입 (태그) 은 데이터 없이 저장한다 (storage/ComponentPool.hpp).
//   - 생성자 · 소멸자는 저장소가 정확히 부른다 — memcpy 로 옮긴다고 가정하지 않는다.

#include <concepts>
#include <string_view>
#include <type_traits>

#include <axiontela/utility/Fnv1a.hpp>

#include <cytoryta/base/Types.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

using ComponentTypeId = u16;
using StableId = u64;
using ComponentId = StableId; // 스펙 이름: 영구 컴포넌트 식별자

inline constexpr ComponentTypeId kInvalidComponentTypeId = 0xFFFF;

// 비트 플래그. ★ 비트 값은 Genesyra 와 같고 바꾸지 않는다 (저장 데이터 · 해시 대상 판정).
enum class ComponentFlags : u32 {
    None = 0,
    Replicated = 1u << 0,    // 복제 대상 (Replication 어댑터가 본다)
    Persistent = 1u << 1,    // 저장 대상
    Hashed = 1u << 2,        // WorldHash 대상 (Persistent 면 자동으로 켜진다)
    EditorVisible = 1u << 3, // Inspector 표시
    ServerOnly = 1u << 4,    // 권위 측에만 존재
    ClientOnly = 1u << 5,    // 비권위 측에만 존재
    NotHashed = 1u << 6,     // Persistent 이지만 해시에서 뺀다 — 등록 옆에 사유 주석 필수
    Singleton = 1u << 7,     // 월드에 하나 (Genesyra WorldState)
};

constexpr ComponentFlags operator|(ComponentFlags a, ComponentFlags b) noexcept {
    return static_cast<ComponentFlags>(static_cast<u32>(a) | static_cast<u32>(b));
}
constexpr ComponentFlags operator&(ComponentFlags a, ComponentFlags b) noexcept {
    return static_cast<ComponentFlags>(static_cast<u32>(a) & static_cast<u32>(b));
}
constexpr bool hasFlag(ComponentFlags set, ComponentFlags f) noexcept {
    return (set & f) != ComponentFlags::None;
}

// 선언된 플래그에서 실제 적용 플래그를 만든다: Persistent → Hashed (NotHashed 가 없으면).
constexpr ComponentFlags effectiveFlags(ComponentFlags declared) noexcept {
    ComponentFlags f = declared;
    if (hasFlag(f, ComponentFlags::Persistent) && !hasFlag(f, ComponentFlags::NotHashed)) {
        f = f | ComponentFlags::Hashed;
    }
    if (hasFlag(f, ComponentFlags::NotHashed)) {
        f = static_cast<ComponentFlags>(static_cast<u32>(f) & ~static_cast<u32>(ComponentFlags::Hashed));
    }
    return f;
}

// 이름 규칙: <namespace>.<name>, 소문자 · 숫자 · '_' · '.' 만, 점 하나 이상, 점으로 시작/끝/연속 금지, 128 바이트 이하.
constexpr bool isValidComponentName(std::string_view n) noexcept {
    if (n.empty() || n.size() > 128 || n.front() == '.' || n.back() == '.') {
        return false;
    }
    bool dot = false;
    char prev = '\0';
    for (const char c : n) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.';
        if (!ok || (c == '.' && prev == '.')) {
            return false;
        }
        dot = dot || c == '.';
        prev = c;
    }
    return dot;
}

[[nodiscard]] constexpr StableId stableIdFromName(std::string_view name) noexcept {
    return axiontela::fnv1a64(name);
}

// 기본 템플릿은 정의하지 않는다 — CYTORYTA_COMPONENT 로 특수화되지 않은 타입은 컴포넌트가 아니다.
template <class T>
struct ComponentTraits;

template <class T>
concept Component = requires {
    { ComponentTraits<T>::kName } -> std::convertible_to<std::string_view>;
    { ComponentTraits<T>::kStableId } -> std::convertible_to<StableId>;
    { ComponentTraits<T>::kVersion } -> std::convertible_to<u16>;
    { ComponentTraits<T>::kFlags } -> std::convertible_to<ComponentFlags>;
} && std::is_object_v<T> && !std::is_const_v<T> && std::is_move_constructible_v<T> && std::is_move_assignable_v<T> &&
                    std::is_destructible_v<T>;

// 빈 타입 (태그): 저장소가 값 배열을 두지 않는다
template <class T>
inline constexpr bool kIsTagComponent = std::is_empty_v<T> && std::is_default_constructible_v<T>;

namespace detail {
ComponentTypeId allocateComponentTypeId() noexcept;
} // namespace detail

// 프로세스 안에서 T 의 런타임 인덱스. 스레드 안전 (함수 지역 static).
// 주의 (동적 라이브러리): 같은 T 를 서로 다른 DLL/so 의 템플릿에서 처음 쓰면 그 모듈마다 다른 값이 될 수 있다 — 같은 World
// 를 쓰는 템플릿 코드는 한 바이너리에 둔다 (docs/ARCHITECTURE.md "동적 라이브러리").
template <Component T>
ComponentTypeId componentTypeId() noexcept {
    static const ComponentTypeId id = detail::allocateComponentTypeId();
    return id;
}

template <Component T>
inline constexpr StableId stableIdOf = ComponentTraits<T>::kStableId;

} // namespace cytoryta

// 전역 네임스페이스에서 호출한다. Type 은 완전한 이름으로.
#define CYTORYTA_COMPONENT(Type, Name, Version, DeclaredFlags)                                                         \
    template <>                                                                                                        \
    struct cytoryta::ComponentTraits<Type> {                                                                           \
        static_assert(::cytoryta::isValidComponentName(Name), "component name rule violated (docs/API.md)");          \
        static_assert((Version) >= 1, "component version starts at 1");                                               \
        static constexpr std::string_view kName = Name;                                                                \
        static constexpr ::cytoryta::StableId kStableId = ::cytoryta::stableIdFromName(Name);                          \
        static constexpr ::cytoryta::u16 kVersion = (Version);                                                         \
        static constexpr ::cytoryta::ComponentFlags kFlags = ::cytoryta::effectiveFlags(DeclaredFlags);                \
    }
