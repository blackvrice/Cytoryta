#include <cytoryta/determinism/WorldHash.hpp>

#include <algorithm>
#include <charconv>
#include <format>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {
namespace {

struct HashedPool {
    const ComponentPoolBase* pool;
    const ComponentDescriptor* descriptor;
};

struct Keyed {
    u64 key;
    EntityId entity;
};

// Hashed 풀을 stableId 오름차순으로. 레지스트리에 없거나 해시 함수가 없으면 오류 (조용히 빼면 divergence 가 숨는다).
EcsResult<std::vector<HashedPool>> hashedPools(const World& world, const ComponentRegistry& registry) {
    std::vector<HashedPool> out;
    for (const ComponentPoolBase* pool : world.pools().sortedByStableId()) {
        if (!hasFlag(pool->flags(), ComponentFlags::Hashed)) {
            continue;
        }
        const ComponentDescriptor* d = registry.find(pool->stableId());
        if (d == nullptr || d->hash == nullptr) {
            return makeEcsError(EcsErrorCode::ComponentNotRegistered,
                                std::format("Hashed component '{}' is not registered (with reflect) in the "
                                            "ComponentRegistry",
                                            pool->name()),
                                "WorldHash");
        }
        out.push_back(HashedPool{pool, d});
    }
    return out;
}

EcsResult<std::vector<Keyed>> entitiesByKey(const World& world, const WorldHashOptions& options) {
    std::vector<Keyed> keyed;
    keyed.reserve(world.aliveCount());
    EcsResult<void> failure;
    world.forEachEntityByIndex([&](EntityId e) {
        if (!failure) {
            return;
        }
        if (options.includeEntity && !options.includeEntity(world, e)) {
            return;
        }
        if (!options.keyOf) {
            keyed.push_back(Keyed{e.index(), e});
            return;
        }
        const std::optional<u64> key = options.keyOf(world, e);
        if (!key) {
            failure = makeEcsError(EcsErrorCode::MissingStableKey,
                                   std::format("entity {:#x} has no stable key", e.raw), "WorldHash");
            return;
        }
        keyed.push_back(Keyed{*key, e});
    });
    if (!failure) {
        return std::unexpected(std::move(failure.error()));
    }
    std::sort(keyed.begin(), keyed.end(), [](const Keyed& a, const Keyed& b) { return a.key < b.key; });
    for (usize i = 1; i < keyed.size(); ++i) {
        if (keyed[i].key == keyed[i - 1].key) {
            return makeEcsError(EcsErrorCode::DuplicateStableKey, std::format("stable key {} is used twice", keyed[i].key),
                                "WorldHash");
        }
    }
    return keyed;
}

void hashEntity(axiontela::Fnv1a64& h, const Keyed& k, const std::vector<HashedPool>& pools) {
    h.u64le(k.key);
    for (const HashedPool& hp : pools) {
        const void* raw = hp.pool->getRaw(k.entity);
        if (raw == nullptr) {
            continue;
        }
        h.u64le(hp.descriptor->stableId);
        h.u64le(hp.descriptor->version);
        hp.descriptor->hash(raw, h);
    }
    h.u64le(kWorldHashEntityEndMarker);
}

} // namespace

EcsResult<u64> computeWorldHash(const World& world, const ComponentRegistry& registry, const WorldHashOptions& options) {
    auto pools = hashedPools(world, registry);
    if (!pools) {
        return std::unexpected(std::move(pools.error()));
    }
    auto entities = entitiesByKey(world, options);
    if (!entities) {
        return std::unexpected(std::move(entities.error()));
    }
    axiontela::Fnv1a64 h;
    if (options.header) {
        options.header(h);
    } else {
        h.string("CYTWH");
        h.u64le(kWorldHashFormatVersion);
        h.u64le(world.currentTick());
    }
    h.u64le(entities->size());
    for (const Keyed& k : *entities) {
        hashEntity(h, k, *pools);
    }
    if (options.tail) {
        options.tail(h);
    }
    return h.value();
}

EcsResult<std::vector<EntityHash>> computeEntityHashes(const World& world, const ComponentRegistry& registry,
                                                       const WorldHashOptions& options) {
    auto pools = hashedPools(world, registry);
    if (!pools) {
        return std::unexpected(std::move(pools.error()));
    }
    auto entities = entitiesByKey(world, options);
    if (!entities) {
        return std::unexpected(std::move(entities.error()));
    }
    std::vector<EntityHash> out;
    out.reserve(entities->size());
    for (const Keyed& k : *entities) {
        axiontela::Fnv1a64 h;
        hashEntity(h, k, *pools);
        out.push_back(EntityHash{k.key, k.entity, h.value()});
    }
    return out;
}

EcsResult<u64> computeComponentHash(const World& world, const ComponentRegistry& registry, EntityId entity,
                                    StableId component) {
    const ComponentDescriptor* d = registry.find(component);
    if (d == nullptr || d->hash == nullptr) {
        return makeEcsError(EcsErrorCode::ComponentNotRegistered, "component is not registered with reflect()");
    }
    const ComponentPoolBase* pool = world.pools().byStableId(component);
    const void* raw = pool == nullptr ? nullptr : pool->getRaw(entity);
    if (raw == nullptr) {
        return makeEcsError(EcsErrorCode::ComponentMissing, "entity has no such component", d->name);
    }
    axiontela::Fnv1a64 h;
    d->hash(raw, h);
    return h.value();
}

std::string formatHash(u64 hash) {
    return std::format("0x{:016x}", hash);
}

EcsResult<u64> parseHash(std::string_view text) {
    std::string_view digits = text;
    if (digits.starts_with("0x") || digits.starts_with("0X")) {
        digits.remove_prefix(2);
    }
    u64 value = 0;
    const auto [ptr, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), value, 16);
    if (digits.empty() || ec != std::errc{} || ptr != digits.data() + digits.size()) {
        return makeEcsError(EcsErrorCode::InvalidArgument, std::format("not a hexadecimal hash: '{}'", text));
    }
    return value;
}

} // namespace cytoryta
