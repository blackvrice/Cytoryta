# 벤치마크. Release 로 빌드해 실행한다 (docs/PERFORMANCE.md).
#   CytorytaBench                  — Cytoryta 단독 (Genesyra 와 같은 ecs.iterate · ecs.churn + each · parallelEach · Scheduler · 해시)
#   CytorytaBenchCompareGenesyra   — 같은 바이너리에서 Genesyra ECS 와 나란히 (CYTORYTA_SANDBOX_DIR 필요)

add_executable(CytorytaBench cytoryta_bench.cpp)
target_link_libraries(CytorytaBench PRIVATE Cytoryta::Core cytoryta_deterministic_fp)
target_compile_options(CytorytaBench PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
set_target_properties(CytorytaBench PROPERTIES FOLDER "Cytoryta/Benchmarks")

if(CYTORYTA_SANDBOX_DIR)
    include("${PROJECT_SOURCE_DIR}/cmake/CytorytaSandboxEcs.cmake")
    add_executable(CytorytaBenchCompareGenesyra compare_genesyra.cpp)
    target_link_libraries(CytorytaBenchCompareGenesyra PRIVATE Cytoryta::Core cytoryta_sandbox_ecs cytoryta_deterministic_fp)
    target_compile_options(CytorytaBenchCompareGenesyra PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
    set_target_properties(CytorytaBenchCompareGenesyra PROPERTIES FOLDER "Cytoryta/Benchmarks")
endif()
