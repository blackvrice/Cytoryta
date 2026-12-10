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
