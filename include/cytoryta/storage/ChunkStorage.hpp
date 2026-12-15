#pragma once
// SoA (Structure of Arrays) 기반 Chunk 저장소 (Storage 모듈).
// 동일한 컴포넌트 조합(Archetype)을 가진 엔티티들을 고정 크기 메모리 블록(Chunk) 내부의 연속 컬럼 배열로 저장한다.
//
// 특징
// - 각 컴포넌트 컬럼은 alignof(T) (및 최소 16/64바이트) 정렬을 보장하여 over-aligned 타입 및 SIMD 접근에 안전하다.
// - Tag(빈) 컴포넌트는 데이터 컬럼을 할당하지 않는다 (added/changed 틱만 필요 시 추적).
// - ChunkPool 은 std::pmr::memory_resource (Axiontela TrackingResource / BudgetResource 연동 가능) 를 통해
//   청크 메모리를 할당하고 빈 청크를 재활용하여 힙 단편화를 줄인다.
// - Non-trivial / Move-only 컴포넌트의 생성자 · 이동 · 소멸자를 ComponentLifecycle 로 정확히 호출한다.
//
// 스레드 안전: 구조 변경(행 추가/제거/청크 할당)은 단일 스레드. 구조가 고정된 동안 서로 다른 청크의 동시 읽기/쓰기 안전.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory_resource>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include <axiontela/collections/FlatMap.hpp>
#include <axiontela/memory/Alignment.hpp>

#include <cytoryta/base/Assert.hpp>
#include <cytoryta/base/Limits.hpp>
#include <cytoryta/component/Component.hpp>
#include <cytoryta/component/ComponentLifecycle.hpp>
#include <cytoryta/entity/EntityId.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

using ChunkId = u32;
inline constexpr ChunkId kInvalidChunkId = 0xFFFF'FFFFu;

// Chunk 컬럼을 구성하기 위한 컴포넌트 타입 정보.
struct ComponentColumnInfo {
    std::string_view name;
    ComponentTypeId typeId = kInvalidComponentTypeId;
    StableId stableId = 0;
    ComponentFlags flags = ComponentFlags::None;
    u16 version = 1;
    ComponentLifecycle lifecycle{};
};

// Chunk 내부에서 단일 컴포넌트 컬럼의 메모리 배치.
struct ChunkColumnLayout {
    ComponentTypeId typeId = kInvalidComponentTypeId;
    StableId stableId = 0;
    usize dataOffset = 0;    // tag 컴포넌트는 0 (데이터 컬럼 없음)
    usize changedOffset = 0; // per-entity changed Tick 배열 오프셋
    usize addedOffset = 0;   // per-entity added Tick 배열 오프셋
    ComponentLifecycle lifecycle{};
};

// Chunk 헤더 메타데이터 (진단 · 변경 감지 · 버전 관리용).
struct ChunkHeader {
    ArchetypeId archetypeId = kInvalidArchetypeId;
    ChunkId chunkIndex = kInvalidChunkId;
    u32 count = 0;
    u32 capacity = 0;
    usize chunkBytes = 0;
    u64 structuralVersion = 0;
};

// 특정 Archetype 의 청크 메모리 레이아웃.
struct ChunkLayout {
    usize chunkBytes = EcsLimits::kDefaultChunkBytes;
    usize alignment = 64;
    u32 capacity = 0;
    usize entityOffset = 0;
    std::vector<ChunkColumnLayout> columns;
    axiontela::FlatMap<ComponentTypeId, u32> columnLookup;

    [[nodiscard]] static ChunkLayout compute(std::span<const ComponentColumnInfo> sortedCols,
                                             usize targetChunkBytes = EcsLimits::kDefaultChunkBytes) {
        ChunkLayout layout;
        const usize clampedTarget = std::max<usize>(targetChunkBytes, 256);

        // 청크 정렬: 최소 64바이트(캐시 라인), 컴포넌트 정렬이 더 크면 그에 맞춘다.
        usize maxAlign = 64;
        usize bytesPerEntity = sizeof(EntityId);
        usize paddingWorstCase = alignof(EntityId);

        for (const auto& c : sortedCols) {
            maxAlign = std::max(maxAlign, c.lifecycle.align);
            const usize valSize = c.lifecycle.tag ? 0 : c.lifecycle.size;
            bytesPerEntity += valSize + 2 * sizeof(Tick);
            paddingWorstCase += c.lifecycle.align + 2 * alignof(Tick);
        }
        layout.alignment = maxAlign;

        // 최소 1개 엔티티는 항상 수용하도록 청크 크기 결정 (대형 컴포넌트 대응)
        usize effectiveBytes = clampedTarget;
        if (bytesPerEntity + paddingWorstCase > effectiveBytes) {
            effectiveBytes = axiontela::alignUp(bytesPerEntity + paddingWorstCase, maxAlign);
        }

        // 이진 탐색으로 실제 오프셋 정렬을 반영한 최대 capacity 계산
        auto fits = [&](u32 cap) -> usize {
            usize off = 0;
            off = axiontela::alignUp(off, alignof(EntityId));
            off += static_cast<usize>(cap) * sizeof(EntityId);
            for (const auto& c : sortedCols) {
                if (!c.lifecycle.tag) {
                    off = axiontela::alignUp(off, c.lifecycle.align);
                    off += static_cast<usize>(cap) * c.lifecycle.size;
                }
                off = axiontela::alignUp(off, alignof(Tick));
                off += static_cast<usize>(cap) * sizeof(Tick); // changed
                off = axiontela::alignUp(off, alignof(Tick));
                off += static_cast<usize>(cap) * sizeof(Tick); // added
            }
            return off;
        };

        u32 lo = 1;
        u32 hi = static_cast<u32>(std::max<usize>(1, effectiveBytes / std::max<usize>(1, bytesPerEntity)));
        while (lo < hi) {
            const u32 mid = lo + (hi - lo + 1) / 2;
            if (fits(mid) <= effectiveBytes) {
                lo = mid;
            } else {
                hi = mid - 1;
            }
        }
        layout.capacity = lo;
        layout.chunkBytes = std::max(effectiveBytes, axiontela::alignUp(fits(lo), maxAlign));

        // 최종 컬럼 오프셋 확정
        usize off = 0;
        off = axiontela::alignUp(off, alignof(EntityId));
        layout.entityOffset = off;
        off += static_cast<usize>(layout.capacity) * sizeof(EntityId);

        layout.columns.reserve(sortedCols.size());
        for (u32 i = 0; i < sortedCols.size(); ++i) {
            const auto& c = sortedCols[i];
            ChunkColumnLayout col;
            col.typeId = c.typeId;
            col.stableId = c.stableId;
            col.lifecycle = c.lifecycle;
            if (!c.lifecycle.tag) {
                off = axiontela::alignUp(off, c.lifecycle.align);
                col.dataOffset = off;
                off += static_cast<usize>(layout.capacity) * c.lifecycle.size;
            }
            off = axiontela::alignUp(off, alignof(Tick));
            col.changedOffset = off;
            off += static_cast<usize>(layout.capacity) * sizeof(Tick);

            off = axiontela::alignUp(off, alignof(Tick));
            col.addedOffset = off;
            off += static_cast<usize>(layout.capacity) * sizeof(Tick);

            layout.columns.push_back(col);
            layout.columnLookup.insertOrAssign(c.typeId, i);
        }
        return layout;
    }

    [[nodiscard]] const u32* findColumnIndex(ComponentTypeId typeId) const noexcept {
        return columnLookup.find(typeId);
    }
};

// 청크 메모리 재활용 풀 (Axiontela std::pmr::memory_resource 연동).
class ChunkPool {
public:
    explicit ChunkPool(std::pmr::memory_resource* resource = std::pmr::get_default_resource()) noexcept
        : m_resource(resource != nullptr ? resource : std::pmr::get_default_resource()) {}

    ChunkPool(const ChunkPool&) = delete;
    ChunkPool& operator=(const ChunkPool&) = delete;
    ChunkPool(ChunkPool&& other) noexcept
        : m_resource(other.m_resource), m_freeBlocks(std::move(other.m_freeBlocks)),
          m_activeBytes(other.m_activeBytes), m_recycledCount(other.m_recycledCount),
          m_allocCount(other.m_allocCount) {
        other.m_activeBytes = 0;
        other.m_recycledCount = 0;
        other.m_allocCount = 0;
    }
    ChunkPool& operator=(ChunkPool&& other) noexcept {
        if (this != &other) {
            purge();
            m_resource = other.m_resource;
            m_freeBlocks = std::move(other.m_freeBlocks);
            m_activeBytes = other.m_activeBytes;
            m_recycledCount = other.m_recycledCount;
            m_allocCount = other.m_allocCount;
            other.m_activeBytes = 0;
            other.m_recycledCount = 0;
            other.m_allocCount = 0;
        }
        return *this;
    }
    ~ChunkPool() { purge(); }

    [[nodiscard]] std::byte* acquire(usize bytes, usize alignment) {
        for (usize i = 0; i < m_freeBlocks.size(); ++i) {
            if (m_freeBlocks[i].bytes == bytes && m_freeBlocks[i].alignment >= alignment) {
                std::byte* ptr = m_freeBlocks[i].ptr;
                m_freeBlocks[i] = m_freeBlocks.back();
                m_freeBlocks.pop_back();
                m_activeBytes += bytes;
                ++m_recycledCount;
                return ptr;
            }
        }
        void* raw = m_resource->allocate(bytes, alignment);
        m_activeBytes += bytes;
        ++m_allocCount;
        return static_cast<std::byte*>(raw);
    }

    void release(std::byte* ptr, usize bytes, usize alignment) noexcept {
        if (ptr == nullptr) {
            return;
        }
        m_activeBytes = m_activeBytes >= bytes ? (m_activeBytes - bytes) : 0;
        if (m_freeBlocks.size() < kMaxFreeBlocks) {
            m_freeBlocks.push_back(FreeBlock{ptr, bytes, alignment});
        } else {
            m_resource->deallocate(ptr, bytes, alignment);
        }
    }

    void purge() noexcept {
        for (const FreeBlock& b : m_freeBlocks) {
            m_resource->deallocate(b.ptr, b.bytes, b.alignment);
        }
        m_freeBlocks.clear();
    }

    [[nodiscard]] usize activeBytes() const noexcept { return m_activeBytes; }
    [[nodiscard]] usize pooledBytes() const noexcept {
        usize sum = 0;
        for (const FreeBlock& b : m_freeBlocks) {
            sum += b.bytes;
        }
        return sum;
    }
    [[nodiscard]] usize totalReservedBytes() const noexcept { return activeBytes() + pooledBytes(); }
    [[nodiscard]] usize freeBlockCount() const noexcept { return m_freeBlocks.size(); }
    [[nodiscard]] u64 recycledCount() const noexcept { return m_recycledCount; }
    [[nodiscard]] u64 allocationCount() const noexcept { return m_allocCount; }
    [[nodiscard]] std::pmr::memory_resource* resource() const noexcept { return m_resource; }

private:
    static constexpr usize kMaxFreeBlocks = 64;

    struct FreeBlock {
        std::byte* ptr = nullptr;
        usize bytes = 0;
        usize alignment = 64;
    };

    std::pmr::memory_resource* m_resource;
    std::vector<FreeBlock> m_freeBlocks;
    usize m_activeBytes = 0;
    u64 m_recycledCount = 0;
    u64 m_allocCount = 0;
};

// 단일 SoA 메모리 청크. 소유권은 Archetype 이 가진다.
class Chunk {
public:
    Chunk() noexcept = default;
    Chunk(ChunkPool* pool, const ChunkLayout* layout, ArchetypeId archetypeId, ChunkId chunkIndex)
        : m_pool(pool), m_layout(layout) {
        m_header.archetypeId = archetypeId;
        m_header.chunkIndex = chunkIndex;
        m_header.capacity = layout->capacity;
        m_header.chunkBytes = layout->chunkBytes;
        m_buffer = m_pool->acquire(layout->chunkBytes, layout->alignment);
        m_columnChangedTick.assign(layout->columns.size(), 0);
        m_columnAddedTick.assign(layout->columns.size(), 0);
    }

    Chunk(const Chunk&) = delete;
    Chunk& operator=(const Chunk&) = delete;

    Chunk(Chunk&& other) noexcept
        : m_pool(other.m_pool), m_layout(other.m_layout), m_buffer(other.m_buffer), m_header(other.m_header),
          m_columnChangedTick(std::move(other.m_columnChangedTick)),
          m_columnAddedTick(std::move(other.m_columnAddedTick)) {
        other.m_buffer = nullptr;
        other.m_header.count = 0;
    }

    Chunk& operator=(Chunk&& other) noexcept {
        if (this != &other) {
            destroyAllAndRelease();
            m_pool = other.m_pool;
            m_layout = other.m_layout;
            m_buffer = other.m_buffer;
            m_header = other.m_header;
            m_columnChangedTick = std::move(other.m_columnChangedTick);
            m_columnAddedTick = std::move(other.m_columnAddedTick);
            other.m_buffer = nullptr;
            other.m_header.count = 0;
        }
        return *this;
    }

    ~Chunk() { destroyAllAndRelease(); }

    [[nodiscard]] const ChunkHeader& header() const noexcept { return m_header; }
    [[nodiscard]] u32 count() const noexcept { return m_header.count; }
    [[nodiscard]] u32 capacity() const noexcept { return m_header.capacity; }
    [[nodiscard]] bool full() const noexcept { return m_header.count >= m_header.capacity; }
    [[nodiscard]] bool empty() const noexcept { return m_header.count == 0; }
    [[nodiscard]] const ChunkLayout& layout() const noexcept { return *m_layout; }

    void setChunkIndex(ChunkId id) noexcept { m_header.chunkIndex = id; }
    void bumpVersion(u64 ver) noexcept { m_header.structuralVersion = ver; }

    [[nodiscard]] EntityId* entitiesPtr() noexcept {
        return reinterpret_cast<EntityId*>(m_buffer + m_layout->entityOffset);
    }
    [[nodiscard]] const EntityId* entitiesPtr() const noexcept {
        return reinterpret_cast<const EntityId*>(m_buffer + m_layout->entityOffset);
    }
    [[nodiscard]] std::span<const EntityId> entities() const noexcept {
        return {entitiesPtr(), m_header.count};
    }

    [[nodiscard]] void* columnDataRaw(u32 colIndex) noexcept {
        const auto& col = m_layout->columns[colIndex];
        return col.lifecycle.tag ? nullptr : static_cast<void*>(m_buffer + col.dataOffset);
    }
    [[nodiscard]] const void* columnDataRaw(u32 colIndex) const noexcept {
        const auto& col = m_layout->columns[colIndex];
        return col.lifecycle.tag ? nullptr : static_cast<const void*>(m_buffer + col.dataOffset);
    }
    [[nodiscard]] void* elementRaw(u32 colIndex, u32 row) noexcept {
        const auto& col = m_layout->columns[colIndex];
        if (col.lifecycle.tag) {
            return nullptr;
        }
        return static_cast<void*>(m_buffer + col.dataOffset + static_cast<usize>(row) * col.lifecycle.size);
    }
    [[nodiscard]] const void* elementRaw(u32 colIndex, u32 row) const noexcept {
        const auto& col = m_layout->columns[colIndex];
        if (col.lifecycle.tag) {
            return nullptr;
        }
        return static_cast<const void*>(m_buffer + col.dataOffset + static_cast<usize>(row) * col.lifecycle.size);
    }

    [[nodiscard]] Tick* changedTicks(u32 colIndex) noexcept {
        return reinterpret_cast<Tick*>(m_buffer + m_layout->columns[colIndex].changedOffset);
    }
    [[nodiscard]] const Tick* changedTicks(u32 colIndex) const noexcept {
        return reinterpret_cast<const Tick*>(m_buffer + m_layout->columns[colIndex].changedOffset);
    }
    [[nodiscard]] Tick* addedTicks(u32 colIndex) noexcept {
        return reinterpret_cast<Tick*>(m_buffer + m_layout->columns[colIndex].addedOffset);
    }
    [[nodiscard]] const Tick* addedTicks(u32 colIndex) const noexcept {
        return reinterpret_cast<const Tick*>(m_buffer + m_layout->columns[colIndex].addedOffset);
    }

    [[nodiscard]] Tick columnChangedVersion(u32 colIndex) const noexcept { return m_columnChangedTick[colIndex]; }
    [[nodiscard]] Tick columnAddedVersion(u32 colIndex) const noexcept { return m_columnAddedTick[colIndex]; }
    void markColumnChanged(u32 colIndex, Tick tick) noexcept {
        if (tick > m_columnChangedTick[colIndex]) {
            m_columnChangedTick[colIndex] = tick;
        }
    }
    void markColumnAdded(u32 colIndex, Tick tick) noexcept {
        if (tick > m_columnAddedTick[colIndex]) {
            m_columnAddedTick[colIndex] = tick;
        }
    }

    // 내부용: 행 개수 직접 조정 (ArchetypeStorage 에서 생성/이동/소멸과 함께 호출)
    void setCount(u32 newCount) noexcept {
        CYTORYTA_ASSERT(newCount <= m_header.capacity, "Chunk::setCount overflow");
        m_header.count = newCount;
    }

    // row 위치의 엔티티를 swap-and-pop 으로 제거한다 (소멸자 호출 포함). 이동된 엔티티가 있으면 반환.
    EntityId swapRemoveRow(u32 row) noexcept {
        CYTORYTA_ASSERT(row < m_header.count, "Chunk::swapRemoveRow out of range");
        const u32 last = m_header.count - 1;
        EntityId movedEntity = kNullEntity;
        EntityId* ents = entitiesPtr();

        for (u32 c = 0; c < m_layout->columns.size(); ++c) {
            const auto& col = m_layout->columns[c];
            if (!col.lifecycle.tag) {
                void* dst = elementRaw(c, row);
                if (row != last) {
                    void* src = elementRaw(c, last);
                    col.lifecycle.moveAssign(dst, src);
                    col.lifecycle.destroy(src);
                } else {
                    col.lifecycle.destroy(dst);
                }
            }
            if (row != last) {
                changedTicks(c)[row] = changedTicks(c)[last];
                addedTicks(c)[row] = addedTicks(c)[last];
            }
        }
        if (row != last) {
            ents[row] = ents[last];
            movedEntity = ents[row];
        }
        --m_header.count;
        return movedEntity;
    }

    // row 의 데이터를 이미 다른 청크로 relocate 한 뒤 빈 슬롯을 마지막 행으로 메운다.
    EntityId fillHoleFromLast(u32 row) noexcept {
        CYTORYTA_ASSERT(row < m_header.count, "Chunk::fillHoleFromLast out of range");
        const u32 last = m_header.count - 1;
        EntityId movedEntity = kNullEntity;
        EntityId* ents = entitiesPtr();

        if (row != last) {
            for (u32 c = 0; c < m_layout->columns.size(); ++c) {
                const auto& col = m_layout->columns[c];
                if (!col.lifecycle.tag) {
                    col.lifecycle.relocate(elementRaw(c, row), elementRaw(c, last));
                }
                changedTicks(c)[row] = changedTicks(c)[last];
                addedTicks(c)[row] = addedTicks(c)[last];
            }
            ents[row] = ents[last];
            movedEntity = ents[row];
        }
        --m_header.count;
        return movedEntity;
    }

private:
    void destroyAllAndRelease() noexcept {
        if (m_buffer == nullptr) {
            return;
        }
        if (m_layout != nullptr && m_header.count > 0) {
            for (u32 c = 0; c < m_layout->columns.size(); ++c) {
                const auto& col = m_layout->columns[c];
                if (col.lifecycle.tag || col.lifecycle.triviallyDestructible) {
                    continue;
                }
                for (u32 r = 0; r < m_header.count; ++r) {
                    col.lifecycle.destroy(elementRaw(c, r));
                }
            }
        }
        m_pool->release(m_buffer, m_header.chunkBytes, m_layout->alignment);
        m_buffer = nullptr;
        m_header.count = 0;
    }

    ChunkPool* m_pool = nullptr;
    const ChunkLayout* m_layout = nullptr;
    std::byte* m_buffer = nullptr;
    ChunkHeader m_header{};
    std::vector<Tick> m_columnChangedTick;
    std::vector<Tick> m_columnAddedTick;
};

// 청크 배치 처리용 경량 뷰 (SoA 컬럼에 연속 std::span 으로 접근).
class ChunkView {
public:
    ChunkView(Chunk& chunk, Tick tick) noexcept : m_chunk(&chunk), m_tick(tick) {}

    [[nodiscard]] ArchetypeId archetypeId() const noexcept { return m_chunk->header().archetypeId; }
    [[nodiscard]] ChunkId chunkIndex() const noexcept { return m_chunk->header().chunkIndex; }
    [[nodiscard]] u32 count() const noexcept { return m_chunk->count(); }
    [[nodiscard]] u32 capacity() const noexcept { return m_chunk->capacity(); }
    [[nodiscard]] std::span<const EntityId> entities() const noexcept { return m_chunk->entities(); }

    template <Component T>
    [[nodiscard]] bool hasColumn() const noexcept {
        return m_chunk->layout().findColumnIndex(componentTypeId<T>()) != nullptr;
    }

    template <Component T>
    [[nodiscard]] std::span<const T> column() const noexcept {
        if constexpr (kIsTagComponent<T>) {
            return {};
        } else {
            const u32* colIdx = m_chunk->layout().findColumnIndex(componentTypeId<T>());
            if (colIdx == nullptr) {
                return {};
            }
            return {static_cast<const T*>(m_chunk->columnDataRaw(*colIdx)), m_chunk->count()};
        }
    }

    template <Component T>
    [[nodiscard]] std::span<T> mutableColumn() noexcept {
        if constexpr (kIsTagComponent<T>) {
            return {};
        } else {
            const u32* colIdx = m_chunk->layout().findColumnIndex(componentTypeId<T>());
            if (colIdx == nullptr) {
                return {};
            }
            Tick* ticks = m_chunk->changedTicks(*colIdx);
            std::fill_n(ticks, m_chunk->count(), m_tick);
            m_chunk->markColumnChanged(*colIdx, m_tick);
            return {static_cast<T*>(m_chunk->columnDataRaw(*colIdx)), m_chunk->count()};
        }
    }

private:
    Chunk* m_chunk;
    Tick m_tick;
};

} // namespace cytoryta
