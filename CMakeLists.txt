cmake_minimum_required(VERSION 3.14)
project(toonplusplus VERSION 3.0.0 LANGUAGES CXX)

# Header-only library interface target
add_library(toonplusplus INTERFACE)
add_library(toonplusplus::toonplusplus ALIAS toonplusplus)

target_include_directories(toonplusplus INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:include>
)

target_compile_features(toonplusplus INTERFACE cxx_std_17)

# Optional: Build example
option(TOONPLUSPLUS_BUILD_EXAMPLES "Build TOON++ examples" OFF)

if(TOONPLUSPLUS_BUILD_EXAMPLES)
    add_executable(toon_example toon_example.cpp)
    target_link_libraries(toon_example PRIVATE toonplusplus)
    set_target_properties(toon_example PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
    )
endif()

# Installation
include(GNUInstallDirs)

install(FILES toon_parser.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/toonplusplus
)

install(FILES example.toon README.md LICENSE
    DESTINATION ${CMAKE_INSTALL_DOCDIR}
)

install(TARGETS toonplusplus
    EXPORT toonplusplusTargets
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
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
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/toonplusplusConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/toonplusplusConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/toonplusplus
)
