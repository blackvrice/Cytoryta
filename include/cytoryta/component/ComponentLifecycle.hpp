#pragma once
// 타입 소거된 컴포넌트 객체 수명 연산 테이블 (Component 모듈).
// Archetype / Chunk 저장소와 런타임 컴포넌트가 생성자 · 이동 · 복사 · 소멸자를 안전하게 호출할 수 있도록 한다.
//
// 규칙
// - Trivially Copyable 이 아닌 타입에 절대 memcpy 를 쓰지 않는다.
// - Move-only, Over-aligned, Non-trivial, Empty(Tag) 타입 모두 정확히 처리한다.
// - 스레드 안전: 불변 함수 포인터 테이블 (값 타입).

#include <cstring>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

#include <cytoryta/component/Component.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

using ComponentDefaultConstructFn = void (*)(void* dst);
using ComponentMoveConstructFn = void (*)(void* dst, void* src);
using ComponentMoveAssignFn = void (*)(void* dst, void* src);
using ComponentCopyConstructFn = void (*)(void* dst, const void* src);
using ComponentDestroyFn = void (*)(void* ptr) noexcept;
using ComponentRelocateFn = void (*)(void* dst, void* src);

struct ComponentLifecycle {
    usize size = 0;
    usize align = 1;
    bool tag = false;
    bool triviallyCopyable = false;
    bool triviallyDestructible = false;
    bool nothrowMoveConstructible = false;
    bool nothrowMoveAssignable = false;
    bool copyable = false;
    bool defaultConstructible = false;

    ComponentDefaultConstructFn defaultConstruct = nullptr;
    ComponentMoveConstructFn moveConstruct = nullptr;
    ComponentMoveAssignFn moveAssign = nullptr;
    ComponentCopyConstructFn copyConstruct = nullptr;
    ComponentDestroyFn destroy = nullptr;
    // src 에서 dst 로 객체를 이동 생성한 뒤 src 를 소멸한다 (Chunk/Archetype 이동 최적화)
    ComponentRelocateFn relocate = nullptr;

    template <Component T>
    [[nodiscard]] static ComponentLifecycle of() noexcept {
        ComponentLifecycle lc;
        lc.size = sizeof(T);
        lc.align = alignof(T);
        lc.tag = kIsTagComponent<T>;
        lc.triviallyCopyable = std::is_trivially_copyable_v<T>;
        lc.triviallyDestructible = std::is_trivially_destructible_v<T>;
        lc.nothrowMoveConstructible = std::is_nothrow_move_constructible_v<T>;
        lc.nothrowMoveAssignable = std::is_nothrow_move_assignable_v<T>;
        lc.copyable = std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T>;
        lc.defaultConstructible = std::is_default_constructible_v<T>;

        if constexpr (std::is_default_constructible_v<T>) {
            lc.defaultConstruct = [](void* dst) { ::new (dst) T(); };
        }
        lc.moveConstruct = [](void* dst, void* src) {
            if constexpr (std::is_trivially_copyable_v<T>) {
                std::memcpy(dst, src, sizeof(T));
            } else {
                ::new (dst) T(std::move(*static_cast<T*>(src)));
            }
        };
        lc.moveAssign = [](void* dst, void* src) {
            if constexpr (std::is_trivially_copyable_v<T>) {
                std::memcpy(dst, src, sizeof(T));
            } else {
                *static_cast<T*>(dst) = std::move(*static_cast<T*>(src));
            }
        };
        if constexpr (std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T>) {
            lc.copyConstruct = [](void* dst, const void* src) {
                if constexpr (std::is_trivially_copyable_v<T>) {
                    std::memcpy(dst, src, sizeof(T));
                } else {
                    ::new (dst) T(*static_cast<const T*>(src));
                }
            };
        }
        lc.destroy = [](void* ptr) noexcept {
            if constexpr (!std::is_trivially_destructible_v<T>) {
                std::destroy_at(static_cast<T*>(ptr));
            } else {
                (void)ptr;
            }
        };
        lc.relocate = [](void* dst, void* src) {
            if constexpr (std::is_trivially_copyable_v<T>) {
                std::memcpy(dst, src, sizeof(T));
            } else {
                T* s = static_cast<T*>(src);
                ::new (dst) T(std::move(*s));
                std::destroy_at(s);
            }
        };
        return lc;
    }
};

} // namespace cytoryta
