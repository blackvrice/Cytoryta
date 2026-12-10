#pragma once
// 리플렉션 → FNV-1a 해시 (Component 모듈). 출처: Genesyra core/serialization/HashVisitor.hpp — 같은 입력은 같은 바이트를
// 먹인다 (Oracle 시험이 Genesyra 의 실제 HashVisitor 와 비교한다).
//
// H1  float 은 round(x × 1024) 를 int64 로 먹인다 (raw 비트 금지 — -0.0/0.0, NaN 페이로드 차이를 지운다).
//     NaN · 무한대 · 범위 밖은 고정 표식 kNonFiniteMarker.
// H2  필드 이름은 먹이지 않는다 — 순서가 곧 구조다. 필드 순서를 바꾸면 해시가 바뀐다 (= 컴포넌트 버전 변경).
// H3  정수는 64비트 리틀 엔디안으로 넓혀 먹인다 (부호 있는 것은 i64, 없는 것은 u64) — 플랫폼 · 엔디안 독립.
// H4  가변 길이 (배열 · SmallVector · std::vector · FixedString) 는 길이를 먼저 먹인다.
//
// 지원 필드 타입: bool, 정수, f32/f64, enum, axiontela::Vec2/Vec2i, EntityId (raw 64비트 — 저장 키로 바꾸려면 응용이 따로),
// std::array, axiontela::SmallVector, std::vector, axiontela::FixedString, reflect() 를 가진 중첩 구조체,
// 그리고 ADL 함수 `void cytorytaHashField(axiontela::Fnv1a64&, const F&)` 를 정의한 사용자 타입.
// 그 밖의 타입은 컴파일 오류다 (조용히 빼지 않는다).

#include <array>
#include <cmath>
#include <string_view>
#include <type_traits>
#include <vector>

#include <axiontela/collections/FixedString.hpp>
#include <axiontela/collections/SmallVector.hpp>
#include <axiontela/math/Vec2.hpp>
#include <axiontela/utility/Fnv1a.hpp>

#include <cytoryta/component/Reflection.hpp>
#include <cytoryta/entity/EntityId.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

namespace detail {
template <class F>
struct IsStdArray : std::false_type {};
template <class F, std::size_t N>
struct IsStdArray<std::array<F, N>> : std::true_type {};
template <class F>
struct IsSmallVector : std::false_type {};
template <class F, axiontela::usize N>
struct IsSmallVector<axiontela::SmallVector<F, N>> : std::true_type {};
template <class F>
struct IsStdVector : std::false_type {};
template <class F, class A>
struct IsStdVector<std::vector<F, A>> : std::true_type {};
template <class F>
struct IsFixedString : std::false_type {};
template <axiontela::usize N>
struct IsFixedString<axiontela::FixedString<N>> : std::true_type {};
} // namespace detail

template <class F>
concept CustomHashField = requires(axiontela::Fnv1a64& h, const F& v) { cytorytaHashField(h, v); };

class HashVisitor {
public:
    static constexpr f64 kFloatScale = 1024.0;
    static constexpr u64 kNonFiniteMarker = 0x7FF8'DEAD'BEEF'0001ull;

    explicit HashVisitor(axiontela::Fnv1a64& h) noexcept : m_hash(h) {}

    // 힌트 · 메타는 해시에 들어가지 않는다 (H2). 힌트는 cytoryta::Hint 또는 응용의 1바이트 열거형 (Reflection.hpp)
    template <class F>
    void field(std::string_view /*name*/, F& value) {
        feed(m_hash, value);
    }
    template <class F, HintType H>
    void field(std::string_view /*name*/, F& value, H, const FieldMeta& = {}) {
        feed(m_hash, value);
    }

    static void feedFloat(axiontela::Fnv1a64& h, f64 x) noexcept {
        const f64 scaled = x * kFloatScale;
        if (!std::isfinite(scaled) || std::fabs(scaled) >= 9.0e18) {
            h.u64le(kNonFiniteMarker);
            return;
        }
        h.i64le(static_cast<i64>(std::llround(scaled)));
    }

    template <class F>
    static void feed(axiontela::Fnv1a64& h, const F& v) {
        if constexpr (std::is_same_v<F, bool>) {
            h.byte(v ? 1 : 0);
        } else if constexpr (std::is_floating_point_v<F>) {
            feedFloat(h, static_cast<f64>(v));
        } else if constexpr (std::is_enum_v<F>) {
            h.i64le(static_cast<i64>(static_cast<std::underlying_type_t<F>>(v)));
        } else if constexpr (std::is_integral_v<F> && std::is_signed_v<F>) {
            h.i64le(static_cast<i64>(v));
        } else if constexpr (std::is_integral_v<F>) {
            h.u64le(static_cast<u64>(v));
        } else if constexpr (std::is_same_v<F, axiontela::Vec2>) {
            feedFloat(h, v.x);
            feedFloat(h, v.y);
        } else if constexpr (std::is_same_v<F, axiontela::Vec2i>) {
            h.i64le(v.x);
            h.i64le(v.y);
        } else if constexpr (std::is_same_v<F, EntityId>) {
            h.u64le(v.raw);
        } else if constexpr (detail::IsFixedString<F>::value) {
            h.u64le(static_cast<u64>(v.size()));
            h.string(v.view());
        } else if constexpr (detail::IsStdArray<F>::value || detail::IsSmallVector<F>::value ||
                             detail::IsStdVector<F>::value) {
            h.u64le(static_cast<u64>(v.size())); // 길이를 먼저: [a][b,c] 와 [a,b][c] 구분
            for (const auto& e : v) {
                feed(h, e);
            }
        } else if constexpr (CustomHashField<F>) {
            cytorytaHashField(h, v);
        } else if constexpr (HasReflect<F>) {
            HashVisitor nested(h);
            visitConst(nested, v);
        } else {
            static_assert(sizeof(F) == 0, "HashVisitor: unsupported field type (see component/HashVisitor.hpp)");
        }
    }

private:
    axiontela::Fnv1a64& m_hash;
};

template <Reflectable T>
void hashComponent(axiontela::Fnv1a64& h, const T& component) {
    HashVisitor v(h);
    visitConst(v, component);
}

} // namespace cytoryta
