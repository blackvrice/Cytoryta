#pragma once
// QueryCache — Archetype 기반 Query 의 매칭 Archetype 목록 캐시 (Query 모듈).
//
// 동작 방식
// - QueryKey = (required ComponentSignature, excluded ComponentSignature) + 결합 해시.
// - ArchetypeStorage 에 새 Archetype 이 생길 때만 [cachedArchetypeCount, currentArchetypeCount) 구간을 증분 스캔한다.
// - 기존 매칭 결과는 재계산하지 않으므로 반복 Query 호출의 탐색 비용은 O(1) 해시 조회다.
// - 스레드 안전: 캐시 갱신은 단일 스레드 (또는 동기화 지점). 이미 캐시된 span 읽기는 불변.

#include <span>
#include <unordered_map>
#include <vector>

#include <axiontela/utility/Fnv1a.hpp>

#include <cytoryta/component/ComponentSignature.hpp>
#include <cytoryta/storage/ArchetypeStorage.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

struct QueryKey {
    ComponentSignature required;
    ComponentSignature excluded;
    u64 hash = 0;

    QueryKey() noexcept = default;
    QueryKey(ComponentSignature req, ComponentSignature exc)
        : required(std::move(req)), excluded(std::move(exc)) {
        axiontela::Fnv1a64 h;
        h.u64le(required.hash());
        h.u64le(excluded.hash());
        hash = h.value();
    }

    friend bool operator==(const QueryKey& a, const QueryKey& b) noexcept {
        return a.hash == b.hash && a.required == b.required && a.excluded == b.excluded;
    }
};

struct QueryKeyHash {
    [[nodiscard]] std::size_t operator()(const QueryKey& k) const noexcept {
        return static_cast<std::size_t>(k.hash);
    }
};

struct QueryCacheStatistics {
    u64 hits = 0;
    u64 misses = 0;
    usize entryCount = 0;

    [[nodiscard]] f64 hitRate() const noexcept {
        const u64 total = hits + misses;
        return total == 0 ? 0.0 : static_cast<f64>(hits) / static_cast<f64>(total);
    }
};

class QueryCache {
public:
    QueryCache() = default;

    // storage 에서 key 에 매칭되는 ArchetypeId 목록을 반환한다 (필요 시 증분 갱신).
    [[nodiscard]] std::span<const ArchetypeId> match(const ArchetypeStorage& storage, const QueryKey& key) {
        const usize totalArchetypes = storage.archetypeCount();
        auto it = m_entries.find(key);
        if (it == m_entries.end()) {
            ++m_misses;
            Entry entry;
            for (ArchetypeId id = 0; id < totalArchetypes; ++id) {
                const ComponentSignature& sig = storage.archetype(id).signature;
                if (sig.containsAll(key.required) && sig.excludesAll(key.excluded)) {
                    entry.matched.push_back(id);
                }
            }
            entry.scannedArchetypes = totalArchetypes;
            auto [inserted, _] = m_entries.emplace(key, std::move(entry));
            return inserted->second.matched;
        }

        Entry& entry = it->second;
        if (entry.scannedArchetypes < totalArchetypes) {
            // 새로 생성된 Archetype 만 증분 검사
            for (ArchetypeId id = static_cast<ArchetypeId>(entry.scannedArchetypes); id < totalArchetypes; ++id) {
                const ComponentSignature& sig = storage.archetype(id).signature;
                if (sig.containsAll(key.required) && sig.excludesAll(key.excluded)) {
                    entry.matched.push_back(id);
                }
            }
            entry.scannedArchetypes = totalArchetypes;
        }
        ++m_hits;
        return entry.matched;
    }

    void invalidate() noexcept { m_entries.clear(); }

    void resetStatistics() noexcept {
        m_hits = 0;
        m_misses = 0;
    }

    [[nodiscard]] QueryCacheStatistics statistics() const noexcept {
        return QueryCacheStatistics{
            .hits = m_hits,
            .misses = m_misses,
            .entryCount = m_entries.size(),
        };
    }

private:
    struct Entry {
        usize scannedArchetypes = 0;
        std::vector<ArchetypeId> matched;
    };

    std::unordered_map<QueryKey, Entry, QueryKeyHash> m_entries;
    u64 m_hits = 0;
    u64 m_misses = 0;
};

} // namespace cytoryta
