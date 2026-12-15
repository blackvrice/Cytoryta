#pragma once
// Archetype / Chunk 기반 고속 SoA Query (Query 모듈).
//
// 특징
// - QueryCache 로 매칭 Archetype 을 O(1) 에 조회.
// - 청크 단위 연속 컬럼 포인터를 한 번만 계산하여 루프 내부에서 Sparse lookup 이 전혀 발생하지 않는다.
// - each / eachChunk / parallelEach / parallelChunks / count / empty 지원.
// - With / Exclude / Optional / OptionalWrite / changedSince / addedSince 모두 지원.
// - 순회 중 StructuralLockGuard 로 구조 변경을 차단한다.

#include <algorithm>
#include <array>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include <axiontela/task/JobSystem.hpp>

#include <cytoryta/base/Assert.hpp>
#include <cytoryta/base/Limits.hpp>
#include <cytoryta/component/ComponentSignature.hpp>
#include <cytoryta/query/Access.hpp>
#include <cytoryta/query/QueryCache.hpp>
#include <cytoryta/storage/ArchetypeStorage.hpp>
#include <cytoryta/storage/StructuralState.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

template <class... Access>
class BasicArchetypeQuery {
    static_assert((detail::AccessToken<Access> && ...), "query arguments must be components or access tokens");
    static_assert(((detail::kRequired<Access>) || ...),
                  "a query needs at least one required component (T, const T, Read, Write or With)");
    static constexpr usize kN = sizeof...(Access);

public:
    using value_type = decltype(std::tuple_cat(std::declval<std::tuple<EntityId>>(),
                                               std::declval<typename detail::AccessTraits<Access>::Output>()...));

    BasicArchetypeQuery(ArchetypeStorage& storage, QueryCache& cache, StructuralState& state, Tick tick) noexcept
        : m_storage(&storage), m_cache(&cache), m_state(&state), m_tick(tick) {
        (checkAccess<Access>(), ...);
        (collectToken<Access>(), ...);
    }

    template <Component T>
    BasicArchetypeQuery& with() & {
        m_state->checkRead(stableIdOf<T>, ComponentTraits<T>::kName);
        m_requiredIds.push_back(componentTypeId<T>());
        return *this;
    }
    template <Component T>
    BasicArchetypeQuery&& with() && {
        return std::move(with<T>());
    }

    template <Component T>
    BasicArchetypeQuery& without() & {
        m_state->checkRead(stableIdOf<T>, ComponentTraits<T>::kName);
        m_excludedIds.push_back(componentTypeId<T>());
        return *this;
    }
    template <Component T>
    BasicArchetypeQuery&& without() && {
        return std::move(without<T>());
    }

    template <Component T>
    BasicArchetypeQuery& changedSince(Tick baseline) & {
        m_state->checkRead(stableIdOf<T>, ComponentTraits<T>::kName);
        const ComponentTypeId tid = componentTypeId<T>();
        m_requiredIds.push_back(tid);
        CYTORYTA_VERIFY(m_changeCount < EcsLimits::kMaxQueryFilters, "too many changedSince/addedSince filters");
        m_changes[m_changeCount++] = ChangeFilter{tid, baseline, false};
        return *this;
    }
    template <Component T>
    BasicArchetypeQuery&& changedSince(Tick baseline) && {
        return std::move(changedSince<T>(baseline));
    }

    template <Component T>
    BasicArchetypeQuery& addedSince(Tick baseline) & {
        m_state->checkRead(stableIdOf<T>, ComponentTraits<T>::kName);
        const ComponentTypeId tid = componentTypeId<T>();
        m_requiredIds.push_back(tid);
        CYTORYTA_VERIFY(m_changeCount < EcsLimits::kMaxQueryFilters, "too many changedSince/addedSince filters");
        m_changes[m_changeCount++] = ChangeFilter{tid, baseline, true};
        return *this;
    }
    template <Component T>
    BasicArchetypeQuery&& addedSince(Tick baseline) && {
        return std::move(addedSince<T>(baseline));
    }

    // 매칭되는 모든 청크에 대해 fn(ChunkView) 호출 (연속 SoA 배치 처리).
    template <class Fn>
    void eachChunk(Fn&& fn) const {
        const StructuralLockGuard lock(*m_state);
        const auto matched = resolveMatchedArchetypes();
        for (const ArchetypeId aid : matched) {
            Archetype& arch = m_storage->archetype(aid);
            if (arch.empty()) {
                continue;
            }
            for (Chunk& chunk : arch.chunks) {
                if (chunk.empty()) {
                    continue;
                }
                if (!chunkPassesChangeFilter(arch, chunk)) {
                    continue;
                }
                fn(ChunkView(chunk, m_tick));
            }
        }
    }

    // 매칭되는 모든 엔티티에 대해 fn(EntityId, components...) 또는 fn(components...) 호출.
    template <class Fn>
    void each(Fn&& fn) const {
        const StructuralLockGuard lock(*m_state);
        const auto matched = resolveMatchedArchetypes();
        for (const ArchetypeId aid : matched) {
            Archetype& arch = m_storage->archetype(aid);
            if (arch.empty()) {
                continue;
            }
            const auto colIndices = resolveColumnIndices(arch.layout);
            for (Chunk& chunk : arch.chunks) {
                if (chunk.empty()) {
                    continue;
                }
                if (!chunkPassesChangeFilter(arch, chunk)) {
                    continue;
                }
                runChunk(arch, chunk, colIndices, fn);
            }
        }
    }

    // 청크 단위로 Axiontela JobSystem 에 병렬 분배한다.
    // 작은 작업은 순차 실행을 우선한다 (minEntitiesPerTask 미만이면 단일 스레드).
    template <class Fn>
    void parallelEach(axiontela::JobSystem* jobs, usize minEntitiesPerTask, Fn&& fn) const {
        const StructuralLockGuard lock(*m_state);
        const auto matched = resolveMatchedArchetypes();

        struct ChunkTask {
            Archetype* arch;
            Chunk* chunk;
            std::array<u32, kN> colIndices;
        };
        std::vector<ChunkTask> tasks;
        usize totalEntities = 0;
        for (const ArchetypeId aid : matched) {
            Archetype& arch = m_storage->archetype(aid);
            if (arch.empty()) {
                continue;
            }
            const auto colIndices = resolveColumnIndices(arch.layout);
            for (Chunk& chunk : arch.chunks) {
                if (chunk.empty() || !chunkPassesChangeFilter(arch, chunk)) {
                    continue;
                }
                tasks.push_back(ChunkTask{&arch, &chunk, colIndices});
                totalEntities += chunk.count();
            }
        }
        if (tasks.empty()) {
            return;
        }
        const u32 workers = jobs != nullptr ? jobs->workerCount() : 0u;
        const usize threshold = std::max<usize>(1, minEntitiesPerTask);
        if (workers == 0 || tasks.size() < 2 || totalEntities < threshold * 2) {
            for (const ChunkTask& t : tasks) {
                runChunk(*t.arch, *t.chunk, t.colIndices, fn);
            }
            return;
        }
        axiontela::parallelFor(jobs, tasks.size(), 1, [&](usize b, usize e) {
            for (usize i = b; i < e; ++i) {
                runChunk(*tasks[i].arch, *tasks[i].chunk, tasks[i].colIndices, fn);
            }
        });
    }

    // 청크 뷰 단위로 병렬 분배한다.
    template <class Fn>
    void parallelChunks(axiontela::JobSystem* jobs, Fn&& fn) const {
        const StructuralLockGuard lock(*m_state);
        const auto matched = resolveMatchedArchetypes();
        std::vector<Chunk*> chunks;
        for (const ArchetypeId aid : matched) {
            Archetype& arch = m_storage->archetype(aid);
            if (arch.empty()) {
                continue;
            }
            for (Chunk& chunk : arch.chunks) {
                if (!chunk.empty() && chunkPassesChangeFilter(arch, chunk)) {
                    chunks.push_back(&chunk);
                }
            }
        }
        if (chunks.empty()) {
            return;
        }
        axiontela::parallelFor(jobs, chunks.size(), 1, [&](usize b, usize e) {
            for (usize i = b; i < e; ++i) {
                fn(ChunkView(*chunks[i], m_tick));
            }
        });
    }

    // 매칭 엔티티 수 (변경 필터가 없으면 O(매칭 Archetype 수), 있으면 행 단위 검사).
    [[nodiscard]] usize count() const {
        const auto matched = resolveMatchedArchetypes();
        usize total = 0;
        if (m_changeCount == 0) {
            for (const ArchetypeId aid : matched) {
                total += m_storage->archetype(aid).entityCount;
            }
            return total;
        }
        for (const ArchetypeId aid : matched) {
            const Archetype& arch = m_storage->archetype(aid);
            for (const Chunk& chunk : arch.chunks) {
                if (!chunkPassesChangeFilter(arch, chunk)) {
                    continue;
                }
                const u32 n = chunk.count();
                for (u32 r = 0; r < n; ++r) {
                    if (rowPassesChangeFilter(arch, chunk, r)) {
                        ++total;
                    }
                }
            }
        }
        return total;
    }

    [[nodiscard]] bool empty() const { return count() == 0; }
    [[nodiscard]] usize matchedArchetypeCount() const { return resolveMatchedArchetypes().size(); }

private:
    static constexpr u32 kNoColumn = 0xFFFF'FFFFu;

    struct ChangeFilter {
        ComponentTypeId typeId = kInvalidComponentTypeId;
        Tick baseline = 0;
        bool added = false;
    };

    template <class A>
    void checkAccess() const noexcept {
        using T = typename detail::AccessTraits<A>::type;
        if constexpr (detail::kWrites<A>) {
            m_state->checkWrite(stableIdOf<T>, ComponentTraits<T>::kName);
        } else {
            m_state->checkRead(stableIdOf<T>, ComponentTraits<T>::kName);
        }
    }

    template <class A>
    void collectToken() {
        using T = typename detail::AccessTraits<A>::type;
        constexpr detail::AccessRole role = detail::AccessTraits<A>::kRole;
        if constexpr (role == detail::AccessRole::Exclude) {
            m_excludedIds.push_back(componentTypeId<T>());
        } else if constexpr (detail::kRequired<A>) {
            m_requiredIds.push_back(componentTypeId<T>());
        }
    }

    [[nodiscard]] std::span<const ArchetypeId> resolveMatchedArchetypes() const {
        const QueryKey key{ComponentSignature{m_requiredIds}, ComponentSignature{m_excludedIds}};
        return m_cache->match(*m_storage, key);
    }

    [[nodiscard]] std::array<u32, kN> resolveColumnIndices(const ChunkLayout& layout) const noexcept {
        std::array<u32, kN> out{};
        resolveColumnIndicesImpl(layout, out, std::index_sequence_for<Access...>{});
        return out;
    }

    template <usize... K>
    static void resolveColumnIndicesImpl(const ChunkLayout& layout, std::array<u32, kN>& out,
                                         std::index_sequence<K...>) noexcept {
        ((out[K] = findCol<Access>(layout)), ...);
    }

    template <class A>
    static u32 findCol(const ChunkLayout& layout) noexcept {
        using T = typename detail::AccessTraits<A>::type;
        const u32* idx = layout.findColumnIndex(componentTypeId<T>());
        return idx != nullptr ? *idx : kNoColumn;
    }

    // 청크 단위 변경 버전으로 빠른 스킵 판정
    [[nodiscard]] bool chunkPassesChangeFilter(const Archetype& arch, const Chunk& chunk) const noexcept {
        for (u8 i = 0; i < m_changeCount; ++i) {
            const ChangeFilter& f = m_changes[i];
            const u32* ci = arch.layout.findColumnIndex(f.typeId);
            if (ci == nullptr) {
                return false;
            }
            const Tick chunkVer = f.added ? chunk.columnAddedVersion(*ci) : chunk.columnChangedVersion(*ci);
            if (chunkVer <= f.baseline) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] bool rowPassesChangeFilter(const Archetype& arch, const Chunk& chunk, u32 row) const noexcept {
        for (u8 i = 0; i < m_changeCount; ++i) {
            const ChangeFilter& f = m_changes[i];
            const u32* ci = arch.layout.findColumnIndex(f.typeId);
            const Tick t = f.added ? chunk.addedTicks(*ci)[row] : chunk.changedTicks(*ci)[row];
            if (t <= f.baseline) {
                return false;
            }
        }
        return true;
    }

    template <class Fn>
    void runChunk(const Archetype& arch, Chunk& chunk, const std::array<u32, kN>& cols, Fn& fn) const {
        const u32 n = chunk.count();
        const EntityId* ents = chunk.entitiesPtr();
        // 쓰기 컬럼의 청크 버전 선갱신
        markWriteColumns(chunk, cols, std::index_sequence_for<Access...>{});

        if (m_changeCount == 0) {
            for (u32 r = 0; r < n; ++r) {
                invoke(fn, derefRow(chunk, ents[r], r, cols, std::index_sequence_for<Access...>{}));
            }
        } else {
            for (u32 r = 0; r < n; ++r) {
                if (!rowPassesChangeFilter(arch, chunk, r)) {
                    continue;
                }
                invoke(fn, derefRow(chunk, ents[r], r, cols, std::index_sequence_for<Access...>{}));
            }
        }
    }

    template <usize... K>
    void markWriteColumns(Chunk& chunk, const std::array<u32, kN>& cols, std::index_sequence<K...>) const noexcept {
        ((detail::kWrites<Access> && cols[K] != kNoColumn ? chunk.markColumnChanged(cols[K], m_tick) : void()), ...);
    }

    template <usize... K>
    value_type derefRow(Chunk& chunk, EntityId e, u32 row, const std::array<u32, kN>& cols,
                        std::index_sequence<K...>) const noexcept {
        return std::tuple_cat(std::tuple<EntityId>(e), outputRow<Access>(chunk, cols[K], row)...);
    }

    template <class A>
    typename detail::AccessTraits<A>::Output outputRow(Chunk& chunk, u32 colIdx, u32 row) const noexcept {
        using T = typename detail::AccessTraits<A>::type;
        constexpr detail::AccessRole role = detail::AccessTraits<A>::kRole;
        if constexpr (role == detail::AccessRole::Write) {
            chunk.changedTicks(colIdx)[row] = m_tick;
            if constexpr (kIsTagComponent<T>) {
                return {tagInstance<T>()};
            } else {
                return {*static_cast<T*>(chunk.elementRaw(colIdx, row))};
            }
        } else if constexpr (role == detail::AccessRole::Read) {
            if constexpr (kIsTagComponent<T>) {
                return {tagInstance<T>()};
            } else {
                return {*static_cast<const T*>(chunk.elementRaw(colIdx, row))};
            }
        } else if constexpr (role == detail::AccessRole::Optional) {
            if (colIdx == kNoColumn) {
                return {nullptr};
            }
            if constexpr (kIsTagComponent<T>) {
                return {&tagInstance<T>()};
            } else {
                return {static_cast<const T*>(chunk.elementRaw(colIdx, row))};
            }
        } else if constexpr (role == detail::AccessRole::OptionalWrite) {
            if (colIdx == kNoColumn) {
                return {nullptr};
            }
            chunk.changedTicks(colIdx)[row] = m_tick;
            if constexpr (kIsTagComponent<T>) {
                return {&tagInstance<T>()};
            } else {
                return {static_cast<T*>(chunk.elementRaw(colIdx, row))};
            }
        } else {
            return {};
        }
    }

    template <Component T>
    static T& tagInstance() noexcept {
        static T instance{};
        return instance;
    }

    template <class Fn>
    static void invoke(Fn& fn, value_type&& values) {
        invokeImpl(fn, values, std::make_index_sequence<std::tuple_size_v<value_type>>{});
    }

    template <class Fn, usize First, usize... K>
    static void invokeImpl(Fn& fn, value_type& v, std::index_sequence<First, K...>) {
        if constexpr (std::is_invocable_v<Fn&, EntityId, std::tuple_element_t<K, value_type>...>) {
            fn(std::get<First>(v), std::get<K>(v)...);
        } else {
            static_assert(std::is_invocable_v<Fn&, std::tuple_element_t<K, value_type>...>,
                          "query callback must take (EntityId, components...) or (components...)");
            fn(std::get<K>(v)...);
        }
    }

    ArchetypeStorage* m_storage;
    QueryCache* m_cache;
    StructuralState* m_state;
    Tick m_tick;
    std::vector<ComponentTypeId> m_requiredIds;
    std::vector<ComponentTypeId> m_excludedIds;
    std::array<ChangeFilter, EcsLimits::kMaxQueryFilters> m_changes{};
    u8 m_changeCount = 0;
};

template <class... Ts>
using ArchetypeQuery = BasicArchetypeQuery<typename detail::NormalizeAccess<Ts>::type...>;

} // namespace cytoryta
