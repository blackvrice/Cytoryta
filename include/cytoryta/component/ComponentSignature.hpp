#pragma once
// 컴포넌트 집합 시그니처 및 비트마스크 (Component 모듈).
// Axiontela DynamicBitSet 과 정렬된 ComponentTypeId 목록을 조합하여 Archetype 시그니처 비교 · 포함 검사 · 해시를 제공한다.
//
// 시간 복잡도
// - ComponentSignature 생성/정규화: O(k log k) (k = 컴포넌트 수)
// - contains / containsAll / excludesAll: O(k) (정렬된 배열 이진 탐색 또는 병합 스캔)
// - hash 비교: O(1) (사전 계산된 FNV-1a 64비트)
// 스레드 안전: 값 타입 (불변 읽기 공유 안전).

#include <algorithm>
#include <span>
#include <vector>

#include <axiontela/collections/DynamicBitSet.hpp>
#include <axiontela/utility/Fnv1a.hpp>

#include <cytoryta/component/Component.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

// Axiontela DynamicBitSet 기반 컴포넌트 비트마스크 (빠른 비트 단위 포함/교집합 검사).
class ComponentMask {
public:
    ComponentMask() noexcept = default;
    explicit ComponentMask(usize capacityBits) : m_bits(capacityBits, false) {}

    void set(ComponentTypeId id) {
        if (static_cast<usize>(id) >= m_bits.size()) {
            m_bits.resize(static_cast<usize>(id) + 1, false);
        }
        m_bits.set(static_cast<usize>(id), true);
    }
    void reset(ComponentTypeId id) noexcept {
        if (static_cast<usize>(id) < m_bits.size()) {
            m_bits.reset(static_cast<usize>(id));
        }
    }
    [[nodiscard]] bool test(ComponentTypeId id) const noexcept {
        return static_cast<usize>(id) < m_bits.size() && m_bits.test(static_cast<usize>(id));
    }
    [[nodiscard]] usize count() const noexcept { return m_bits.count(); }
    [[nodiscard]] bool any() const noexcept { return m_bits.any(); }
    [[nodiscard]] bool none() const noexcept { return m_bits.none(); }
    void clear() noexcept { m_bits.clear(); }

    [[nodiscard]] const axiontela::DynamicBitSet& bits() const noexcept { return m_bits; }

    friend bool operator==(const ComponentMask& a, const ComponentMask& b) noexcept {
        const usize maxBits = std::max(a.m_bits.size(), b.m_bits.size());
        for (usize i = 0; i < maxBits; ++i) {
            if (a.test(static_cast<ComponentTypeId>(i)) != b.test(static_cast<ComponentTypeId>(i))) {
                return false;
            }
        }
        return true;
    }

private:
    axiontela::DynamicBitSet m_bits;
};

// 정렬 · 중복 제거된 ComponentTypeId 집합. Archetype 및 Query 캐시의 정규화된 키.
class ComponentSignature {
public:
    ComponentSignature() noexcept = default;
    explicit ComponentSignature(std::vector<ComponentTypeId> types) : m_types(std::move(types)) { normalize(); }

    template <Component... Ts>
    [[nodiscard]] static ComponentSignature of() {
        std::vector<ComponentTypeId> ids{componentTypeId<Ts>()...};
        return ComponentSignature(std::move(ids));
    }

    [[nodiscard]] std::span<const ComponentTypeId> types() const noexcept { return m_types; }
    [[nodiscard]] usize size() const noexcept { return m_types.size(); }
    [[nodiscard]] bool empty() const noexcept { return m_types.empty(); }
    [[nodiscard]] u64 hash() const noexcept { return m_hash; }

    [[nodiscard]] bool contains(ComponentTypeId id) const noexcept {
        return std::binary_search(m_types.begin(), m_types.end(), id);
    }

    // required 의 모든 타입이 이 시그니처에 포함되어 있는가 (O(n + m))
    [[nodiscard]] bool containsAll(const ComponentSignature& required) const noexcept {
        return std::includes(m_types.begin(), m_types.end(), required.m_types.begin(), required.m_types.end());
    }

    // excluded 의 타입이 하나도 포함되어 있지 않은가 (O(n + m))
    [[nodiscard]] bool excludesAll(const ComponentSignature& excluded) const noexcept {
        auto it1 = m_types.begin();
        auto it2 = excluded.m_types.begin();
        while (it1 != m_types.end() && it2 != excluded.m_types.end()) {
            if (*it1 < *it2) {
                ++it1;
            } else if (*it2 < *it1) {
                ++it2;
            } else {
                return false;
            }
        }
        return true;
    }

    // id 를 추가한 새 시그니처를 만든다
    [[nodiscard]] ComponentSignature with(ComponentTypeId id) const {
        if (contains(id)) {
            return *this;
        }
        std::vector<ComponentTypeId> next = m_types;
        next.insert(std::lower_bound(next.begin(), next.end(), id), id);
        ComponentSignature sig;
        sig.m_types = std::move(next);
        sig.recomputeHash();
        return sig;
    }

    // id 를 제거한 새 시그니처를 만든다
    [[nodiscard]] ComponentSignature without(ComponentTypeId id) const {
        const auto it = std::lower_bound(m_types.begin(), m_types.end(), id);
        if (it == m_types.end() || *it != id) {
            return *this;
        }
        std::vector<ComponentTypeId> next;
        next.reserve(m_types.size() - 1);
        next.insert(next.end(), m_types.begin(), it);
        next.insert(next.end(), it + 1, m_types.end());
        ComponentSignature sig;
        sig.m_types = std::move(next);
        sig.recomputeHash();
        return sig;
    }

    friend bool operator==(const ComponentSignature& a, const ComponentSignature& b) noexcept {
        return a.m_hash == b.m_hash && a.m_types == b.m_types;
    }

private:
    void normalize() {
        std::sort(m_types.begin(), m_types.end());
        m_types.erase(std::unique(m_types.begin(), m_types.end()), m_types.end());
        recomputeHash();
    }

    void recomputeHash() noexcept {
        axiontela::Fnv1a64 h;
        h.u64le(static_cast<u64>(m_types.size()));
        for (const ComponentTypeId id : m_types) {
            h.u64le(static_cast<u64>(id));
        }
        m_hash = h.value();
    }

    std::vector<ComponentTypeId> m_types;
    u64 m_hash = 0xcbf29ce484222325ull; // FNV-1a 64 offset basis
};

struct ComponentSignatureHash {
    [[nodiscard]] std::size_t operator()(const ComponentSignature& sig) const noexcept {
        return static_cast<std::size_t>(sig.hash());
    }
};

} // namespace cytoryta
