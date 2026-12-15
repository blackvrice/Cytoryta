#include <cytoryta/storage/ComponentPool.hpp>

#include <algorithm>
#include <format>
#include <vector>

#include <cytoryta/storage/ComponentPoolTable.hpp>
#include <cytoryta/storage/StructuralState.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

// ---------------------------------------------------------------------------------------------------------------------
// ComponentPoolBase

usize ComponentPoolBase::sparsePageCount() const noexcept {
    usize n = 0;
    for (const auto& p : m_sparse) {
        n += p ? 1u : 0u;
    }
    return n;
}

void ComponentPoolBase::shrinkIndexArrays() {
    for (auto& page : m_sparse) {
        if (!page) {
            continue;
        }
        const bool anyUsed = std::any_of(page->begin(), page->end(), [](u32 v) { return v != kNone; });
        if (!anyUsed) {
            page.reset();
        }
    }
    while (!m_sparse.empty() && !m_sparse.back()) {
        m_sparse.pop_back();
    }
    m_sparse.shrink_to_fit();
    m_dense.shrink_to_fit();
    m_changed.shrink_to_fit();
    m_added.shrink_to_fit();
}

EcsResult<void> ComponentPoolBase::validate() const {
    const std::string ctx{name()};
    const usize n = m_dense.size();
    // P2
    if (valueCount() != n || m_changed.size() != n || m_added.size() != n) {
        return makeEcsError(EcsErrorCode::ValidationFailed, "P2: dense/data/changed/added size mismatch", ctx);
    }
    // P3 — 정렬한 index 사본으로 중복 검사 (해시 컨테이너 없이)
    std::vector<u32> indices;
    indices.reserve(n);
    for (const EntityId e : m_dense) {
        indices.push_back(e.index());
    }
    std::sort(indices.begin(), indices.end());
    if (std::adjacent_find(indices.begin(), indices.end()) != indices.end()) {
        return makeEcsError(EcsErrorCode::ValidationFailed, "P3: duplicate entity index in dense array", ctx);
    }
    // P1 (→ 방향)
    for (usize i = 0; i < n; ++i) {
        if (indexOf(m_dense[i]) != i) {
            return makeEcsError(EcsErrorCode::ValidationFailed, std::format("P1: sparse lookup of dense[{}] mismatch", i),
                                ctx);
        }
    }
    // P1 (← 방향): sparse 에 기록된 모든 값이 dense 와 일치
    usize mapped = 0;
    for (usize p = 0; p < m_sparse.size(); ++p) {
        if (!m_sparse[p]) {
            continue;
        }
        for (u32 s = 0; s < kPageSize; ++s) {
            const u32 d = (*m_sparse[p])[s];
            if (d == kNone) {
                continue;
            }
            ++mapped;
            const auto index = static_cast<u32>((p << kPageShift) | s);
            if (d >= n || m_dense[d].index() != index) {
                return makeEcsError(EcsErrorCode::ValidationFailed,
                                    std::format("P1: sparse[{}] -> {} does not match dense", index, d), ctx);
            }
        }
    }
    if (mapped != n) {
        return makeEcsError(EcsErrorCode::ValidationFailed, "P1: sparse entry count differs from dense size", ctx);
    }
    return {};
}

// ---------------------------------------------------------------------------------------------------------------------
// ComponentPoolTable

ComponentPoolBase* ComponentPoolTable::byStableId(StableId id) noexcept {
    for (auto& p : m_pools) {
        if (p && p->stableId() == id) {
            return p.get();
        }
    }
    return nullptr;
}

const ComponentPoolBase* ComponentPoolTable::byStableId(StableId id) const noexcept {
    for (const auto& p : m_pools) {
        if (p && p->stableId() == id) {
            return p.get();
        }
    }
    return nullptr;
}

std::vector<const ComponentPoolBase*> ComponentPoolTable::sortedByStableId() const {
    std::vector<const ComponentPoolBase*> out;
    out.reserve(m_pools.size());
    for (const auto& p : m_pools) {
        if (p) {
            out.push_back(p.get());
        }
    }
    std::sort(out.begin(), out.end(),
              [](const ComponentPoolBase* a, const ComponentPoolBase* b) { return a->stableId() < b->stableId(); });
    return out;
}

usize ComponentPoolTable::poolCount() const noexcept {
    usize n = 0;
    for (const auto& p : m_pools) {
        n += p ? 1u : 0u;
    }
    return n;
}

usize ComponentPoolTable::componentCount() const noexcept {
    usize n = 0;
    for (const auto& p : m_pools) {
        n += p ? p->size() : 0u;
    }
    return n;
}

usize ComponentPoolTable::memoryBytes() const noexcept {
    usize n = m_pools.capacity() * sizeof(std::unique_ptr<ComponentPoolBase>);
    for (const auto& p : m_pools) {
        n += p ? p->memoryBytes() : 0u;
    }
    return n;
}

ComponentPoolBase& ComponentPoolTable::adopt(std::unique_ptr<ComponentPoolBase> pool) {
    CYTORYTA_VERIFY(pool != nullptr, "adopt: null pool");
    const ComponentTypeId id = pool->typeId();
    if (id >= m_pools.size()) {
        m_pools.resize(static_cast<usize>(id) + 1);
    }
    if (!m_pools[id]) {
        m_pools[id] = std::move(pool);
    }
    return *m_pools[id];
}

void ComponentPoolTable::removeEntity(EntityId e) {
    for (auto& p : m_pools) {
        if (p) {
            p->remove(e);
        }
    }
}

void ComponentPoolTable::clearAll() noexcept {
    for (auto& p : m_pools) {
        if (p) {
            p->clear();
        }
    }
}

EcsResult<ComponentPoolTable> ComponentPoolTable::clone() const {
    ComponentPoolTable out;
    out.m_pools.resize(m_pools.size());
    for (usize i = 0; i < m_pools.size(); ++i) {
        if (!m_pools[i]) {
            continue;
        }
        auto copy = m_pools[i]->clone();
        if (!copy && m_pools[i]->empty()) {
            continue; // 빈 풀은 필요할 때 다시 만들어진다
        }
        if (!copy) {
            return makeEcsError(EcsErrorCode::NotCopyable,
                                std::format("component '{}' is not copyable", m_pools[i]->name()), "World::clone");
        }
        out.m_pools[i] = std::move(copy);
    }
    return out;
}

EcsResult<void> ComponentPoolTable::validate() const {
    for (const auto& p : m_pools) {
        if (p) {
            if (auto r = p->validate(); !r) {
                return r;
            }
        }
    }
    return {};
}

// ---------------------------------------------------------------------------------------------------------------------
// StructuralState

void StructuralState::accessViolation(StableId component, std::string_view name, bool write) const noexcept {
    logError("access", std::format("system '{}' {} '{}' ({:016x}) without declaring it in its AccessSet",
                                   accessGuardOwner(), write ? "writes" : "reads", name, component));
    CYTORYTA_ASSERT(false, "system accessed a component it did not declare in its AccessSet");
}

} // namespace cytoryta
