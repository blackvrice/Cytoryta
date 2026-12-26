#pragma once
// 컴포넌트 조합 순회 (Query 모듈). 출처: Genesyra core/ecs/View.hpp — 드라이버 · 순서 · 쓰기 표시 규칙이 같다.
//
//   world.query<Position, const Velocity>()
//       .with<Active>().without<Dead>()
//       .each([](cytoryta::EntityId e, Position& p, const Velocity& v) { p.x += v.x; });
//   world.query<Health>().each([](Health& h) { ... });                 // EntityId 인자는 선택
//   for (auto [e, p, v] : world.query<Position, const Velocity>()) { ... }
//
// V1 드라이버 = 필수 풀 (T · const T · With · with() · changedSince()) 중 가장 작은 풀. 나머지는 indexOf 로 확인한다.
// V2 쓰기 접근 (T / Write<T> / OptionalWrite<T>) 은 방문한 엔티티의 changed 틱을 World 틱으로 갱신한다.
// V3 Exclude/without 을 가진 엔티티는 건너뛴다.
// V4 순회 중 구조 변경 금지: each · parallelEach 는 순회 동안 World 의 구조를 잠근다 (그 사이 create/destroy/add/remove
//    는 거부된다 — CommandBuffer 를 쓴다). range-for 는 잠그지 않고, Debug 에서 드라이버 크기가 바뀌면 단언한다.
// V5 순회 순서는 드라이버 dense 순서다. 같은 연산 시퀀스면 같은 순서 (결정적) 이지만, 결과가 이 순서에 의존하지 않게
//    쓰는 것을 권장한다 (해시 · 저장은 index · 안정 키 순서를 쓴다).
// V6 changedSince<T>(tick) / addedSince<T>(tick): T 가 tick 보다 뒤에 쓰였거나 (붙었거나) 한 엔티티만.
// V7 Query 는 경량 값이다 (풀 포인터 몇 개). 구조 변경 뒤에는 새로 만든다 — 저장해 두지 않는다.
// 참조 유효 기간: 콜백 · 루프 본문 안에서만.
// 스레드 안전: 같은 World 에 대한 다른 쓰기와 동시에 쓰지 않는다. parallelEach 의 콜백은 받은 엔티티의 값만 바꾼다.

#include <algorithm>
#include <array>
#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

#include <axiontela/task/JobSystem.hpp>

#include <cytoryta/base/Assert.hpp>
#include <cytoryta/base/Limits.hpp>
#include <cytoryta/query/Access.hpp>
#include <cytoryta/storage/ComponentPoolTable.hpp>
#include <cytoryta/storage/StructuralState.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

template <class... Access>
class BasicQuery {
    static_assert((detail::AccessToken<Access> && ...), "query arguments must be components or access tokens");
    static_assert(((detail::kRequired<Access>) || ...),
                  "a query needs at least one required component (T, const T, Read, Write or With)");
    static constexpr usize kN = sizeof...(Access);
    using Indices = std::array<u32, kN>;
    using Pools = std::tuple<ComponentPool<typename detail::AccessTraits<Access>::type>*...>;

public:
    using value_type = decltype(std::tuple_cat(std::declval<std::tuple<EntityId>>(),
                                               std::declval<typename detail::AccessTraits<Access>::Output>()...));

    BasicQuery(ComponentPoolTable& table, StructuralState& state, Tick tick) noexcept
        : m_table(&table), m_state(&state), m_tick(tick),
          m_pools(table.template find<typename detail::AccessTraits<Access>::type>()...) {
        (checkAccess<Access>(), ...);
    }

    // 임시 쿼리에 이어 쓰는 && 오버로드는 값을 돌려준다. 참조를 돌려주면
    //   for (auto [e, p] : world.query<P>().without<Q>())
    // 에서 쿼리 임시 객체가 순회 전에 사라진다 (range-for 는 값으로 받은 임시 객체의 수명만 늘린다).
    // --- 실행 시간 필터 -------------------------------------------------------------------------------------------
    template <Component T>
    BasicQuery& with() & {
        m_state->checkRead(stableIdOf<T>, ComponentTraits<T>::kName);
        addRequired(m_table->template find<T>());
        return *this;
    }
    template <Component T>
    BasicQuery with() && {
        return std::move(with<T>());
    }
    template <Component T>
    BasicQuery& without() & {
        m_state->checkRead(stableIdOf<T>, ComponentTraits<T>::kName);
        const ComponentPoolBase* p = m_table->template find<T>();
        if (p != nullptr) {
            CYTORYTA_VERIFY(m_excludeCount < EcsLimits::kMaxQueryFilters, "too many without<>() filters");
            m_excludes[m_excludeCount++] = p;
        }
        return *this;
    }
    template <Component T>
    BasicQuery without() && {
        return std::move(without<T>());
    }
    template <Component T>
    BasicQuery& changedSince(Tick baseline) & {
        m_state->checkRead(stableIdOf<T>, ComponentTraits<T>::kName);
        addChangeFilter(m_table->template find<T>(), baseline, false);
        return *this;
    }
    template <Component T>
    BasicQuery changedSince(Tick baseline) && {
        return std::move(changedSince<T>(baseline));
    }
    template <Component T>
    BasicQuery& addedSince(Tick baseline) & {
        m_state->checkRead(stableIdOf<T>, ComponentTraits<T>::kName);
        addChangeFilter(m_table->template find<T>(), baseline, true);
        return *this;
    }
    template <Component T>
    BasicQuery addedSince(Tick baseline) && {
        return std::move(addedSince<T>(baseline));
    }

    // --- 순회 ------------------------------------------------------------------------------------------------------
    class Iterator {
    public:
        using value_type = BasicQuery::value_type;
        using difference_type = std::ptrdiff_t;

        Iterator() = default;
        Iterator(const BasicQuery* q, const ComponentPoolBase* driver, usize pos) noexcept
            : m_query(q), m_driver(driver), m_pos(pos) {
            if (m_driver != nullptr) {
                m_startSize = m_driver->size();
            }
            skipInvalid();
        }

        value_type operator*() const {
            CYTORYTA_ASSERT(m_driver->size() == m_startSize, "structural change during query iteration (V4)");
            return m_query->deref(m_entity, m_indices, std::index_sequence_for<Access...>{});
        }
        Iterator& operator++() {
            ++m_pos;
            skipInvalid();
            return *this;
        }
        void operator++(int) { ++*this; }
        friend bool operator==(const Iterator& a, const Iterator& b) noexcept { return a.m_pos == b.m_pos; }

    private:
        void skipInvalid() {
            if (m_driver == nullptr) {
                return;
            }
            const usize n = m_driver->size();
            while (m_pos < n) {
                m_entity = m_driver->entityAt(m_pos);
                if (m_query->matches(m_entity, m_indices)) {
                    return;
                }
                ++m_pos;
            }
        }

        const BasicQuery* m_query = nullptr;
        const ComponentPoolBase* m_driver = nullptr;
        usize m_pos = 0;
        usize m_startSize = 0;
        EntityId m_entity{};
        Indices m_indices{};
    };

    [[nodiscard]] Iterator begin() const noexcept {
        const ComponentPoolBase* d = driver();
        return Iterator(this, d, 0);
    }
    [[nodiscard]] Iterator end() const noexcept {
        const ComponentPoolBase* d = driver();
        return Iterator(nullptr, nullptr, d == nullptr ? 0 : d->size());
    }

    // fn(EntityId, outputs...) 또는 fn(outputs...). 순회 동안 구조를 잠근다.
    template <class Fn>
    void each(Fn&& fn) const {
        const ComponentPoolBase* d = driver();
        if (d == nullptr) {
            return;
        }
        const StructuralLockGuard lock(*m_state);
        runRange(d, 0, d->size(), fn);
    }

    // 드라이버 범위를 조각으로 나눠 JobSystem 의 Worker 와 호출 스레드가 나눠 실행한다 (axiontela::parallelFor).
    // jobs == nullptr · Worker 0 · 작은 범위면 each 와 같다. fn 은 받은 엔티티의 컴포넌트만 바꾸고 공유 상태를 바꾸지
    // 않아야 한다 — 그러면 결과는 Worker 수 · 완료 순서와 무관하다 (결정론 시험이 1/2/4/8/16 Worker 로 확인한다).
    template <class Fn>
    void parallelEach(axiontela::JobSystem* jobs, usize minPerChunk, Fn&& fn) const {
        const ComponentPoolBase* d = driver();
        if (d == nullptr) {
            return;
        }
        const StructuralLockGuard lock(*m_state);
        axiontela::parallelFor(jobs, d->size(), std::max<usize>(1, minPerChunk),
                               [&](usize b, usize e) { runRange(d, b, e, fn); });
    }

    // 결정론적 병렬 축약 (Axiontela parallelReduce — 청크 순서대로 reduceFn 결합).
    // mapFn(T& acc, EntityId, components...) 또는 mapFn(T& acc, components...) 형태로 부분 누적을 수행한다.
    template <class T, class MapFn, class ReduceFn>
    [[nodiscard]] T parallelReduce(axiontela::JobSystem* jobs, usize minPerChunk, T identity, MapFn&& mapFn,
                                   ReduceFn&& reduceFn) const {
        const ComponentPoolBase* d = driver();
        if (d == nullptr) {
            return identity;
        }
        const StructuralLockGuard lock(*m_state);
        return axiontela::parallelReduce(
            jobs, d->size(), std::max<usize>(1, minPerChunk), identity,
            [&](usize b, usize e) {
                T local = identity;
                Indices idx{};
                for (usize i = b; i < e; ++i) {
                    const EntityId ent = d->entityAt(i);
                    if (!matches(ent, idx)) {
                        continue;
                    }
                    auto vals = deref(ent, idx, std::index_sequence_for<Access...>{});
                    invokeReduce(mapFn, local, vals, std::make_index_sequence<std::tuple_size_v<value_type>>{});
                }
                return local;
            },
            std::forward<ReduceFn>(reduceFn));
    }

    // 결과 개수 (순회해서 센다. 쓰기 표시는 하지 않는다)
    [[nodiscard]] usize count() const {
        const ComponentPoolBase* d = driver();
        if (d == nullptr) {
            return 0;
        }
        usize n = 0;
        Indices idx{};
        for (usize i = 0; i < d->size(); ++i) {
            n += matches(d->entityAt(i), idx) ? 1u : 0u;
        }
        return n;
    }
    [[nodiscard]] bool empty() const { return count() == 0; }
    [[nodiscard]] Tick tick() const noexcept { return m_tick; }

private:
    template <class Fn>
    void runRange(const ComponentPoolBase* d, usize b, usize e, Fn& fn) const {
        Indices idx{};
        for (usize i = b; i < e; ++i) {
            const EntityId ent = d->entityAt(i);
            if (!matches(ent, idx)) {
                continue;
            }
            invoke(fn, deref(ent, idx, std::index_sequence_for<Access...>{}));
        }
    }

    template <class Fn>
    static void invoke(Fn& fn, value_type&& values) {
        invokeImpl(fn, values, std::make_index_sequence<std::tuple_size_v<value_type>>{});
    }
    // 첫 원소 (EntityId) 를 받는 형태가 되면 그것을, 아니면 컴포넌트만 넘긴다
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
    template <class Fn, class Acc, usize First, usize... K>
    static void invokeReduce(Fn& fn, Acc& acc, value_type& v, std::index_sequence<First, K...>) {
        if constexpr (std::is_invocable_v<Fn&, Acc&, EntityId, std::tuple_element_t<K, value_type>...>) {
            fn(acc, std::get<First>(v), std::get<K>(v)...);
        } else {
            static_assert(std::is_invocable_v<Fn&, Acc&, std::tuple_element_t<K, value_type>...>,
                          "parallelReduce map callback must take (Acc&, EntityId, components...) or (Acc&, components...)");
            fn(acc, std::get<K>(v)...);
        }
    }

    template <class A>
    void checkAccess() const noexcept {
        using T = typename detail::AccessTraits<A>::type;
        if constexpr (detail::kWrites<A>) {
            m_state->checkWrite(stableIdOf<T>, ComponentTraits<T>::kName);
        } else {
            m_state->checkRead(stableIdOf<T>, ComponentTraits<T>::kName);
        }
    }

    void addRequired(const ComponentPoolBase* p) noexcept {
        if (p == nullptr) {
            m_missing = true;
            return;
        }
        CYTORYTA_VERIFY(m_withCount < EcsLimits::kMaxQueryFilters, "too many with<>() filters");
        m_with[m_withCount++] = p;
    }
    void addChangeFilter(const ComponentPoolBase* p, Tick baseline, bool added) noexcept {
        if (p == nullptr) {
            m_missing = true;
            return;
        }
        CYTORYTA_VERIFY(m_changeCount < EcsLimits::kMaxQueryFilters, "too many changedSince/addedSince filters");
        m_changes[m_changeCount++] = ChangeFilter{p, baseline, added};
    }

    // 필수 풀 중 가장 작은 것. 하나라도 없으면 결과가 없다 (nullptr).
    [[nodiscard]] const ComponentPoolBase* driver() const noexcept {
        if (m_missing) {
            return nullptr;
        }
        const ComponentPoolBase* best = nullptr;
        bool missing = false;
        const auto consider = [&](const ComponentPoolBase* p) {
            if (p == nullptr) {
                missing = true;
            } else if (best == nullptr || p->size() < best->size()) {
                best = p;
            }
        };
        considerTokens(consider, std::index_sequence_for<Access...>{});
        for (usize i = 0; i < m_withCount; ++i) {
            consider(m_with[i]);
        }
        for (usize i = 0; i < m_changeCount; ++i) {
            consider(m_changes[i].pool);
        }
        return missing ? nullptr : best;
    }
    template <class C, usize... K>
    void considerTokens(const C& consider, std::index_sequence<K...>) const {
        ((detail::kRequired<Access> ? consider(std::get<K>(m_pools)) : void()), ...);
    }

    [[nodiscard]] bool matches(EntityId e, Indices& idx) const noexcept {
        if (!matchTokens(e, idx, std::index_sequence_for<Access...>{})) {
            return false;
        }
        for (usize i = 0; i < m_withCount; ++i) {
            if (!m_with[i]->contains(e)) {
                return false;
            }
        }
        for (usize i = 0; i < m_excludeCount; ++i) {
            if (m_excludes[i]->contains(e)) {
                return false;
            }
        }
        for (usize i = 0; i < m_changeCount; ++i) {
            const ChangeFilter& f = m_changes[i];
            const u32 di = f.pool->indexOf(e);
            if (di == ComponentPoolBase::kNone) {
                return false;
            }
            const Tick t = f.added ? f.pool->addedAt(di) : f.pool->changedAt(di);
            if (t <= f.baseline) {
                return false;
            }
        }
        return true;
    }
    template <usize... K>
    bool matchTokens(EntityId e, Indices& idx, std::index_sequence<K...>) const noexcept {
        bool ok = true;
        ((ok = ok && matchOne<Access, K>(e, idx)), ...);
        return ok;
    }
    template <class A, usize K>
    bool matchOne(EntityId e, Indices& idx) const noexcept {
        const auto* p = std::get<K>(m_pools);
        constexpr detail::AccessRole role = detail::AccessTraits<A>::kRole;
        if constexpr (role == detail::AccessRole::Exclude) {
            return p == nullptr || !p->contains(e);
        } else if constexpr (role == detail::AccessRole::Optional || role == detail::AccessRole::OptionalWrite) {
            idx[K] = p == nullptr ? ComponentPoolBase::kNone : p->indexOf(e);
            return true;
        } else {
            // 필수 — 드라이버를 정할 때 이미 null 이 아님을 확인했다
            idx[K] = p->indexOf(e);
            return idx[K] != ComponentPoolBase::kNone;
        }
    }

    template <usize... K>
    value_type deref(EntityId e, const Indices& idx, std::index_sequence<K...>) const {
        return std::tuple_cat(std::tuple<EntityId>(e), output<Access, K>(idx[K])...);
    }
    template <class A, usize K>
    typename detail::AccessTraits<A>::Output output(u32 index) const {
        constexpr detail::AccessRole role = detail::AccessTraits<A>::kRole;
        if constexpr (role == detail::AccessRole::Write) {
            return {std::get<K>(m_pools)->dataAtForWrite(index, m_tick)};
        } else if constexpr (role == detail::AccessRole::Read) {
            return {std::get<K>(m_pools)->dataAt(index)};
        } else if constexpr (role == detail::AccessRole::Optional) {
            return {index == ComponentPoolBase::kNone ? nullptr : &std::get<K>(m_pools)->dataAt(index)};
        } else if constexpr (role == detail::AccessRole::OptionalWrite) {
            return {index == ComponentPoolBase::kNone ? nullptr
                                                      : &std::get<K>(m_pools)->dataAtForWrite(index, m_tick)};
        } else {
            (void)index;
            return {};
        }
    }

    struct ChangeFilter {
        const ComponentPoolBase* pool = nullptr;
        Tick baseline = 0;
        bool added = false;
    };

    ComponentPoolTable* m_table;
    StructuralState* m_state;
    Tick m_tick;
    Pools m_pools;
    std::array<const ComponentPoolBase*, EcsLimits::kMaxQueryFilters> m_with{};
    std::array<const ComponentPoolBase*, EcsLimits::kMaxQueryFilters> m_excludes{};
    std::array<ChangeFilter, EcsLimits::kMaxQueryFilters> m_changes{};
    u8 m_withCount = 0;
    u8 m_excludeCount = 0;
    u8 m_changeCount = 0;
    bool m_missing = false;
};

// query<Ts...> 인자 (T · const T · 토큰) 를 정규화한 Query 타입
template <class... Ts>
using Query = BasicQuery<typename detail::NormalizeAccess<Ts>::type...>;

} // namespace cytoryta
