# 설치 · export. 빌드 트리와 설치 트리가 같은 타깃 이름 (Cytoryta::<Module>, Cytoryta::Core) 을 쓴다.

set(CYTORYTA_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/Cytoryta")

get_property(_cytoryta_targets GLOBAL PROPERTY CYTORYTA_BUILT_TARGETS)
install(TARGETS ${_cytoryta_targets} CytorytaCore
    EXPORT CytorytaTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Development
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Development
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development
    INCLUDES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")

foreach(_module IN LISTS CYTORYTA_ENABLED_MODULES)
    cytoryta_module_dir(${_module} _dir)
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/cytoryta/${_dir}"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/cytoryta" COMPONENT Development
        FILES_MATCHING PATTERN "*.hpp")
endforeach()
install(FILES "${CYTORYTA_GENERATED_INCLUDE_DIR}/cytoryta/base/Version.hpp"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/cytoryta/base" COMPONENT Development)

if(MSVC)
    install(DIRECTORY "${PROJECT_BINARY_DIR}/pdb/$<CONFIG>/"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Symbols
        FILES_MATCHING PATTERN "*.pdb")
endif()

install(EXPORT CytorytaTargets
    NAMESPACE Cytoryta::
    DESTINATION "${CYTORYTA_CMAKE_INSTALL_DIR}"
    COMPONENT Development)

set(CYTORYTA_INSTALLED_MODULES ${CYTORYTA_ENABLED_MODULES})
list(JOIN CYTORYTA_AXIONTELA_COMPONENTS " " CYTORYTA_AXIONTELA_COMPONENTS_STR)
configure_package_config_file(cmake/CytorytaConfig.cmake.in
    "${PROJECT_BINARY_DIR}/CytorytaConfig.cmake"
    INSTALL_DESTINATION "${CYTORYTA_CMAKE_INSTALL_DIR}")
# 0.x: MINOR 가 같아야 호환
write_basic_package_version_file("${PROJECT_BINARY_DIR}/CytorytaConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMinorVersion)
install(FILES
    "${PROJECT_BINARY_DIR}/CytorytaConfig.cmake"
    "${PROJECT_BINARY_DIR}/CytorytaConfigVersion.cmake"
    DESTINATION "${CYTORYTA_CMAKE_INSTALL_DIR}"
    COMPONENT Development)

install(FILES LICENSE THIRD_PARTY_NOTICES.md DESTINATION "." COMPONENT Development)
install(FILES docs/API.md docs/QUICKSTART.md docs/DETERMINISM.md docs/THREADING.md DESTINATION "docs" COMPONENT Development)
# 소비자가 PACKAGE 모드로 Cytoryta (+ Axiontela) 를 받는 도구
install(FILES packaging/consumer/CytorytaDependency.cmake cmake/AxiontelaDependency.cmake cytoryta.lock.json
    DESTINATION "${CYTORYTA_CMAKE_INSTALL_DIR}/consumer" COMPONENT Development)

include(cmake/CytorytaPlatformId.cmake)
cytoryta_platform_id(_cytoryta_platform)
string(REGEX MATCH "^[a-z]+" _cytoryta_os "${_cytoryta_platform}")
string(REGEX REPLACE "^[a-z]+-([a-z0-9_]+)-.*$" "\\1" _cytoryta_arch "${_cytoryta_platform}")
if(MSVC)
    set(_cytoryta_is_msvc 1)
else()
    set(_cytoryta_is_msvc "")
endif()
file(WRITE "${PROJECT_BINARY_DIR}/CMakeFiles/cytoryta-package-info.txt"
"VERSION=${PROJECT_VERSION}
PLATFORM=${_cytoryta_platform}
OS=${_cytoryta_os}
ARCH=${_cytoryta_arch}
COMPILER_ID=${CMAKE_CXX_COMPILER_ID}
COMPILER_VERSION=${CMAKE_CXX_COMPILER_VERSION}
ABI_TAG=${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
GIT_COMMIT=${CYTORYTA_GIT_COMMIT}
MODULES=${CYTORYTA_ENABLED_MODULES}
MSVC=${_cytoryta_is_msvc}
AXIONTELA_VERSION=${CYTORYTA_AXIONTELA_VERSION}
AXIONTELA_MODE=${CYTORYTA_AXIONTELA_MODE}
AXIONTELA_COMPONENTS=${CYTORYTA_AXIONTELA_COMPONENTS}
")
