cmake_minimum_required(VERSION 3.28)
project(Cytoryta VERSION 0.4.0 DESCRIPTION "Cross-platform C++23 Entity Component System SDK" LANGUAGES CXX)

# Cytoryta — 독립 C++23 ECS SDK (Axiontela 기반). docs/ARCHITECTURE.md
# 모듈 그래프: cmake/CytorytaModuleGraph.cmake (단일 진실원)

set(CYTORYTA_IS_TOP_LEVEL ${PROJECT_IS_TOP_LEVEL})

option(CYTORYTA_BUILD_TESTS "Build Cytoryta tests" ${CYTORYTA_IS_TOP_LEVEL})
option(CYTORYTA_BUILD_EXAMPLES "Build Cytoryta examples" ${CYTORYTA_IS_TOP_LEVEL})
option(CYTORYTA_BUILD_BENCHMARKS "Build Cytoryta benchmarks" OFF)
option(CYTORYTA_INSTALL "Generate Cytoryta install rules" ON)
option(CYTORYTA_WARNINGS_AS_ERRORS "Treat warnings as errors" OFF)
option(CYTORYTA_ENABLE_SANITIZERS "Build with ASan + UBSan (GCC/Clang) or ASan (MSVC)" OFF)
option(CYTORYTA_ENABLE_TSAN "Build with ThreadSanitizer (GCC/Clang only)" OFF)
# Sandbox (Genesyra) 체크아웃 — 있으면 Sandbox 의 실제 core/ecs 소스를 같이 빌드해 결과를 직접 비교한다 (Oracle 시험 · 기준선 벤치)
set(CYTORYTA_SANDBOX_DIR "" CACHE PATH "Sandbox (Genesyra) checkout (optional, oracle tests and baseline benchmarks only)")

# 정적 라이브러리가 기본이다. BUILD_SHARED_LIBS=ON 이면 모듈마다 동적 라이브러리 (Axiontela · Serivexa 와 같은 규칙):
# Windows 는 WINDOWS_EXPORT_ALL_SYMBOLS — 공개 헤더에 내보내야 하는 전역 데이터를 두지 않는다.
# 동적 라이브러리 바이너리 패키지는 [계획] v0.8 — tools/package.cmake 는 정적만 만든다.
if(BUILD_SHARED_LIBS)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
        set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
    endif()
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(cmake/CytorytaModuleGraph.cmake)
include(cmake/CytorytaCompilerSettings.cmake)
include(cmake/CytorytaModules.cmake)

# --- Axiontela ---------------------------------------------------------------
# PACKAGE (기본): cytoryta.lock.json 의 정확한 버전 · SHA-256 으로 바이너리 패키지를 받는다 (최신을 자동으로 받지 않는다).
# SYSTEM: 설치된 패키지 (CMAKE_PREFIX_PATH). SOURCE: 로컬 체크아웃 add_subdirectory (SDK 개발 전용).
set(CYTORYTA_AXIONTELA_MODE "PACKAGE" CACHE STRING "How to obtain Axiontela (PACKAGE | SYSTEM | SOURCE)")
set_property(CACHE CYTORYTA_AXIONTELA_MODE PROPERTY STRINGS PACKAGE SYSTEM SOURCE)
set(CYTORYTA_AXIONTELA_SOURCE_DIR "${PROJECT_SOURCE_DIR}/../Axiontela" CACHE PATH "Axiontela checkout (SOURCE mode)")
include(cmake/AxiontelaDependency.cmake)
axiontela_dependency(
    MODE ${CYTORYTA_AXIONTELA_MODE}
    LOCKFILE "${PROJECT_SOURCE_DIR}/cytoryta.lock.json"
    SOURCE_DIR "${CYTORYTA_AXIONTELA_SOURCE_DIR}"
    COMPONENTS ${CYTORYTA_AXIONTELA_COMPONENTS})
file(READ "${PROJECT_SOURCE_DIR}/cytoryta.lock.json" _cytoryta_lock)
string(JSON CYTORYTA_AXIONTELA_VERSION GET "${_cytoryta_lock}" sdks Axiontela version)
string(JSON CYTORYTA_SERIVEXA_VERSION ERROR_VARIABLE _cytoryta_err GET "${_cytoryta_lock}" sdks Serivexa version)
# 실제로 연결된 Axiontela 버전 (axiontela_dependency 는 함수라 Axiontela_VERSION 이 여기까지 오지 않는다)
if(CYTORYTA_AXIONTELA_MODE STREQUAL "SOURCE")
    file(STRINGS "${CYTORYTA_AXIONTELA_SOURCE_DIR}/CMakeLists.txt" _ax_project REGEX "^project\\(Axiontela VERSION")
    string(REGEX MATCH "VERSION ([0-9.]+)" _ax_match "${_ax_project}")
    set(Axiontela_VERSION "${CMAKE_MATCH_1}")
else()
    set(PACKAGE_FIND_VERSION "${CYTORYTA_AXIONTELA_VERSION}")
    include("${Axiontela_DIR}/AxiontelaConfigVersion.cmake")
    set(Axiontela_VERSION "${PACKAGE_VERSION}")
endif()
string(REGEX MATCH "^[0-9]+\\.[0-9]+" _ax_found_mm "${Axiontela_VERSION}")
string(REGEX MATCH "^[0-9]+\\.[0-9]+" _ax_lock_mm "${CYTORYTA_AXIONTELA_VERSION}")
if(NOT _ax_found_mm STREQUAL _ax_lock_mm)
    message(FATAL_ERROR "Cytoryta: Axiontela ${Axiontela_VERSION} found, lock file requires ${_ax_lock_mm}.x ABI")
endif()

# --- 버전 헤더 (설치된다) -------------------------------------------------
set(CYTORYTA_GENERATED_INCLUDE_DIR "${PROJECT_BINARY_DIR}/generated/include")
if(NOT DEFINED CYTORYTA_GIT_COMMIT)
    find_package(Git QUIET)
    set(CYTORYTA_GIT_COMMIT "unknown")
    if(GIT_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/.git")
        execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            OUTPUT_VARIABLE CYTORYTA_GIT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(NOT CYTORYTA_GIT_COMMIT)
            set(CYTORYTA_GIT_COMMIT "unknown")
        endif()
    endif()
endif()
configure_file(cmake/Version.hpp.in "${CYTORYTA_GENERATED_INCLUDE_DIR}/cytoryta/base/Version.hpp" @ONLY)

# --- 모듈 ------------------------------------------------------------------
cytoryta_resolve_enabled_modules()
foreach(module IN LISTS CYTORYTA_MODULES)
    if(module IN_LIST CYTORYTA_ENABLED_MODULES)
        cytoryta_add_module(${module})
    endif()
endforeach()
target_include_directories(CytorytaBase PUBLIC "$<BUILD_INTERFACE:${CYTORYTA_GENERATED_INCLUDE_DIR}>")

# Cytoryta::Core — 켜진 모든 모듈
add_library(CytorytaCore INTERFACE)
add_library(Cytoryta::Core ALIAS CytorytaCore)
set_target_properties(CytorytaCore PROPERTIES EXPORT_NAME Core)
foreach(module IN LISTS CYTORYTA_ENABLED_MODULES)
    target_link_libraries(CytorytaCore INTERFACE Cytoryta${module})
endforeach()

message(STATUS "Cytoryta ${PROJECT_VERSION}: modules = ${CYTORYTA_ENABLED_MODULES}, Axiontela ${Axiontela_VERSION} (${CYTORYTA_AXIONTELA_MODE})")

# --- 테스트 · 예제 · 벤치마크 --------------------------------------------
if(CYTORYTA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(CYTORYTA_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
if(CYTORYTA_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()

# --- 설치 · 패키지 --------------------------------------------------------
if(CYTORYTA_INSTALL)
    include(cmake/CytorytaInstall.cmake)
endif()
