#pragma once
// 컴포넌트 레지스트리 (Component 모듈). 출처: Genesyra core/ecs/ComponentCatalog — 그 중 범용 부분 (이름 · stableId ·
// 버전 · 플래그 · 크기 · 정렬 · 필드 목록 · 해시). JSON · 바이너리 · 동적 (스크립트) 컴포넌트는 Genesyra 에 남는다
// (Serivexa 기반 Cytoryta::Serialization 은 v0.5 계획 — docs/roadmap/ROADMAP.md).
//
//   cytoryta::ComponentRegistry registry;
//   if (auto r = registry.add<Position>(); !r) { ... r.error() ... }
//   const ComponentDescriptor* d = registry.find("game.position");
//
// 등록은 명시적이다. 정적 초기화로 자동 등록하지 않는다 — 정적 라이브러리에서 참조되지 않은 번역 단위의 초기화가
// 사라질 수 있고, 초기화 순서가 플랫폼마다 다르다. 레지스트리 내용이 실행마다 달라지면 안 된다.
// 순회 순서는 항상 stableId 오름차순이다 (등록 순서와 무관 — 결정론).
//
// 스레드 안전: 등록은 한 스레드에서. 등록이 끝난 뒤 여러 스레드가 find/all 을 불러도 된다.

#include <span>
#include <string_view>
#include <type_traits>
#include <vector>

#include <cytoryta/base/Error.hpp>
#include <cytoryta/component/Component.hpp>
#include <cytoryta/component/ComponentLifecycle.hpp>
#include <cytoryta/component/HashVisitor.hpp>
#include <cytoryta/component/Reflection.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

// 열거자 Entity 는 범위가 있는 이름이라 전역 별칭 cytoryta::Entity 를 가리지 않는다 — GCC 14 의 -Wshadow 오탐만 끈다
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
#endif
enum class FieldKind : u8 { Bool, SignedInt, UnsignedInt, Float, Enum, Vec2, Vec2i, Entity, String, Sequence, Struct, Custom };
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

struct FieldDescriptor {
    std::string_view name; // reflect 가 넘긴 정적 문자열
    FieldKind kind = FieldKind::Custom;
    Hint hint = Hint::None;
    FieldMeta meta{};
    u32 size = 0; // sizeof(필드 타입)
};

using ComponentHashFn = void (*)(const void* component, axiontela::Fnv1a64& h);

struct ComponentDescriptor {
    std::string_view name;
    StableId stableId = 0;
    u16 version = 0;
    ComponentFlags flags = ComponentFlags::None;
    ComponentTypeId typeId = kInvalidComponentTypeId;
    usize size = 0;
    usize align = 0;
    bool tag = false;                  // 빈 타입 — 값을 저장하지 않는다
    bool triviallyCopyable = false;
    bool copyable = false;
    bool defaultConstructible = false;
    bool reflectable = false;          // reflect() 가 있다 (또는 빈 타입)
    ComponentHashFn hash = nullptr;    // reflectable 일 때만
    ComponentLifecycle lifecycle{};    // 타입 소거된 생성/이동/복사/소멸 테이블
    std::vector<FieldDescriptor> fields; // reflect 순서

    [[nodiscard]] const FieldDescriptor* findField(std::string_view fieldName) const noexcept {
        for (const FieldDescriptor& f : fields) {
            if (f.name == fieldName) {
                return &f;
            }
        }
        return nullptr;
    }
};

namespace detail {

template <class F>
constexpr FieldKind fieldKindOf() noexcept {
    if constexpr (std::is_same_v<F, bool>) {
        return FieldKind::Bool;
    } else if constexpr (std::is_floating_point_v<F>) {
        return FieldKind::Float;
    } else if constexpr (std::is_enum_v<F>) {
        return FieldKind::Enum;
    } else if constexpr (std::is_integral_v<F> && std::is_signed_v<F>) {
        return FieldKind::SignedInt;
    } else if constexpr (std::is_integral_v<F>) {
        return FieldKind::UnsignedInt;
    } else if constexpr (std::is_same_v<F, axiontela::Vec2>) {
        return FieldKind::Vec2;
    } else if constexpr (std::is_same_v<F, axiontela::Vec2i>) {
        return FieldKind::Vec2i;
    } else if constexpr (std::is_same_v<F, EntityId>) {
        return FieldKind::Entity;
    } else if constexpr (IsFixedString<F>::value) {
        return FieldKind::String;
    } else if constexpr (IsStdArray<F>::value || IsSmallVector<F>::value || IsStdVector<F>::value) {
        return FieldKind::Sequence;
    } else if constexpr (HasReflect<F>) {
        return FieldKind::Struct;
    } else {
        return FieldKind::Custom;
    }
}

struct FieldListVisitor {
    std::vector<FieldDescriptor>& out;
    template <class F>
    void field(std::string_view name, F& value) {
        field(name, value, Hint::None);
    }
    template <class F, HintType H>
    void field(std::string_view name, F&, H hint, const FieldMeta& meta = {}) {
        out.push_back(FieldDescriptor{name, fieldKindOf<F>(), toHint(hint), meta, static_cast<u32>(sizeof(F))});
    }
};

} // namespace detail

class ComponentRegistry {
public:
    // 같은 이름 재등록 → DuplicateComponent, 다른 이름인데 stableId 충돌 → StableIdCollision.
    // Hashed 플래그인데 Reflectable 이 아니면 → InvalidArgument (해시에서 조용히 빠지지 않게).
    template <Component T>
    EcsResult<void> add() {
        using Tr = ComponentTraits<T>;
        ComponentDescriptor d;
        d.name = Tr::kName;
        d.stableId = Tr::kStableId;
        d.version = Tr::kVersion;
        d.flags = Tr::kFlags;
        d.typeId = componentTypeId<T>();
        d.size = sizeof(T);
        d.align = alignof(T);
        d.tag = kIsTagComponent<T>;
        d.triviallyCopyable = std::is_trivially_copyable_v<T>;
        d.copyable = std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T>;
        d.defaultConstructible = std::is_default_constructible_v<T>;
        d.lifecycle = ComponentLifecycle::of<T>();
        if constexpr (Reflectable<T>) {
            d.reflectable = true;
            d.hash = [](const void* c, axiontela::Fnv1a64& h) { hashComponent(h, *static_cast<const T*>(c)); };
            if constexpr (HasReflect<T> && std::is_default_constructible_v<T>) {
                T probe{};
                detail::FieldListVisitor v{d.fields};
                reflect(v, probe);
            }
        }
        return insert(std::move(d));
    }

    // 런타임 동적 컴포넌트 등록 (typeId 가 kInvalidComponentTypeId 면 새 ID 를 할당한다).
    EcsResult<ComponentTypeId> registerRuntime(ComponentDescriptor descriptor);

    [[nodiscard]] const ComponentDescriptor* find(StableId id) const noexcept;
    [[nodiscard]] const ComponentDescriptor* find(std::string_view name) const noexcept;
    [[nodiscard]] const ComponentDescriptor* findByTypeId(ComponentTypeId typeId) const noexcept;
    template <Component T>
    [[nodiscard]] const ComponentDescriptor* find() const noexcept {
        return find(stableIdOf<T>);
    }
    [[nodiscard]] bool contains(StableId id) const noexcept { return find(id) != nullptr; }
    // stableId 오름차순
    [[nodiscard]] std::span<const ComponentDescriptor> all() const noexcept { return m_descriptors; }
    [[nodiscard]] usize size() const noexcept { return m_descriptors.size(); }

private:
    EcsResult<void> insert(ComponentDescriptor descriptor);

    std::vector<ComponentDescriptor> m_descriptors; // stableId 정렬 유지
};

} // namespace cytoryta
