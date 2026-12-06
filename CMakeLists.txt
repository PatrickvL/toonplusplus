cmake_minimum_required(VERSION 3.14)

# The version follows the TOON specification: MAJOR.MINOR is the spec version
# this library targets, PATCH counts library releases for that spec version.
project(toonplusplus VERSION 4.4.0 LANGUAGES CXX)

include(GNUInstallDirs)

# Header-only library interface target
add_library(toonplusplus INTERFACE)
add_library(toonplusplus::toonplusplus ALIAS toonplusplus)

target_include_directories(toonplusplus INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/toonplusplus>
)

target_compile_features(toonplusplus INTERFACE cxx_std_17)

# Examples and tests default to ON only when this is the top-level project
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(TOONPLUSPLUS_IS_TOP_LEVEL ON)
else()
    set(TOONPLUSPLUS_IS_TOP_LEVEL OFF)
endif()

option(TOONPLUSPLUS_BUILD_EXAMPLES "Build TOON++ examples" OFF)
option(TOONPLUSPLUS_BUILD_TESTS "Build TOON++ tests" ${TOONPLUSPLUS_IS_TOP_LEVEL})

if(TOONPLUSPLUS_BUILD_EXAMPLES)
    add_executable(toon_example toon_example.cpp)
    target_link_libraries(toon_example PRIVATE toonplusplus)
endif()

if(TOONPLUSPLUS_BUILD_TESTS)
    enable_testing()
    add_executable(toon_tests tests/toon_tests.cpp)
    target_link_libraries(toon_tests PRIVATE toonplusplus)
    if(MSVC)
        target_compile_options(toon_tests PRIVATE /W4 /utf-8)
    else()
        target_compile_options(toon_tests PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
    endif()
    add_test(NAME toon_tests
        COMMAND toon_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures ${CMAKE_CURRENT_SOURCE_DIR}/example.toon)
endif()

# Installation
install(FILES toon_parser.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/toonplusplus
)

install(FILES example.toon README.md LICENSE
    DESTINATION ${CMAKE_INSTALL_DOCDIR}
)

install(TARGETS toonplusplus
    EXPORT toonplusplusTargets
)

install(EXPORT toonplusplusTargets
    FILE toonplusplusTargets.cmake
    NAMESPACE toonplusplus::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/toonplusplus
)

# Package configuration
include(CMakePackageConfigHelpers)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/toonplusplusConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/toonplusplusConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/toonplusplus
)

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/toonplusplusConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
    ARCH_INDEPENDENT
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/toonplusplusConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/toonplusplusConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/toonplusplus
)
