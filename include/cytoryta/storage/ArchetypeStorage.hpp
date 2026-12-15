#pragma once
// Archetype 기반 저장소 (Storage 모듈).
// 동일한 컴포넌트 집합(ComponentSignature)을 가진 엔티티들을 Archetype 으로 그룹화하고,
// 내부 데이터를 SoA Chunk 배열에 연속 저장한다.
//
// 특징
// - ArchetypeTransitionCache (Axiontela FlatMap): 컴포넌트 추가/제거 시 목적지 ArchetypeId 를 O(log k) 에 탐색.
// - Move-only, Over-aligned, Non-trivial, Empty(Tag) 컴포넌트 완벽 지원.
// - 원자적 Transition: 목적지 청크 할당을 먼저 수행하여 메모리 부족 시 원본 상태를 그대로 유지.
// - EntityLocation 테이블: EntityId.index() -> (archetypeId, chunkIndex, rowIndex) O(1) 조회.
//
// 스레드 안전: 구조 변경은 단일 스레드. 구조가 고정된 동안 여러 스레드가 서로 다른 청크를 병렬 처리 가능.

#include <algorithm>
#include <memory>
#include <memory_resource>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include <axiontela/collections/FlatMap.hpp>

#include <cytoryta/base/Assert.hpp>
#include <cytoryta/base/Error.hpp>
#include <cytoryta/base/Limits.hpp>
#include <cytoryta/component/Component.hpp>
#include <cytoryta/component/ComponentLifecycle.hpp>
#include <cytoryta/component/ComponentSignature.hpp>
#include <cytoryta/entity/EntityId.hpp>
#include <cytoryta/storage/ChunkStorage.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

struct ArchetypeStatistics {
    usize archetypeCount = 0;
    usize chunkCount = 0;
    usize totalEntities = 0;
    usize memoryReservedBytes = 0;
    usize memoryUsedBytes = 0;
    f64 chunkUtilization = 0.0;
    u64 transitionCount = 0;
    u64 componentMoveCount = 0;
    u64 recycledChunks = 0;
};

struct Archetype {
    ArchetypeId id = kInvalidArchetypeId;
    ComponentSignature signature;
    ChunkLayout layout;
    std::vector<Chunk> chunks;
    axiontela::FlatMap<ComponentTypeId, ArchetypeId> addTransitions;
    axiontela::FlatMap<ComponentTypeId, ArchetypeId> removeTransitions;
    usize entityCount = 0;

    [[nodiscard]] bool empty() const noexcept { return entityCount == 0; }
    [[nodiscard]] usize chunkCount() const noexcept { return chunks.size(); }
};

class ArchetypeStorage {
public:
    explicit ArchetypeStorage(usize targetChunkBytes = EcsLimits::kDefaultChunkBytes,
                              std::pmr::memory_resource* memoryResource = std::pmr::get_default_resource());
    ArchetypeStorage(const ArchetypeStorage&) = delete;
    ArchetypeStorage& operator=(const ArchetypeStorage&) = delete;
    ArchetypeStorage(ArchetypeStorage&&) noexcept = default;
    ArchetypeStorage& operator=(ArchetypeStorage&&) noexcept = default;
    ~ArchetypeStorage() = default;

    // 컴파일타임 컴포넌트 타입 메타데이터 등록 (이미 등록돼 있으면 무시)
    template <Component T>
    void ensureTypeRegistered() {
        const ComponentTypeId id = componentTypeId<T>();
        if (id < m_typeInfos.size() && m_typeInfos[id].typeId != kInvalidComponentTypeId) {
            return;
        }
        if (id >= m_typeInfos.size()) {
            m_typeInfos.resize(static_cast<usize>(id) + 1);
        }
        m_typeInfos[id] = ComponentColumnInfo{
            .name = ComponentTraits<T>::kName,
            .typeId = id,
            .stableId = ComponentTraits<T>::kStableId,
            .flags = ComponentTraits<T>::kFlags,
            .version = ComponentTraits<T>::kVersion,
            .lifecycle = ComponentLifecycle::of<T>(),
        };
    }

    // 새 엔티티를 빈 Archetype(ID 0) 에 배치한다.
    void attachEntity(EntityId e);
    // 엔티티를 소속 Archetype/Chunk 에서 제거한다 (모든 컴포넌트 소멸자 호출).
    bool detachEntity(EntityId e);

    // 컴포넌트 추가 (이미 있으면 Debug 단언, 교체가 필요하면 emplaceOrReplaceComponent)
    template <Component T, class... Args>
    T& addComponent(EntityId e, Tick tick, Args&&... args) {
        ensureTypeRegistered<T>();
        const ComponentTypeId tid = componentTypeId<T>();
        const EntityLocation loc = locationOf(e);
        CYTORYTA_VERIFY(loc.valid(), "ArchetypeStorage::addComponent on unattached entity");

        Archetype& srcArch = *m_archetypes[loc.archetypeId];
        CYTORYTA_ASSERT(!srcArch.signature.contains(tid), "component already present on entity");

        const ArchetypeId dstId = getOrCreateAddTransition(loc.archetypeId, tid);
        Archetype& dstArch = *m_archetypes[dstId];
        Chunk& srcChunk = srcArch.chunks[loc.chunkIndex];

        // 1) 목적지 청크 공간 확보 (할당 실패 시 원본 유지 — 강한 원자성)
        auto [dstChunkIdx, dstRow] = allocateRow(dstArch);
        Chunk& dstChunk = dstArch.chunks[dstChunkIdx];

        // 2) 새 컴포넌트 먼저 생성 (생성자가 예외를 던지면 목적지 행만 롤백, 원본 손상 없음)
        const u32* newColIdx = dstArch.layout.findColumnIndex(tid);
        CYTORYTA_ASSERT(newColIdx != nullptr, "destination archetype missing added component column");
        if constexpr (kIsTagComponent<T>) {
            (void)T(std::forward<Args>(args)...);
        } else {
            void* dstElem = dstChunk.elementRaw(*newColIdx, dstRow);
            try {
                ::new (dstElem) T(std::forward<Args>(args)...);
            } catch (...) {
                dstChunk.setCount(dstChunk.count() - 1);
                --dstArch.entityCount;
                throw;
            }
        }
        dstChunk.changedTicks(*newColIdx)[dstRow] = tick;
        dstChunk.addedTicks(*newColIdx)[dstRow] = tick;
        dstChunk.markColumnChanged(*newColIdx, tick);
        dstChunk.markColumnAdded(*newColIdx, tick);

        // 3) 기존 컴포넌트들을 srcChunk -> dstChunk 로 relocate
        relocateSharedColumns(srcArch, srcChunk, loc.rowIndex, dstArch, dstChunk, dstRow);
        dstChunk.entitiesPtr()[dstRow] = e;

        // 4) 원본 청크 빈 슬롯 메우기 및 위치 테이블 갱신
        const EntityId moved = srcChunk.fillHoleFromLast(loc.rowIndex);
        --srcArch.entityCount;
        if (moved.valid()) {
            setLocation(moved, EntityLocation{loc.archetypeId, loc.chunkIndex, loc.rowIndex});
        }
        if (srcChunk.empty() && srcArch.chunks.size() > 1) {
            compactEmptyChunk(srcArch, loc.chunkIndex);
        }

        setLocation(e, EntityLocation{dstId, dstChunkIdx, dstRow});
        ++m_transitionCount;
        ++m_structuralVersion;
        dstChunk.bumpVersion(m_structuralVersion);

        if constexpr (kIsTagComponent<T>) {
            return tagInstance<T>();
        } else {
            return *static_cast<T*>(dstChunk.elementRaw(*newColIdx, dstRow));
        }
    }

    template <Component T, class... Args>
    T& emplaceOrReplaceComponent(EntityId e, Tick tick, Args&&... args) {
        if (T* existing = tryGetForWrite<T>(e, tick)) {
            if constexpr (!kIsTagComponent<T>) {
                *existing = T(std::forward<Args>(args)...);
            }
            return *existing;
        }
        return addComponent<T>(e, tick, std::forward<Args>(args)...);
    }

    template <Component T>
    bool removeComponent(EntityId e) {
        const EntityLocation loc = locationOf(e);
        if (!loc.valid()) {
            return false;
        }
        const ComponentTypeId tid = componentTypeId<T>();
        Archetype& srcArch = *m_archetypes[loc.archetypeId];
        if (!srcArch.signature.contains(tid)) {
            return false;
        }

        const ArchetypeId dstId = getOrCreateRemoveTransition(loc.archetypeId, tid);
        Archetype& dstArch = *m_archetypes[dstId];
        Chunk& srcChunk = srcArch.chunks[loc.chunkIndex];

        // 1) 목적지 행 확보
        auto [dstChunkIdx, dstRow] = allocateRow(dstArch);
        Chunk& dstChunk = dstArch.chunks[dstChunkIdx];

        // 2) 제거되는 컴포넌트 소멸
        const u32* remColIdx = srcArch.layout.findColumnIndex(tid);
        if (remColIdx != nullptr && !srcArch.layout.columns[*remColIdx].lifecycle.tag) {
            srcArch.layout.columns[*remColIdx].lifecycle.destroy(srcChunk.elementRaw(*remColIdx, loc.rowIndex));
        }

        // 3) 나머지 컴포넌트 relocate
        relocateSharedColumns(srcArch, srcChunk, loc.rowIndex, dstArch, dstChunk, dstRow);
        dstChunk.entitiesPtr()[dstRow] = e;

        // 4) 원본 청크 정리 (제거된 컬럼은 이미 소멸됨 — 마지막 행이 있으면 해당 컬럼도 relocate)
        const u32 last = srcChunk.count() - 1;
        EntityId moved = kNullEntity;
        if (loc.rowIndex != last) {
            for (u32 c = 0; c < srcArch.layout.columns.size(); ++c) {
                const auto& col = srcArch.layout.columns[c];
                if (!col.lifecycle.tag) {
                    col.lifecycle.relocate(srcChunk.elementRaw(c, loc.rowIndex), srcChunk.elementRaw(c, last));
                }
                srcChunk.changedTicks(c)[loc.rowIndex] = srcChunk.changedTicks(c)[last];
                srcChunk.addedTicks(c)[loc.rowIndex] = srcChunk.addedTicks(c)[last];
            }
            srcChunk.entitiesPtr()[loc.rowIndex] = srcChunk.entitiesPtr()[last];
            moved = srcChunk.entitiesPtr()[loc.rowIndex];
        }
        srcChunk.setCount(last);
        --srcArch.entityCount;

        if (moved.valid()) {
            setLocation(moved, EntityLocation{loc.archetypeId, loc.chunkIndex, loc.rowIndex});
        }
        if (srcChunk.empty() && srcArch.chunks.size() > 1) {
            compactEmptyChunk(srcArch, loc.chunkIndex);
        }

        setLocation(e, EntityLocation{dstId, dstChunkIdx, dstRow});
        ++m_transitionCount;
        ++m_structuralVersion;
        dstChunk.bumpVersion(m_structuralVersion);
        return true;
    }

    template <Component T>
    [[nodiscard]] bool has(EntityId e) const noexcept {
        const EntityLocation loc = locationOf(e);
        if (!loc.valid()) {
            return false;
        }
        return m_archetypes[loc.archetypeId]->layout.findColumnIndex(componentTypeId<T>()) != nullptr;
    }

    template <Component T>
    [[nodiscard]] const T* tryGet(EntityId e) const noexcept {
        const EntityLocation loc = locationOf(e);
        if (!loc.valid()) {
            return nullptr;
        }
        const Archetype& arch = *m_archetypes[loc.archetypeId];
        const u32* colIdx = arch.layout.findColumnIndex(componentTypeId<T>());
        if (colIdx == nullptr) {
            return nullptr;
        }
        if constexpr (kIsTagComponent<T>) {
            return &tagInstance<T>();
        } else {
            return static_cast<const T*>(arch.chunks[loc.chunkIndex].elementRaw(*colIdx, loc.rowIndex));
        }
    }

    template <Component T>
    [[nodiscard]] T* tryGetForWrite(EntityId e, Tick tick) noexcept {
        const EntityLocation loc = locationOf(e);
        if (!loc.valid()) {
            return nullptr;
        }
        Archetype& arch = *m_archetypes[loc.archetypeId];
        const u32* colIdx = arch.layout.findColumnIndex(componentTypeId<T>());
        if (colIdx == nullptr) {
            return nullptr;
        }
        Chunk& chunk = arch.chunks[loc.chunkIndex];
        chunk.changedTicks(*colIdx)[loc.rowIndex] = tick;
        chunk.markColumnChanged(*colIdx, tick);
        if constexpr (kIsTagComponent<T>) {
            return &tagInstance<T>();
        } else {
            return static_cast<T*>(chunk.elementRaw(*colIdx, loc.rowIndex));
        }
    }

    template <Component T>
    bool markChanged(EntityId e, Tick tick) noexcept {
        const EntityLocation loc = locationOf(e);
        if (!loc.valid()) {
            return false;
        }
        Archetype& arch = *m_archetypes[loc.archetypeId];
        const u32* colIdx = arch.layout.findColumnIndex(componentTypeId<T>());
        if (colIdx == nullptr) {
            return false;
        }
        Chunk& chunk = arch.chunks[loc.chunkIndex];
        chunk.changedTicks(*colIdx)[loc.rowIndex] = tick;
        chunk.markColumnChanged(*colIdx, tick);
        return true;
    }

    template <Component T>
    [[nodiscard]] usize countOf() const noexcept {
        const ComponentTypeId tid = componentTypeId<T>();
        usize total = 0;
        for (const auto& arch : m_archetypes) {
            if (arch->layout.findColumnIndex(tid) != nullptr) {
                total += arch->entityCount;
            }
        }
        return total;
    }

    [[nodiscard]] EntityLocation locationOf(EntityId e) const noexcept {
        const u32 idx = e.index();
        if (idx >= m_locations.size()) {
            return {};
        }
        return m_locations[idx];
    }

    [[nodiscard]] usize archetypeCount() const noexcept { return m_archetypes.size(); }
    [[nodiscard]] const Archetype& archetype(ArchetypeId id) const noexcept { return *m_archetypes[id]; }
    [[nodiscard]] Archetype& archetype(ArchetypeId id) noexcept { return *m_archetypes[id]; }
    [[nodiscard]] u64 structuralVersion() const noexcept { return m_structuralVersion; }
    [[nodiscard]] usize targetChunkBytes() const noexcept { return m_targetChunkBytes; }
    [[nodiscard]] const ChunkPool& chunkPool() const noexcept { return m_chunkPool; }
    [[nodiscard]] ArchetypeStatistics statistics() const noexcept;
    [[nodiscard]] EcsResult<void> validate() const;

    void clear() noexcept;

private:
    template <Component T>
    static T& tagInstance() noexcept {
        static T instance{};
        return instance;
    }

    ArchetypeId getOrCreateArchetype(const ComponentSignature& sig);
    ArchetypeId getOrCreateAddTransition(ArchetypeId from, ComponentTypeId added);
    ArchetypeId getOrCreateRemoveTransition(ArchetypeId from, ComponentTypeId removed);
    std::pair<u32, u32> allocateRow(Archetype& arch);
    void relocateSharedColumns(const Archetype& srcArch, Chunk& srcChunk, u32 srcRow, const Archetype& dstArch,
                               Chunk& dstChunk, u32 dstRow) noexcept;
    void compactEmptyChunk(Archetype& arch, u32 chunkIdx) noexcept;
    void setLocation(EntityId e, EntityLocation loc);

    usize m_targetChunkBytes = EcsLimits::kDefaultChunkBytes;
    ChunkPool m_chunkPool;
    std::vector<ComponentColumnInfo> m_typeInfos;
    std::vector<std::unique_ptr<Archetype>> m_archetypes;
    std::unordered_map<ComponentSignature, ArchetypeId, ComponentSignatureHash> m_signatureToId;
    std::vector<EntityLocation> m_locations;
    u64 m_structuralVersion = 0;
    u64 m_transitionCount = 0;
    u64 m_componentMoveCount = 0;
};

} // namespace cytoryta
