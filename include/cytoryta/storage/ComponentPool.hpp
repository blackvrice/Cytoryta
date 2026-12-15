#pragma once
// Sparse set 컴포넌트 저장소 (Storage 모듈). 출처: Genesyra core/ecs/ComponentPool — 같은 배치 · 같은 순서 규칙.
//
//   sparse  : 페이지 (4096 슬롯) 배열. page[index >> 12][index & 4095] = dense 인덱스 또는 kNone. 페이지는 처음 쓰일 때 할당.
//   dense   : dense[i] 의 주인 EntityId (generation 포함 — 옛 핸들은 indexOf 에서 걸러진다)
//   data    : dense 와 같은 순서의 T (연속 배열). 빈 타입 (태그) 은 data 를 두지 않는다.
//   changed : 마지막 쓰기 접근 때의 World 틱      added : 붙을 때의 틱
//
// 불변식 (validate() 가 검사)
//   P1. sparse[e.index] = i  ⇔  dense[i] == e
//   P2. dense.size() == data.size() (태그 제외) == changed.size() == added.size()
//   P3. dense 에 같은 index 가 두 번 나오지 않는다
//
// 순서: 추가는 끝에, remove 는 swap-and-pop 이라 dense 순서가 바뀐다. 같은 연산 시퀀스는 같은 순서를 만든다 (결정적) —
// 그러나 결과가 이 순서에 의존하면 안 되는 코드는 index · 안정 키로 정렬해서 쓴다 (Genesyra 02-ECS E1).
//
// 컴포넌트 수명: 생성자 · 이동 · 소멸자를 정확히 부른다 (memcpy 하지 않는다).
// 메모리 할당 실패: emplace 는 강한 보장 — 모든 배열의 용량을 먼저 확보하므로 실패하면 풀은 호출 전 그대로다.
//   T 의 생성자가 던져도 마찬가지. remove 는 T 의 이동 대입이 noexcept 이면 실패하지 않는다 (아니면 기본 보장).
// 포인터 · 참조 유효 기간: 같은 풀에 대한 다음 emplace / remove / clear 까지 (재배치 · swap 때문에).
// 스레드 안전: 없음. 구조가 바뀌지 않는 동안 서로 다른 원소를 여러 스레드가 읽고 쓰는 것은 된다 (Query::parallelEach).

#include <algorithm>
#include <array>
#include <memory>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <cytoryta/base/Assert.hpp>
#include <cytoryta/base/Error.hpp>
#include <cytoryta/component/Component.hpp>
#include <cytoryta/entity/EntityId.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

struct ComponentPoolInfo {
    std::string_view name;
    StableId stableId = 0;
    ComponentTypeId typeId = kInvalidComponentTypeId;
    ComponentFlags flags = ComponentFlags::None;
    u16 version = 0;
    usize valueSize = 0;
    usize valueAlign = 0;
    bool tag = false;
};

// 타입을 모르는 쪽 (World 의 파괴, 해시, 진단, 에디터) 이 쓰는 인터페이스.
class ComponentPoolBase {
public:
    static constexpr u32 kNone = 0xFFFF'FFFFu;

    explicit ComponentPoolBase(const ComponentPoolInfo& info) noexcept : m_info(info) {}
    ComponentPoolBase(const ComponentPoolBase&) = delete;
    ComponentPoolBase& operator=(const ComponentPoolBase&) = delete;
    virtual ~ComponentPoolBase() = default;

    [[nodiscard]] const ComponentPoolInfo& info() const noexcept { return m_info; }
    [[nodiscard]] StableId stableId() const noexcept { return m_info.stableId; }
    [[nodiscard]] std::string_view name() const noexcept { return m_info.name; }
    [[nodiscard]] ComponentTypeId typeId() const noexcept { return m_info.typeId; }
    [[nodiscard]] ComponentFlags flags() const noexcept { return m_info.flags; }
    [[nodiscard]] u16 version() const noexcept { return m_info.version; }

    // 없으면 false
    virtual bool remove(EntityId e) = 0;
    virtual void clear() noexcept = 0;
    // 기본값으로 붙이고 그 주소를 돌려준다 (이미 있으면 기존 주소). 기본 생성할 수 없는 타입이면 nullptr.
    virtual void* emplaceDefaultRaw(EntityId e, Tick tick) = 0;
    [[nodiscard]] virtual const void* getRaw(EntityId e) const noexcept = 0;
    [[nodiscard]] virtual void* getRawForWrite(EntityId e, Tick tick) noexcept = 0;
    [[nodiscard]] virtual const void* valueAtRaw(usize denseIndex) const noexcept = 0;
    // 깊은 복사. 복사할 수 없는 타입이면 nullptr.
    [[nodiscard]] virtual std::unique_ptr<ComponentPoolBase> clone() const = 0;
    [[nodiscard]] virtual bool copyable() const noexcept = 0;
    // src 의 값을 dst 에 복사해 붙인다 (dst 에 있으면 교체). 복사할 수 없는 타입이거나 src 에 없으면 false.
    virtual bool copyValue(EntityId src, EntityId dst, Tick tick) = 0;
    virtual void reserve(usize count) = 0;
    // 빈 sparse 페이지 해제 및 내부 배열 축소 (메모리 단편화 해소)
    virtual void shrinkToFit() = 0;
    // 대량 제거 (실제 제거된 수 반환)
    virtual usize removeBatch(std::span<const EntityId> entities) {
        usize removed = 0;
        for (const EntityId e : entities) {
            removed += remove(e) ? 1u : 0u;
        }
        return removed;
    }
    // 할당된 바이트 (용량 기준 — 값 배열 · 인덱스 배열 · sparse 페이지)
    [[nodiscard]] virtual usize memoryBytes() const noexcept = 0;
    [[nodiscard]] virtual usize usedBytes() const noexcept = 0;
    [[nodiscard]] EcsResult<void> validate() const;

    [[nodiscard]] usize size() const noexcept { return m_dense.size(); }
    [[nodiscard]] usize capacity() const noexcept { return m_dense.capacity(); }
    [[nodiscard]] bool empty() const noexcept { return m_dense.empty(); }
    [[nodiscard]] std::span<const EntityId> entities() const noexcept { return m_dense; }
    [[nodiscard]] EntityId entityAt(usize i) const noexcept { return m_dense[i]; }
    [[nodiscard]] Tick changedAt(usize i) const noexcept { return m_changed[i]; }
    [[nodiscard]] Tick addedAt(usize i) const noexcept { return m_added[i]; }
    [[nodiscard]] usize sparsePageCount() const noexcept;

    // 쓰기 접근 없이 변경 표시만 (값을 포인터로 직접 바꾼 뒤 알릴 때)
    bool markChanged(EntityId e, Tick tick) noexcept {
        const u32 i = indexOf(e);
        if (i == kNone) {
            return false;
        }
        m_changed[i] = tick;
        return true;
    }
    void markChangedAt(usize i, Tick tick) noexcept { m_changed[i] = tick; }

    // e 의 dense 인덱스, 없으면 kNone. generation 까지 비교한다.
    [[nodiscard]] u32 indexOf(EntityId e) const noexcept {
        const u32 idx = e.index();
        const usize page = idx >> kPageShift;
        if (page >= m_sparse.size() || !m_sparse[page]) {
            return kNone;
        }
        const u32 d = (*m_sparse[page])[idx & kPageMask];
        return (d != kNone && m_dense[d] == e) ? d : kNone;
    }
    [[nodiscard]] bool contains(EntityId e) const noexcept { return indexOf(e) != kNone; }

    // baseline 이후에 바뀐 (또는 붙은) 원소에 fn(EntityId, denseIndex) 호출. dense 순서.
    template <class Fn>
    void forEachChangedSince(Tick baseline, Fn&& fn) const {
        for (usize i = 0; i < m_dense.size(); ++i) {
            if (m_changed[i] > baseline) {
                fn(m_dense[i], i);
            }
        }
    }
    template <class Fn>
    void forEachAddedSince(Tick baseline, Fn&& fn) const {
        for (usize i = 0; i < m_dense.size(); ++i) {
            if (m_added[i] > baseline) {
                fn(m_dense[i], i);
            }
        }
    }

protected:
    static constexpr u32 kPageShift = 12;
    static constexpr u32 kPageSize = 1u << kPageShift; // 4096
    static constexpr u32 kPageMask = kPageSize - 1;
    using Page = std::array<u32, kPageSize>;

    // e 의 sparse 페이지를 확보한다 (할당할 수 있다 — 상태를 바꾸기 전에 부른다)
    void ensureSparsePage(EntityId e) {
        const usize page = e.index() >> kPageShift;
        if (page >= m_sparse.size()) {
            m_sparse.resize(page + 1);
        }
        if (!m_sparse[page]) {
            auto p = std::make_unique<Page>();
            p->fill(kNone);
            m_sparse[page] = std::move(p);
        }
    }
    // 페이지가 이미 있어야 한다 (할당하지 않는다)
    void setSparse(EntityId e, u32 denseIndex) noexcept {
        const u32 idx = e.index();
        (*m_sparse[idx >> kPageShift])[idx & kPageMask] = denseIndex;
    }
    void clearSparse(EntityId e) noexcept {
        const u32 idx = e.index();
        (*m_sparse[idx >> kPageShift])[idx & kPageMask] = kNone;
    }
    // 인덱스 배열의 용량을 원소 하나 더 들어갈 만큼 확보한다
    void reserveIndexArraysForOneMore() {
        const usize n = m_dense.size();
        if (n < m_dense.capacity() && n < m_changed.capacity() && n < m_added.capacity()) {
            return;
        }
        const usize cap = std::max<usize>(16, n * 2);
        m_dense.reserve(cap);
        m_changed.reserve(cap);
        m_added.reserve(cap);
    }
    void reserveIndexArrays(usize count) {
        m_dense.reserve(count);
        m_changed.reserve(count);
        m_added.reserve(count);
    }
    void shrinkIndexArrays();
    [[nodiscard]] usize indexMemoryBytes() const noexcept {
        return m_dense.capacity() * sizeof(EntityId) + m_changed.capacity() * sizeof(Tick) +
               m_added.capacity() * sizeof(Tick) + m_sparse.capacity() * sizeof(std::unique_ptr<Page>) +
               sparsePageCount() * sizeof(Page);
    }
    void copyIndexFrom(const ComponentPoolBase& other) {
        m_dense = other.m_dense;
        m_changed = other.m_changed;
        m_added = other.m_added;
        m_sparse.clear();
        m_sparse.resize(other.m_sparse.size());
        for (usize p = 0; p < other.m_sparse.size(); ++p) {
            if (other.m_sparse[p]) {
                m_sparse[p] = std::make_unique<Page>(*other.m_sparse[p]);
            }
        }
    }
    [[nodiscard]] virtual usize valueCount() const noexcept = 0;

    ComponentPoolInfo m_info;
    std::vector<std::unique_ptr<Page>> m_sparse;
    std::vector<EntityId> m_dense;
    std::vector<Tick> m_changed;
    std::vector<Tick> m_added;
};

template <Component T>
class ComponentPool final : public ComponentPoolBase {
public:
    using Traits = ComponentTraits<T>;
    static constexpr bool kTag = kIsTagComponent<T>;

    ComponentPool()
        : ComponentPoolBase(ComponentPoolInfo{Traits::kName, Traits::kStableId, componentTypeId<T>(), Traits::kFlags,
                                              Traits::kVersion, sizeof(T), alignof(T), kTag}) {}

    // e 에 새로 붙인다. 이미 있으면 Debug 단언 (교체는 emplaceOrReplace).
    template <class... Args>
    T& emplace(EntityId e, Tick tick, Args&&... args) {
        CYTORYTA_ASSERT(!contains(e), "component already present — use emplaceOrReplace");
        // 1) 할당할 수 있는 것을 모두 먼저 (강한 보장)
        ensureSparsePage(e);
        reserveIndexArraysForOneMore();
        const auto i = static_cast<u32>(m_dense.size());
        if constexpr (kTag) {
            (void)T(std::forward<Args>(args)...);
        } else {
            if (m_data.size() == m_data.capacity()) {
                m_data.reserve(std::max<usize>(16, m_data.size() * 2));
            }
            m_data.emplace_back(std::forward<Args>(args)...); // 생성자가 던지면 여기서 끝 (다른 배열은 그대로)
        }
        // 2) 이 아래는 할당하지 않는다
        m_dense.push_back(e);
        m_changed.push_back(tick);
        m_added.push_back(tick);
        setSparse(e, i);
        return valueAt(i);
    }

    template <class... Args>
    T& emplaceOrReplace(EntityId e, Tick tick, Args&&... args) {
        const u32 i = indexOf(e);
        if (i == kNone) {
            return emplace(e, tick, std::forward<Args>(args)...);
        }
        if constexpr (!kTag) {
            m_data[i] = T(std::forward<Args>(args)...);
        }
        m_changed[i] = tick;
        return valueAt(i);
    }

    // 있을 때만 교체. 없으면 nullptr.
    template <class... Args>
    T* replace(EntityId e, Tick tick, Args&&... args) {
        const u32 i = indexOf(e);
        if (i == kNone) {
            return nullptr;
        }
        if constexpr (!kTag) {
            m_data[i] = T(std::forward<Args>(args)...);
        }
        m_changed[i] = tick;
        return &valueAt(i);
    }

    bool remove(EntityId e) override {
        const u32 i = indexOf(e);
        if (i == kNone) {
            return false;
        }
        const usize last = m_dense.size() - 1;
        if constexpr (!kTag) {
            if (i != last) {
                m_data[i] = std::move(m_data[last]); // 던질 수 있는 유일한 지점 (이동 대입이 noexcept 가 아닐 때)
            }
            m_data.pop_back();
        }
        if (i != last) {
            m_dense[i] = m_dense[last];
            m_changed[i] = m_changed[last];
            m_added[i] = m_added[last];
            setSparse(m_dense[i], i);
        }
        clearSparse(e);
        m_dense.pop_back();
        m_changed.pop_back();
        m_added.pop_back();
        return true;
    }

    void clear() noexcept override {
        m_sparse.clear();
        m_dense.clear();
        if constexpr (!kTag) {
            m_data.clear();
        }
        m_changed.clear();
        m_added.clear();
    }

    [[nodiscard]] const T* tryGet(EntityId e) const noexcept {
        const u32 i = indexOf(e);
        return i == kNone ? nullptr : &valueAt(i);
    }
    // 쓰기 접근: changed 를 tick 으로 갱신한다
    [[nodiscard]] T* tryGetForWrite(EntityId e, Tick tick) noexcept {
        const u32 i = indexOf(e);
        if (i == kNone) {
            return nullptr;
        }
        m_changed[i] = tick;
        return &valueAt(i);
    }

    [[nodiscard]] const T& dataAt(usize i) const noexcept { return valueAt(i); }
    [[nodiscard]] T& dataAtForWrite(usize i, Tick tick) noexcept {
        m_changed[i] = tick;
        return valueAt(i);
    }
    // 연속 값 배열 (태그는 빈 span)
    [[nodiscard]] std::span<const T> data() const noexcept {
        if constexpr (kTag) {
            return {};
        } else {
            return m_data;
        }
    }
    // 연속 값 배열 쓰기 접근 (배치 처리용). 모든 원소의 changed 틱을 갱신한다.
    [[nodiscard]] std::span<T> mutableData(Tick tick) noexcept {
        if constexpr (kTag) {
            (void)tick;
            return {};
        } else {
            std::fill(m_changed.begin(), m_changed.end(), tick);
            return m_data;
        }
    }
    // 대량 삽입 (이미 존재하는 엔티티는 건너뜀). 추가된 수 반환.
    usize emplaceBatch(std::span<const EntityId> entities, Tick tick, const T& value)
        requires(std::is_copy_constructible_v<T>)
    {
        if (entities.empty()) {
            return 0;
        }
        reserve(m_dense.size() + entities.size());
        usize inserted = 0;
        for (const EntityId e : entities) {
            if (!contains(e)) {
                emplace(e, tick, value);
                ++inserted;
            }
        }
        return inserted;
    }

    void* emplaceDefaultRaw(EntityId e, Tick tick) override {
        if constexpr (std::is_default_constructible_v<T>) {
            if (T* existing = tryGetForWrite(e, tick)) {
                return existing;
            }
            return &emplace(e, tick);
        } else {
            (void)e;
            (void)tick;
            return nullptr;
        }
    }
    [[nodiscard]] const void* getRaw(EntityId e) const noexcept override { return tryGet(e); }
    [[nodiscard]] void* getRawForWrite(EntityId e, Tick tick) noexcept override { return tryGetForWrite(e, tick); }
    [[nodiscard]] const void* valueAtRaw(usize i) const noexcept override { return &valueAt(i); }

    [[nodiscard]] bool copyable() const noexcept override {
        return std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T>;
    }
    [[nodiscard]] std::unique_ptr<ComponentPoolBase> clone() const override {
        if constexpr (std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T>) {
            auto copy = std::make_unique<ComponentPool<T>>();
            copy->copyIndexFrom(*this);
            if constexpr (!kTag) {
                copy->m_data = m_data;
            }
            return copy;
        } else {
            return nullptr;
        }
    }

    bool copyValue(EntityId src, EntityId dst, Tick tick) override {
        if constexpr (std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T>) {
            const T* v = tryGet(src);
            if (v == nullptr) {
                return false;
            }
            T copy(*v); // 먼저 복사 — emplace 가 배열을 재배치해도 원본 참조가 필요 없게
            emplaceOrReplace(dst, tick, std::move(copy));
            return true;
        } else {
            (void)src;
            (void)dst;
            (void)tick;
            return false;
        }
    }

    void reserve(usize count) override {
        reserveIndexArrays(count);
        if constexpr (!kTag) {
            m_data.reserve(count);
        }
    }

    void shrinkToFit() override {
        shrinkIndexArrays();
        if constexpr (!kTag) {
            m_data.shrink_to_fit();
        }
    }

    [[nodiscard]] usize memoryBytes() const noexcept override {
        usize bytes = indexMemoryBytes();
        if constexpr (!kTag) {
            bytes += m_data.capacity() * sizeof(T);
        }
        return bytes;
    }

    [[nodiscard]] usize usedBytes() const noexcept override {
        const usize valSize = kTag ? 0 : sizeof(T);
        return m_dense.size() * (valSize + sizeof(EntityId) + 2 * sizeof(Tick));
    }

private:
    [[nodiscard]] usize valueCount() const noexcept override {
        if constexpr (kTag) {
            return m_dense.size();
        } else {
            return m_data.size();
        }
    }

    [[nodiscard]] T& valueAt(usize i) noexcept {
        if constexpr (kTag) {
            (void)i;
            return tagInstance();
        } else {
            return m_data[i];
        }
    }
    [[nodiscard]] const T& valueAt(usize i) const noexcept {
        if constexpr (kTag) {
            (void)i;
            return tagInstance();
        } else {
            return m_data[i];
        }
    }
    // 빈 타입은 상태가 없으므로 모든 엔티티가 하나의 인스턴스를 가리킨다 (바이트가 없어 경합할 것도 없다)
    static T& tagInstance() noexcept {
        static T instance{};
        return instance;
    }

    struct Empty {};
    [[no_unique_address]] std::conditional_t<kTag, Empty, std::vector<T>> m_data;
};

} // namespace cytoryta
