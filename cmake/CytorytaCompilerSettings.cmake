# 컴파일러 공통 설정 (Axiontela · Serivexa 와 같은 규칙 — 같은 CRT · 같은 postfix 여야 한 프로세스에 같이 링크된다).
# 경고 플래그는 빌드 트리 전용 (소비자에게 전파하지 않는다).

if(NOT CMAKE_CXX_STANDARD)
    set(CMAKE_CXX_STANDARD 23)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(CMAKE_DEBUG_POSTFIX d)

# Windows CRT: 기본 동적 CRT (/MD · /MDd) — Axiontela 패키지와 같아야 한다.
option(CYTORYTA_MSVC_STATIC_RUNTIME "Use the static MSVC runtime (/MT)" OFF)
if(CYTORYTA_MSVC_STATIC_RUNTIME)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

add_library(cytoryta_warnings INTERFACE)
if(MSVC)
    target_compile_options(cytoryta_warnings INTERFACE /W4 /permissive- /Zc:__cplusplus /Zc:preprocessor)
    if(CYTORYTA_WARNINGS_AS_ERRORS)
        target_compile_options(cytoryta_warnings INTERFACE /WX)
    endif()
else()
    target_compile_options(cytoryta_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
        -Wnon-virtual-dtor -Wold-style-cast -Woverloaded-virtual)
    # GCC 12+ 는 -O2/-O3 에서 std::variant 이동 경로에 거짓 maybe-uninitialized 를 낸다
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(cytoryta_warnings INTERFACE -Wno-maybe-uninitialized)
    endif()
    if(CYTORYTA_WARNINGS_AS_ERRORS)
        target_compile_options(cytoryta_warnings INTERFACE -Werror)
    endif()
endif()

add_library(cytoryta_sanitizers INTERFACE)
if(CYTORYTA_ENABLE_SANITIZERS)
    if(MSVC)
        add_compile_options(/fsanitize=address)
    else()
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()
if(CYTORYTA_ENABLE_TSAN AND NOT MSVC)
    add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
    add_link_options(-fsanitize=thread)
endif()

# cytoryta_deterministic_fp — 같은 바이너리 안의 결정론을 위한 부동소수 규칙 (Genesyra sbx_simulation_flags 와 같다).
# Cytoryta 자체 · 시험은 이것으로 빌드한다. 소비자의 System 코드에는 전파하지 않는다 — 결정론이 필요한 소비자는 자기
# 시뮬레이션 코드에 같은 플래그를 건다 (docs/DETERMINISM.md 4장).
add_library(cytoryta_deterministic_fp INTERFACE)
if(MSVC)
    target_compile_options(cytoryta_deterministic_fp INTERFACE /fp:precise)
else()
    # Clang 의 기본값은 -ffp-contract=on (문장 안 FMA 결합) 이라 명시적으로 끈다.
    target_compile_options(cytoryta_deterministic_fp INTERFACE -ffp-contract=off -fno-fast-math)
endif()
