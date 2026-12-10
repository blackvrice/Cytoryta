#pragma once
// World 단위 리소스 (World 모듈). 엔티티가 아닌 월드 하나에 하나뿐인 데이터 — 시뮬레이션 시간, 난수 상태, 설정, 통계.
// 출처: Genesyra Registry 의 emplaceResource/tryResource/resource.
//
//   world.resources().emplace<SimulationConfig>(cfg);
//   if (auto* c = world.resources().tryGet<SimulationConfig>()) { ... }
//
// 파일 · 텍스처 · 오디오 같은 에셋 관리와는 다르다 (그것은 상위 애플리케이션 · 별도 SDK).
// 리소스 타입 번호는 프로세스 로컬 런타임 값이다 (저장하지 않는다).
// [계획 v0.2] Scheduler 의 읽기 · 쓰기 충돌 분석에 리소스 접근을 포함한다. v0.1 에서는 AccessSet 이 리소스를 다루지 않는다.

#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

#include <cytoryta/base/Assert.hpp>
#include <cytoryta/base/Error.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

namespace detail {
u32 allocateResourceTypeId() noexcept;
template <class R>
u32 resourceTypeId() noexcept {
    static const u32 id = allocateResourceTypeId();
    return id;
}
struct ResourceHolderBase {
    ResourceHolderBase() = default;
    ResourceHolderBase(const ResourceHolderBase&) = delete;
    ResourceHolderBase& operator=(const ResourceHolderBase&) = delete;
    virtual ~ResourceHolderBase() = default;
    [[nodiscard]] virtual std::unique_ptr<ResourceHolderBase> clone() const = 0; // 복사할 수 없으면 nullptr
};
template <class R>
struct ResourceHolder final : ResourceHolderBase {
    template <class... A>
    explicit ResourceHolder(A&&... a) : value(std::forward<A>(a)...) {}
    [[nodiscard]] std::unique_ptr<ResourceHolderBase> clone() const override {
        if constexpr (std::is_copy_constructible_v<R>) {
            return std::make_unique<ResourceHolder<R>>(value);
        } else {
            return nullptr;
        }
    }
    R value;
};
} // namespace detail

class WorldResources {
public:
    WorldResources() = default;
    WorldResources(const WorldResources&) = delete;
    WorldResources& operator=(const WorldResources&) = delete;
    WorldResources(WorldResources&&) noexcept = default;
    WorldResources& operator=(WorldResources&&) noexcept = default;
    ~WorldResources() = default;

    // 있으면 교체한다
    template <class R, class... Args>
    R& emplace(Args&&... args) {
        const u32 id = detail::resourceTypeId<R>();
        auto holder = std::make_unique<detail::ResourceHolder<R>>(std::forward<Args>(args)...); // 실패해도 상태 그대로
        if (id >= m_items.size()) {
            m_items.resize(static_cast<usize>(id) + 1);
        }
        m_items[id] = std::move(holder);
        return static_cast<detail::ResourceHolder<R>&>(*m_items[id]).value;
    }
    template <class R>
    [[nodiscard]] R* tryGet() noexcept {
        const u32 id = detail::resourceTypeId<R>();
        if (id >= m_items.size() || !m_items[id]) {
            return nullptr;
        }
        return &static_cast<detail::ResourceHolder<R>&>(*m_items[id]).value;
    }
    template <class R>
    [[nodiscard]] const R* tryGet() const noexcept {
        const u32 id = detail::resourceTypeId<R>();
        if (id >= m_items.size() || !m_items[id]) {
            return nullptr;
        }
        return &static_cast<const detail::ResourceHolder<R>&>(*m_items[id]).value;
    }
    template <class R>
    [[nodiscard]] R& get() noexcept {
        R* r = tryGet<R>();
        CYTORYTA_VERIFY(r != nullptr, "resource is not registered in this world");
        return *r;
    }
    template <class R>
    [[nodiscard]] const R& get() const noexcept {
        const R* r = tryGet<R>();
        CYTORYTA_VERIFY(r != nullptr, "resource is not registered in this world");
        return *r;
    }
    template <class R>
    [[nodiscard]] bool contains() const noexcept {
        return tryGet<R>() != nullptr;
    }
    template <class R>
    bool remove() noexcept {
        const u32 id = detail::resourceTypeId<R>();
        if (id >= m_items.size() || !m_items[id]) {
            return false;
        }
        m_items[id].reset();
        return true;
    }

    [[nodiscard]] usize size() const noexcept;
    void clear() noexcept { m_items.clear(); }
    [[nodiscard]] EcsResult<WorldResources> clone() const;

private:
    std::vector<std::unique_ptr<detail::ResourceHolderBase>> m_items;
};

} // namespace cytoryta
