#include <cytoryta/component/ComponentRegistry.hpp>

#include <algorithm>
#include <atomic>
#include <string>

#include <cytoryta/base/Assert.hpp>
#include <cytoryta/base/Limits.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

namespace detail {

ComponentTypeId allocateComponentTypeId() noexcept {
    static std::atomic<u32> next{0};
    const u32 id = next.fetch_add(1, std::memory_order_relaxed);
    CYTORYTA_VERIFY(id < EcsLimits::kMaxComponentTypes, "too many component types in this process");
    return static_cast<ComponentTypeId>(id);
}

} // namespace detail

const ComponentDescriptor* ComponentRegistry::find(StableId id) const noexcept {
    const auto it = std::lower_bound(m_descriptors.begin(), m_descriptors.end(), id,
                                     [](const ComponentDescriptor& d, StableId v) { return d.stableId < v; });
    return (it != m_descriptors.end() && it->stableId == id) ? &*it : nullptr;
}

const ComponentDescriptor* ComponentRegistry::find(std::string_view name) const noexcept {
    return find(stableIdFromName(name));
}

const ComponentDescriptor* ComponentRegistry::findByTypeId(ComponentTypeId typeId) const noexcept {
    if (typeId == kInvalidComponentTypeId) {
        return nullptr;
    }
    for (const ComponentDescriptor& d : m_descriptors) {
        if (d.typeId == typeId) {
            return &d;
        }
    }
    return nullptr;
}

EcsResult<ComponentTypeId> ComponentRegistry::registerRuntime(ComponentDescriptor descriptor) {
    if (!isValidComponentName(descriptor.name)) {
        return makeEcsError(EcsErrorCode::InvalidComponentName,
                            "invalid component name '" + std::string(descriptor.name) + "'");
    }
    if (descriptor.stableId == 0) {
        descriptor.stableId = stableIdFromName(descriptor.name);
    }
    if (descriptor.version == 0) {
        descriptor.version = 1;
    }
    descriptor.flags = effectiveFlags(descriptor.flags);
    if (descriptor.align == 0) {
        descriptor.align = 1;
    }
    if (descriptor.typeId == kInvalidComponentTypeId) {
        descriptor.typeId = detail::allocateComponentTypeId();
    }
    const ComponentTypeId assignedId = descriptor.typeId;
    if (auto r = insert(std::move(descriptor)); !r) {
        return std::unexpected(std::move(r.error()));
    }
    return assignedId;
}

EcsResult<void> ComponentRegistry::insert(ComponentDescriptor d) {
    if (!isValidComponentName(d.name)) {
        return makeEcsError(EcsErrorCode::InvalidComponentName, "invalid component name '" + std::string(d.name) + "'");
    }
    if (hasFlag(d.flags, ComponentFlags::Hashed) && !d.reflectable) {
        return makeEcsError(EcsErrorCode::InvalidArgument,
                            "component '" + std::string(d.name) + "' is Hashed but has no reflect() function");
    }
    const auto it = std::lower_bound(m_descriptors.begin(), m_descriptors.end(), d.stableId,
                                     [](const ComponentDescriptor& x, StableId v) { return x.stableId < v; });
    if (it != m_descriptors.end() && it->stableId == d.stableId) {
        if (it->typeId == d.typeId) {
            return makeEcsError(EcsErrorCode::DuplicateComponent,
                                "component '" + std::string(d.name) + "' is already registered");
        }
        // 다른 C++ 타입이 같은 stableId 를 쓴다: 같은 이름을 두 타입에 붙였거나 (흔한 실수) FNV-1a 충돌
        if (it->name == d.name) {
            return makeEcsError(EcsErrorCode::StableIdCollision,
                                "component name '" + std::string(d.name) + "' is used by two different types");
        }
        return makeEcsError(EcsErrorCode::StableIdCollision, "stableId collision between '" + std::string(it->name) +
                                                                 "' and '" + std::string(d.name) + "'");
    }
    m_descriptors.insert(it, std::move(d));
    return {};
}

} // namespace cytoryta
