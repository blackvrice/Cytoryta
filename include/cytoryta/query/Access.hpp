#pragma once
// Query 접근 토큰 (Query 모듈). 출처: Genesyra core/ecs/View.hpp 의 Read/Write/Exclude + With · Optional.
//
//   world.query<Position, const Velocity>()                  // Position 쓰기 (T&), Velocity 읽기 (const T&)
//   world.view<Write<Position>, Read<Velocity>, Exclude<Dead>>()   // Genesyra 형식 (같은 결과)
//
//   T / Write<T>         필수, T& 를 받는다. 그 엔티티의 changed 틱을 World 틱으로 갱신한다 (변경 감지의 근거).
//   const T / Read<T>    필수, const T& 를 받는다. changed 를 건드리지 않는다.
//   With<T>              필수, 값을 받지 않는다.
//   Exclude<T> = Without<T>  T 가 있는 엔티티는 건너뛴다.
//   Optional<T>          const T* (없으면 nullptr).   OptionalWrite<T>  T* (있으면 changed 갱신).

#include <tuple>
#include <type_traits>

#include <cytoryta/component/Component.hpp>
#include <cytoryta/entity/EntityId.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

template <Component T>
struct Read {
    using type = T;
    static constexpr bool kWrite = false;
};
template <Component T>
struct Write {
    using type = T;
    static constexpr bool kWrite = true;
};
template <Component T>
struct With {
    using type = T;
};
template <Component T>
struct Exclude {
    using type = T;
};
template <Component T>
using Without = Exclude<T>;
template <Component T>
struct Optional {
    using type = T;
};
template <Component T>
struct OptionalWrite {
    using type = T;
};

namespace detail {

enum class AccessRole : u8 { Read, Write, With, Exclude, Optional, OptionalWrite };

template <class A>
struct AccessTraits; // 토큰만

template <class T>
struct AccessTraits<Read<T>> {
    static constexpr AccessRole kRole = AccessRole::Read;
    using type = T;
    using Output = std::tuple<const T&>;
};
template <class T>
struct AccessTraits<Write<T>> {
    static constexpr AccessRole kRole = AccessRole::Write;
    using type = T;
    using Output = std::tuple<T&>;
};
template <class T>
struct AccessTraits<With<T>> {
    static constexpr AccessRole kRole = AccessRole::With;
    using type = T;
    using Output = std::tuple<>;
};
template <class T>
struct AccessTraits<Exclude<T>> {
    static constexpr AccessRole kRole = AccessRole::Exclude;
    using type = T;
    using Output = std::tuple<>;
};
template <class T>
struct AccessTraits<Optional<T>> {
    static constexpr AccessRole kRole = AccessRole::Optional;
    using type = T;
    using Output = std::tuple<const T*>;
};
template <class T>
struct AccessTraits<OptionalWrite<T>> {
    static constexpr AccessRole kRole = AccessRole::OptionalWrite;
    using type = T;
    using Output = std::tuple<T*>;
};

template <class A>
concept AccessToken = requires { AccessTraits<A>::kRole; };

// query<Ts...> 의 인자를 토큰으로: T → Write<T>, const T → Read<T>, 토큰은 그대로
template <class T>
struct NormalizeAccess {
    using type = std::conditional_t<std::is_const_v<T>, Read<std::remove_const_t<T>>, Write<std::remove_const_t<T>>>;
};
template <class T>
struct NormalizeAccess<Read<T>> {
    using type = Read<T>;
};
template <class T>
struct NormalizeAccess<Write<T>> {
    using type = Write<T>;
};
template <class T>
struct NormalizeAccess<With<T>> {
    using type = With<T>;
};
template <class T>
struct NormalizeAccess<Exclude<T>> {
    using type = Exclude<T>;
};
template <class T>
struct NormalizeAccess<Optional<T>> {
    using type = Optional<T>;
};
template <class T>
struct NormalizeAccess<OptionalWrite<T>> {
    using type = OptionalWrite<T>;
};

template <class A>
inline constexpr bool kRequired = AccessTraits<A>::kRole == AccessRole::Read ||
                                  AccessTraits<A>::kRole == AccessRole::Write ||
                                  AccessTraits<A>::kRole == AccessRole::With;
template <class A>
inline constexpr bool kWrites =
    AccessTraits<A>::kRole == AccessRole::Write || AccessTraits<A>::kRole == AccessRole::OptionalWrite;

} // namespace detail

} // namespace cytoryta
