#pragma once
// 리플렉션 계약 (Component 모듈). 출처: Genesyra core/ecs/Reflection.hpp — 같은 함수 모양 · 같은 힌트 값.
//
// 컴포넌트마다 자유 함수 하나를 쓴다 (ADL 로 찾는다):
//
//   template <class V> void reflect(V& v, Energy& c) {
//       v.field("value", c.value, cytoryta::Hint::None, cytoryta::FieldMeta::range(0, 1000));
//       v.field("max",   c.max);
//   }
//
// 같은 함수가 해시 (HashVisitor), 필드 목록 (ComponentRegistry), (계획) 직렬화 · Inspector 가 된다.
// C++23 에 범용 정적 리플렉션이 없으므로 이 명시적 방문 함수가 계약이다.
// 쓰기 전용 Visitor (HashVisitor 등) 는 const 객체를 받으므로 visitConst() 를 거친다 — 그 Visitor 들은 값을 바꾸지
// 않는다는 것이 계약이다. 빈 타입 (태그) 은 reflect 없이도 Reflectable 이다 (필드 0 개).

#include <concepts>
#include <limits>
#include <string_view>
#include <type_traits>

#include <cytoryta/base/Types.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

// 필드 표시 힌트. 0~5 는 Genesyra 와 같은 값. 6~127 은 Cytoryta 가 앞으로 쓰고, 128~255 는 응용이 자유롭게 쓴다
// (예: Genesyra 어댑터의 PrefabRef = Hint{6}, BehaviorRef = Hint{7} 은 Genesyra 값 그대로 static_cast 로 쓴다).
enum class Hint : u8 {
    None = 0,
    Position = 1,  // 공간 좌표
    Angle = 2,     // 라디안
    EntityRef = 3, // EntityId 필드 — 저장 · 전송 시 응용의 안정 키로 바꿔야 한다
    Color = 4,     // RGBA8 u32
    Percent = 5,   // 0..1
    UserBegin = 128,
};

struct FieldMeta {
    f64 min = -std::numeric_limits<f64>::infinity();
    f64 max = std::numeric_limits<f64>::infinity();
    bool hasRange = false;
    u8 quantizeBits = 0;        // 0 = 양자화 없음
    std::string_view unit = {}; // 표시용 ("m/s", "tick")

    static constexpr FieldMeta range(f64 lo, f64 hi) noexcept {
        FieldMeta m;
        m.min = lo;
        m.max = hi;
        m.hasRange = true;
        return m;
    }
};

// 힌트 자리에는 cytoryta::Hint 또는 응용이 정의한 1바이트 열거형 (예: Genesyra 의 sbx::ecs::Hint — PrefabRef 등
// 게임 전용 값을 가진다) 이 올 수 있다. 내장 Visitor 는 그 값을 바탕 숫자 그대로 cytoryta::Hint 로 본다.
template <class H>
concept HintType = std::is_enum_v<H> && sizeof(H) == 1;

template <HintType H>
[[nodiscard]] constexpr Hint toHint(H h) noexcept {
    return static_cast<Hint>(static_cast<u8>(h));
}

namespace detail {
// Reflectable 개념 검사용. 어떤 필드 타입이든 받아서 버린다.
struct NullVisitor {
    template <class F>
    void field(std::string_view, F&) {}
    template <class F, HintType H>
    void field(std::string_view, F&, H, const FieldMeta& = {}) {}
};
} // namespace detail

template <class T>
concept HasReflect = requires(detail::NullVisitor& v, T& t) { reflect(v, t); };

template <class T>
concept Reflectable = HasReflect<T> || std::is_empty_v<T>;

// 방문 (빈 타입은 아무 필드도 방문하지 않는다)
template <class V, Reflectable T>
void visit(V& visitor, T& object) {
    if constexpr (HasReflect<T>) {
        reflect(visitor, object);
    }
}

// 쓰기 전용 Visitor 로 const 객체를 순회한다. Visitor 는 값을 바꾸지 않아야 한다.
template <class V, Reflectable T>
void visitConst(V& visitor, const T& object) {
    if constexpr (HasReflect<T>) {
        reflect(visitor, const_cast<T&>(object)); // NOLINT(cppcoreguidelines-pro-type-const-cast)
    }
}

} // namespace cytoryta
