# 설치된 (또는 압축을 푼) Cytoryta 바이너리 패키지만으로 빌드되는 외부 소비자 프로젝트. Cytoryta 소스 트리를 참조하지 않는다.
#
#   FIND_PACKAGE 모드: cmake -S tests/consumer -B <build> "-DCMAKE_PREFIX_PATH=<Cytoryta 패키지>;<Axiontela 패키지>"
#   LOCKFILE 모드:     cmake -S tests/consumer -B <build> -DCYTORYTA_CONSUMER_MODE=LOCKFILE
#                          -DCYTORYTA_DEPENDENCY_SCRIPT=<.../CytorytaDependency.cmake> -DCYTORYTA_CONSUMER_LOCKFILE=<lock.json>
# tools/test_consumer.cmake 가 두 모드를 모두 돌린다.
cmake_minimum_required(VERSION 3.28)
project(CytorytaConsumer LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CYTORYTA_CONSUMER_MODE "FIND_PACKAGE" CACHE STRING "FIND_PACKAGE | LOCKFILE")
set(CYTORYTA_CONSUMER_VERSION "0.2" CACHE STRING "Expected Cytoryta version for find_package")
if(CYTORYTA_CONSUMER_MODE STREQUAL "LOCKFILE")
    include("${CYTORYTA_DEPENDENCY_SCRIPT}")
    cytoryta_dependency(MODE PACKAGE LOCKFILE "${CYTORYTA_CONSUMER_LOCKFILE}" COMPONENTS World Command Simulation)
else()
    find_package(Cytoryta ${CYTORYTA_CONSUMER_VERSION} CONFIG REQUIRED COMPONENTS World Command Simulation)
endif()

# 필요한 모듈만: World + Command (Base · Entity · Component · Storage · Query 와 Axiontela 는 자동으로 따라온다)
add_executable(consumer_world world_only.cpp)
target_link_libraries(consumer_world PRIVATE Cytoryta::World Cytoryta::Command)
if(MSVC)
    target_compile_options(consumer_world PRIVATE /utf-8)
endif()

# 전체
add_executable(consumer_core core.cpp)
target_link_libraries(consumer_core PRIVATE Cytoryta::Core)
if(MSVC)
    target_compile_options(consumer_core PRIVATE /utf-8)
endif()

enable_testing()
add_test(NAME consumer_world COMMAND consumer_world)
add_test(NAME consumer_core COMMAND consumer_core)
