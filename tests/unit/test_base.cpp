#include <doctest/doctest.h>

#include <cytoryta/base/Error.hpp>
#include <cytoryta/base/Limits.hpp>
#include <cytoryta/base/Version.hpp>

using namespace cytoryta;

TEST_CASE("error: makeEcsError round-trips the ECS code through the Axiontela error") {
    for (const EcsErrorCode code : {EcsErrorCode::InvalidEntity, EcsErrorCode::StaleEntity, EcsErrorCode::WrongWorld,
                                    EcsErrorCode::EntityLimitReached, EcsErrorCode::ComponentMissing,
                                    EcsErrorCode::StructureLocked, EcsErrorCode::DependencyCycle,
                                    EcsErrorCode::DuplicateStableKey, EcsErrorCode::NotCopyable}) {
        EcsResult<int> r = makeEcsError(code, "message", "detail");
        REQUIRE_FALSE(r.has_value());
        CHECK(ecsErrorCode(r.error()) == code);
        CHECK_FALSE(ecsErrorCodeName(code).empty());
        CHECK(r.error().message == "message");
    }
}

TEST_CASE("error: a foreign Axiontela error maps to None") {
    const Error e = axiontela::makeError(axiontela::ErrorCode::NotFound, "x", "somewhere").error();
    CHECK(ecsErrorCode(e) == EcsErrorCode::None);
}

TEST_CASE("version: generated header matches the project version") {
    CHECK(CYTORYTA_VERSION_MAJOR == 0);
    CHECK(CYTORYTA_VERSION_MINOR == 3);
    CHECK(std::string_view(CYTORYTA_VERSION_STRING) == "0.3.0");
    CHECK(std::string_view(kAxiontelaVersionString) == "0.3.0");
    CHECK(EcsLimits::kMaxEntitySlots == 0xFFFF'FFFEu);
}
