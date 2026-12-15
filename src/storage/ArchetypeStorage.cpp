#include <cytoryta/storage/ArchetypeStorage.hpp>

#include <algorithm>
#include <format>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

ArchetypeStorage::ArchetypeStorage(usize targetChunkBytes, std::pmr::memory_resource* memoryResource)
    : m_targetChunkBytes(std::max<usize>(targetChunkBytes, 256)), m_chunkPool(memoryResource) {
    // ID 0: 빈 Archetype (컴포넌트가 없는 엔티티들이 소속)
    getOrCreateArchetype(ComponentSignature{});
}

ArchetypeId ArchetypeStorage::getOrCreateArchetype(const ComponentSignature& sig) {
    if (const auto it = m_signatureToId.find(sig); it != m_signatureToId.end()) {
        return it->second;
    }
    CYTORYTA_VERIFY(m_archetypes.size() < EcsLimits::kMaxArchetypes, "Archetype limit reached");

    auto arch = std::make_unique<Archetype>();
    arch->id = static_cast<ArchetypeId>(m_archetypes.size());
    arch->signature = sig;

    std::vector<ComponentColumnInfo> cols;
    cols.reserve(sig.size());
    for (const ComponentTypeId tid : sig.types()) {
        CYTORYTA_VERIFY(tid < m_typeInfos.size() && m_typeInfos[tid].typeId != kInvalidComponentTypeId,
                        "ArchetypeStorage: unregistered component type");
        cols.push_back(m_typeInfos[tid]);
    }
    arch->layout = ChunkLayout::compute(cols, m_targetChunkBytes);

    const ArchetypeId id = arch->id;
    m_signatureToId.emplace(sig, id);
    m_archetypes.push_back(std::move(arch));
    ++m_structuralVersion;
    return id;
}

ArchetypeId ArchetypeStorage::getOrCreateAddTransition(ArchetypeId from, ComponentTypeId added) {
    Archetype& src = *m_archetypes[from];
    if (const ArchetypeId* cached = src.addTransitions.find(added)) {
        return *cached;
    }
    const ComponentSignature dstSig = src.signature.with(added);
    const ArchetypeId dstId = getOrCreateArchetype(dstSig);
    src.addTransitions.insertOrAssign(added, dstId);
    m_archetypes[dstId]->removeTransitions.insertOrAssign(added, from);
    return dstId;
}

ArchetypeId ArchetypeStorage::getOrCreateRemoveTransition(ArchetypeId from, ComponentTypeId removed) {
    Archetype& src = *m_archetypes[from];
    if (const ArchetypeId* cached = src.removeTransitions.find(removed)) {
        return *cached;
    }
    const ComponentSignature dstSig = src.signature.without(removed);
    const ArchetypeId dstId = getOrCreateArchetype(dstSig);
    src.removeTransitions.insertOrAssign(removed, dstId);
    m_archetypes[dstId]->addTransitions.insertOrAssign(removed, from);
    return dstId;
}

std::pair<u32, u32> ArchetypeStorage::allocateRow(Archetype& arch) {
    // 마지막 청크 또는 여유 공간이 있는 청크 탐색 (보통 마지막 청크가 비어 있음)
    for (usize i = arch.chunks.size(); i > 0; --i) {
        const u32 ci = static_cast<u32>(i - 1);
        if (!arch.chunks[ci].full()) {
            const u32 row = arch.chunks[ci].count();
            arch.chunks[ci].setCount(row + 1);
            ++arch.entityCount;
            return {ci, row};
        }
    }
    const u32 ci = static_cast<u32>(arch.chunks.size());
    arch.chunks.emplace_back(&m_chunkPool, &arch.layout, arch.id, ci);
    arch.chunks[ci].setCount(1);
    ++arch.entityCount;
    return {ci, 0};
}

void ArchetypeStorage::relocateSharedColumns(const Archetype& srcArch, Chunk& srcChunk, u32 srcRow,
                                             const Archetype& dstArch, Chunk& dstChunk, u32 dstRow) noexcept {
    // 두 Archetype 의 컬럼 목록은 ComponentTypeId 오름차순으로 정렬되어 있으므로 선형 병합 스캔 (O(k1 + k2))
    const auto& srcCols = srcArch.layout.columns;
    const auto& dstCols = dstArch.layout.columns;
    u32 si = 0;
    u32 di = 0;
    while (si < srcCols.size() && di < dstCols.size()) {
        if (srcCols[si].typeId < dstCols[di].typeId) {
            ++si;
        } else if (dstCols[di].typeId < srcCols[si].typeId) {
            ++di;
        } else {
            const auto& col = srcCols[si];
            if (!col.lifecycle.tag) {
                col.lifecycle.relocate(dstChunk.elementRaw(di, dstRow), srcChunk.elementRaw(si, srcRow));
                ++m_componentMoveCount;
            }
            const Tick ch = srcChunk.changedTicks(si)[srcRow];
            const Tick ad = srcChunk.addedTicks(si)[srcRow];
            dstChunk.changedTicks(di)[dstRow] = ch;
            dstChunk.addedTicks(di)[dstRow] = ad;
            dstChunk.markColumnChanged(di, ch);
            dstChunk.markColumnAdded(di, ad);
            ++si;
            ++di;
        }
    }
}

void ArchetypeStorage::compactEmptyChunk(Archetype& arch, u32 chunkIdx) noexcept {
    const u32 lastIdx = static_cast<u32>(arch.chunks.size() - 1);
    if (chunkIdx != lastIdx) {
        arch.chunks[chunkIdx] = std::move(arch.chunks[lastIdx]);
        arch.chunks[chunkIdx].setChunkIndex(chunkIdx);
        // 이동된 청크의 모든 엔티티 위치 갱신
        const std::span<const EntityId> ents = arch.chunks[chunkIdx].entities();
        for (u32 r = 0; r < ents.size(); ++r) {
            m_locations[ents[r].index()] = EntityLocation{arch.id, chunkIdx, r};
        }
    }
    arch.chunks.pop_back();
}

void ArchetypeStorage::setLocation(EntityId e, EntityLocation loc) {
    const u32 idx = e.index();
    if (idx >= m_locations.size()) {
        m_locations.resize(static_cast<usize>(idx) + 1);
    }
    m_locations[idx] = loc;
}

void ArchetypeStorage::attachEntity(EntityId e) {
    Archetype& emptyArch = *m_archetypes[0];
    auto [ci, row] = allocateRow(emptyArch);
    emptyArch.chunks[ci].entitiesPtr()[row] = e;
    setLocation(e, EntityLocation{0, ci, row});
    ++m_structuralVersion;
}

bool ArchetypeStorage::detachEntity(EntityId e) {
    const EntityLocation loc = locationOf(e);
    if (!loc.valid()) {
        return false;
    }
    Archetype& arch = *m_archetypes[loc.archetypeId];
    Chunk& chunk = arch.chunks[loc.chunkIndex];
    const EntityId moved = chunk.swapRemoveRow(loc.rowIndex);
    --arch.entityCount;
    if (moved.valid()) {
        m_locations[moved.index()] = EntityLocation{loc.archetypeId, loc.chunkIndex, loc.rowIndex};
    }
    if (chunk.empty() && arch.chunks.size() > 1) {
        compactEmptyChunk(arch, loc.chunkIndex);
    }
    m_locations[e.index()] = EntityLocation{};
    ++m_structuralVersion;
    return true;
}

void ArchetypeStorage::clear() noexcept {
    for (auto& arch : m_archetypes) {
        arch->chunks.clear();
        arch->entityCount = 0;
    }
    m_locations.clear();
    m_chunkPool.purge();
    ++m_structuralVersion;
}

ArchetypeStatistics ArchetypeStorage::statistics() const noexcept {
    ArchetypeStatistics s;
    s.archetypeCount = m_archetypes.size();
    s.transitionCount = m_transitionCount;
    s.componentMoveCount = m_componentMoveCount;
    s.recycledChunks = m_chunkPool.recycledCount();
    s.memoryReservedBytes = m_chunkPool.totalReservedBytes() + m_locations.capacity() * sizeof(EntityLocation);

    usize totalCapacitySlots = 0;
    usize totalUsedSlots = 0;
    for (const auto& arch : m_archetypes) {
        s.chunkCount += arch->chunks.size();
        s.totalEntities += arch->entityCount;
        usize bytesPerEntity = sizeof(EntityId);
        for (const auto& col : arch->layout.columns) {
            bytesPerEntity += (col.lifecycle.tag ? 0 : col.lifecycle.size) + 2 * sizeof(Tick);
        }
        s.memoryUsedBytes += arch->entityCount * bytesPerEntity;
        for (const auto& chunk : arch->chunks) {
            totalCapacitySlots += chunk.capacity();
            totalUsedSlots += chunk.count();
        }
    }
    s.chunkUtilization = totalCapacitySlots == 0
                             ? 0.0
                             : static_cast<f64>(totalUsedSlots) / static_cast<f64>(totalCapacitySlots);
    return s;
}

EcsResult<void> ArchetypeStorage::validate() const {
    usize countedEntities = 0;
    for (ArchetypeId aid = 0; aid < m_archetypes.size(); ++aid) {
        const Archetype& arch = *m_archetypes[aid];
        if (arch.id != aid) {
            return makeEcsError(EcsErrorCode::ValidationFailed,
                                std::format("archetype id mismatch: {} vs {}", arch.id, aid));
        }
        usize archEntities = 0;
        for (u32 ci = 0; ci < arch.chunks.size(); ++ci) {
            const Chunk& chunk = arch.chunks[ci];
            if (chunk.header().archetypeId != aid || chunk.header().chunkIndex != ci) {
                return makeEcsError(EcsErrorCode::ValidationFailed, "chunk header mismatch");
            }
            if (chunk.count() > chunk.capacity()) {
                return makeEcsError(EcsErrorCode::ValidationFailed, "chunk count exceeds capacity");
            }
            const auto ents = chunk.entities();
            for (u32 r = 0; r < ents.size(); ++r) {
                const EntityLocation loc = locationOf(ents[r]);
                if (loc.archetypeId != aid || loc.chunkIndex != ci || loc.rowIndex != r) {
                    return makeEcsError(
                        EcsErrorCode::ValidationFailed,
                        std::format("entity {:#x} location mismatch in archetype {}", ents[r].raw, aid));
                }
            }
            archEntities += chunk.count();
        }
        if (archEntities != arch.entityCount) {
            return makeEcsError(EcsErrorCode::ValidationFailed, "archetype entityCount mismatch");
        }
        countedEntities += archEntities;
    }

    usize validLocations = 0;
    for (const EntityLocation& loc : m_locations) {
        if (loc.valid()) {
            ++validLocations;
        }
    }
    if (validLocations != countedEntities) {
        return makeEcsError(EcsErrorCode::ValidationFailed, "EntityLocation count mismatch with chunk entities");
    }
    return {};
}

} // namespace cytoryta
