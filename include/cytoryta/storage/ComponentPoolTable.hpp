#pragma once
// 한 World 의 컴포넌트 풀 표 (Storage 모듈). 런타임 ComponentTypeId 로 바로 찾는다 (출처: Genesyra Registry 의 m_pools).
//
// - find<T>() 는 배열 인덱스 하나 — 가장 빠른 경로.
// - byStableId() 는 선형 탐색 (풀 수는 보통 수십). 직렬화 · 해시 · 에디터 같은 타입을 모르는 쪽이 쓴다.
// - sortedByStableId() 는 stableId 오름차순 — 순서가 결과에 들어가는 곳 (해시 · 저장) 은 이것을 쓴다.
// 풀은 한 번 만들어지면 World::clear 이후에도 남는다 (비어 있을 뿐).

#include <memory>
#include <vector>

#include <cytoryta/base/Error.hpp>
#include <cytoryta/storage/ComponentPool.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

class ComponentPoolTable {
public:
    ComponentPoolTable() = default;
    ComponentPoolTable(const ComponentPoolTable&) = delete;
    ComponentPoolTable& operator=(const ComponentPoolTable&) = delete;
    ComponentPoolTable(ComponentPoolTable&&) noexcept = default;
    ComponentPoolTable& operator=(ComponentPoolTable&&) noexcept = default;
    ~ComponentPoolTable() = default;

    template <Component T>
    [[nodiscard]] ComponentPool<T>* find() noexcept {
        const ComponentTypeId id = componentTypeId<T>();
        return id < m_pools.size() ? static_cast<ComponentPool<T>*>(m_pools[id].get()) : nullptr;
    }
    template <Component T>
    [[nodiscard]] const ComponentPool<T>* find() const noexcept {
        const ComponentTypeId id = componentTypeId<T>();
        return id < m_pools.size() ? static_cast<const ComponentPool<T>*>(m_pools[id].get()) : nullptr;
    }
    // 없으면 만든다
    template <Component T>
    ComponentPool<T>& ensure() {
        const ComponentTypeId id = componentTypeId<T>();
        if (id >= m_pools.size()) {
            m_pools.resize(static_cast<usize>(id) + 1);
        }
        if (!m_pools[id]) {
            m_pools[id] = std::make_unique<ComponentPool<T>>();
        }
        return static_cast<ComponentPool<T>&>(*m_pools[id]);
    }

    [[nodiscard]] ComponentPoolBase* byTypeId(ComponentTypeId id) noexcept {
        return id < m_pools.size() ? m_pools[id].get() : nullptr;
    }
    [[nodiscard]] const ComponentPoolBase* byTypeId(ComponentTypeId id) const noexcept {
        return id < m_pools.size() ? m_pools[id].get() : nullptr;
    }
    [[nodiscard]] ComponentPoolBase* byStableId(StableId id) noexcept;
    [[nodiscard]] const ComponentPoolBase* byStableId(StableId id) const noexcept;
    [[nodiscard]] std::vector<const ComponentPoolBase*> sortedByStableId() const;
    [[nodiscard]] usize poolCount() const noexcept;
    [[nodiscard]] usize componentCount() const noexcept; // 모든 풀의 원소 수 합
    [[nodiscard]] usize memoryBytes() const noexcept;

    // 이미 있는 타입이면 기존 풀 (pool 은 버린다)
    ComponentPoolBase& adopt(std::unique_ptr<ComponentPoolBase> pool);

    template <class Fn>
    void forEachPool(Fn&& fn) {
        for (auto& p : m_pools) {
            if (p) {
                fn(*p);
            }
        }
    }
    template <class Fn>
    void forEachPool(Fn&& fn) const {
        for (const auto& p : m_pools) {
            if (p) {
                fn(static_cast<const ComponentPoolBase&>(*p));
            }
        }
    }

    // 모든 풀에서 e 를 뺀다 (엔티티 파괴)
    void removeEntity(EntityId e);
    void clearAll() noexcept;
    // 깊은 복사. 복사할 수 없는 풀이 하나라도 (비어 있지 않게) 있으면 NotCopyable.
    [[nodiscard]] EcsResult<ComponentPoolTable> clone() const;
    [[nodiscard]] EcsResult<void> validate() const;

private:
    std::vector<std::unique_ptr<ComponentPoolBase>> m_pools; // ComponentTypeId 인덱스
};

} // namespace cytoryta
