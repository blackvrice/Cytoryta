#include <cytoryta/base/Error.hpp>

#include <array>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {
namespace {

constexpr std::array<std::string_view, 29> kNames{
    "None",
    "InvalidEntity",
    "StaleEntity",
    "WrongWorld",
    "EntityLimitReached",
    "ComponentMissing",
    "ComponentAlreadyPresent",
    "ComponentNotRegistered",
    "DuplicateComponent",
    "StableIdCollision",
    "InvalidComponentName",
    "StructureLocked",
    "AccessViolation",
    "DuplicateSystem",
    "UnknownSystem",
    "DependencyCycle",
    "NotCopyable",
    "InvalidArgument",
    "ValidationFailed",
    "MissingStableKey",
    "DuplicateStableKey",
    "MemoryBudgetExceeded",
    "ArchetypeLimitReached",
    "ComponentLimitReached",
    "StorageLimitReached",
    "QueryLimitReached",
    "AllocationFailed",
    "UnsupportedStorageOperation",
    "Cancelled",
};

constexpr std::string_view kPrefix = "ecs.";

} // namespace

std::string_view ecsErrorCodeName(EcsErrorCode code) noexcept {
    const auto i = static_cast<usize>(code);
    return i < kNames.size() ? kNames[i] : std::string_view("Unknown");
}

ErrorCode toErrorCode(EcsErrorCode code) noexcept {
    switch (code) {
    case EcsErrorCode::None:
        return ErrorCode::Unknown;
    case EcsErrorCode::InvalidEntity:
    case EcsErrorCode::WrongWorld:
    case EcsErrorCode::InvalidComponentName:
    case EcsErrorCode::InvalidArgument:
        return ErrorCode::InvalidArgument;
    case EcsErrorCode::StaleEntity:
    case EcsErrorCode::ComponentMissing:
    case EcsErrorCode::ComponentNotRegistered:
    case EcsErrorCode::UnknownSystem:
    case EcsErrorCode::MissingStableKey:
        return ErrorCode::NotFound;
    case EcsErrorCode::EntityLimitReached:
    case EcsErrorCode::ArchetypeLimitReached:
    case EcsErrorCode::ComponentLimitReached:
    case EcsErrorCode::StorageLimitReached:
    case EcsErrorCode::QueryLimitReached:
    case EcsErrorCode::MemoryBudgetExceeded:
        return ErrorCode::OutOfRange;
    case EcsErrorCode::AllocationFailed:
        return ErrorCode::OutOfMemory;
    case EcsErrorCode::UnsupportedStorageOperation:
        return ErrorCode::Unsupported;
    case EcsErrorCode::Cancelled:
        return ErrorCode::Cancelled;
    case EcsErrorCode::ComponentAlreadyPresent:
    case EcsErrorCode::DuplicateComponent:
    case EcsErrorCode::DuplicateSystem:
        return ErrorCode::AlreadyExists;
    case EcsErrorCode::StableIdCollision:
    case EcsErrorCode::DependencyCycle:
    case EcsErrorCode::ValidationFailed:
    case EcsErrorCode::DuplicateStableKey:
        return ErrorCode::ValidationFailed;
    case EcsErrorCode::StructureLocked:
    case EcsErrorCode::AccessViolation:
        return ErrorCode::PermissionDenied;
    case EcsErrorCode::NotCopyable:
        return ErrorCode::Unsupported;
    }
    return ErrorCode::Unknown;
}

EcsErrorCode ecsErrorCode(const Error& error) noexcept {
    std::string_view ctx = error.context;
    if (!ctx.starts_with(kPrefix)) {
        return EcsErrorCode::None;
    }
    ctx.remove_prefix(kPrefix.size());
    const usize end = ctx.find(':');
    const std::string_view name = ctx.substr(0, end);
    for (usize i = 1; i < kNames.size(); ++i) {
        if (kNames[i] == name) {
            return static_cast<EcsErrorCode>(i);
        }
    }
    return EcsErrorCode::None;
}

std::unexpected<Error> makeEcsError(EcsErrorCode code, std::string message, std::string_view context) {
    std::string ctx;
    ctx.reserve(kPrefix.size() + 32 + context.size());
    ctx.append(kPrefix);
    ctx.append(ecsErrorCodeName(code));
    if (!context.empty()) {
        ctx.append(": ");
        ctx.append(context);
    }
    return makeError(toErrorCode(code), std::move(message), std::move(ctx));
}

} // namespace cytoryta
