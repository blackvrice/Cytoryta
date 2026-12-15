# Cytoryta 모듈 의존 그래프 — 단일 진실원.
#
# CMakeLists.txt (타깃 생성) 와 tools/check_module_deps.cmake (include 검사) 가 같이 읽는다.
# 규칙
#   - CYTORYTA_MODULES 는 위상 순서다: 모듈은 자기보다 앞에 있는 모듈에만 의존할 수 있다 (순환 금지).
#   - CYTORYTA_MODULE_DEPS_<M>           : 직접 include 하는 Cytoryta 모듈.
#   - CYTORYTA_MODULE_AXIONTELA_DEPS_<M> : 직접 include 하는 Axiontela 모듈 (Axiontela::<Name>).
#   - 모듈 이름은 PascalCase (타깃 Cytoryta::<Name>), 디렉터리는 소문자 (include/cytoryta/<name>, src/<name>).
#   - Cytoryta 는 Axiontela 에만 의존한다 (Serivexa 는 계획된 Serialization 모듈에서만, Nexoryta 는 절대 직접 의존하지 않는다).
#   - World ↔ Query 순환을 피하려고 Query 는 Storage (풀) 위에서만 동작하고, World 가 Query 를 만든다.
#
# 구현된 모듈만 여기에 있다. 계획된 모듈 (Archetype · Event · ChangeTracking · Resource · Reflection · Hierarchy ·
# Prefab · Serialization · Snapshot · Delta · Rollback · Inspection) 은 docs/roadmap/ROADMAP.md 에 있고, 구현될 때 이
# 표에 들어온다 — 빈 타깃을 미리 만들지 않는다.

set(CYTORYTA_MODULES
    Base
    Entity
    Component
    Storage
    Query
    World
    Command
    System
    Scheduler
    Determinism
    Simulation
    Diagnostics
)

set(CYTORYTA_MODULE_DEPS_Base "")
set(CYTORYTA_MODULE_DEPS_Entity Base)
set(CYTORYTA_MODULE_DEPS_Component Base Entity)
set(CYTORYTA_MODULE_DEPS_Storage Base Entity Component)
set(CYTORYTA_MODULE_DEPS_Query Base Entity Component Storage)
set(CYTORYTA_MODULE_DEPS_World Base Entity Component Storage Query)
set(CYTORYTA_MODULE_DEPS_Command Base Entity Component World)
set(CYTORYTA_MODULE_DEPS_System Base Entity Component World Command)
set(CYTORYTA_MODULE_DEPS_Scheduler Base Component World Command System)
set(CYTORYTA_MODULE_DEPS_Determinism Base Entity Component Storage World)
set(CYTORYTA_MODULE_DEPS_Simulation Base World Scheduler Determinism)
set(CYTORYTA_MODULE_DEPS_Diagnostics Base Component Storage World System Scheduler)

set(CYTORYTA_MODULE_AXIONTELA_DEPS_Base Base Diagnostics)
set(CYTORYTA_MODULE_AXIONTELA_DEPS_Entity Base)
set(CYTORYTA_MODULE_AXIONTELA_DEPS_Component Base Utility Math Collections)
set(CYTORYTA_MODULE_AXIONTELA_DEPS_Storage Base Collections Memory)
set(CYTORYTA_MODULE_AXIONTELA_DEPS_Query Base Utility Collections Task Memory)
set(CYTORYTA_MODULE_AXIONTELA_DEPS_World Base Collections Memory)
set(CYTORYTA_MODULE_AXIONTELA_DEPS_Command Base Memory)
set(CYTORYTA_MODULE_AXIONTELA_DEPS_System Base Task)
set(CYTORYTA_MODULE_AXIONTELA_DEPS_Scheduler Base Task)
set(CYTORYTA_MODULE_AXIONTELA_DEPS_Determinism Base Utility Random)
set(CYTORYTA_MODULE_AXIONTELA_DEPS_Simulation Base Time Utility)
set(CYTORYTA_MODULE_AXIONTELA_DEPS_Diagnostics Base Time Profiling)

# 이 SDK 가 쓰는 Axiontela 모듈 전체 (find_package COMPONENTS)
set(CYTORYTA_AXIONTELA_COMPONENTS Base Diagnostics Utility Math Collections Memory Task Random Time Profiling)
