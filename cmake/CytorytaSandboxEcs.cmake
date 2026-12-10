# Genesyra (Sandbox) ECS 의 최소 소스 집합을 정적 라이브러리 cytoryta_sandbox_ecs 로 만든다 — Oracle 시험과 기준선 벤치마크 전용.
# Cytoryta 자체는 Sandbox 에 의존하지 않는다 (설치 · 패키지에 들어가지 않는다). CYTORYTA_SANDBOX_DIR 이 있을 때만 include 한다.
if(TARGET cytoryta_sandbox_ecs)
    return()
endif()
if(NOT EXISTS "${CYTORYTA_SANDBOX_DIR}/core/ecs/Registry.hpp")
    message(FATAL_ERROR "CYTORYTA_SANDBOX_DIR=${CYTORYTA_SANDBOX_DIR} is not a Sandbox checkout")
endif()
# Genesyra ECS 의 최소 소스 집합 (모두 std 만 쓴다). 경고 규칙은 Genesyra 의 것이므로 cytoryta_warnings 를 붙이지 않는다.
set(_sbx "${CYTORYTA_SANDBOX_DIR}")
add_library(cytoryta_sandbox_ecs STATIC
    "${_sbx}/foundation/assert/Assert.cpp"
    "${_sbx}/foundation/log/Log.cpp"
    "${_sbx}/foundation/types/Error.cpp"
    "${_sbx}/core/ecs/EntityManager.cpp"
    "${_sbx}/core/ecs/Component.cpp"
    "${_sbx}/core/ecs/ComponentPool.cpp"
    "${_sbx}/core/ecs/Registry.cpp"
    "${_sbx}/core/ecs/EntityCommandBuffer.cpp"
    "${_sbx}/core/simulation/SimConstants.cpp")
target_include_directories(cytoryta_sandbox_ecs SYSTEM PUBLIC "${_sbx}")
target_compile_features(cytoryta_sandbox_ecs PUBLIC cxx_std_23)
target_compile_definitions(cytoryta_sandbox_ecs PUBLIC "$<$<CONFIG:Debug>:SBX_ENABLE_ASSERTS=1>")
target_compile_options(cytoryta_sandbox_ecs PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8;/W0>" "$<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-w>")
target_link_libraries(cytoryta_sandbox_ecs PUBLIC cytoryta_deterministic_fp cytoryta_sanitizers)
set_target_properties(cytoryta_sandbox_ecs PROPERTIES FOLDER "Cytoryta/Sandbox")

