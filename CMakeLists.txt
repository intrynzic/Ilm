cmake_minimum_required(VERSION 3.28...4.5)

set(
    CMAKE_CONFIGURATION_TYPES
    "Debug;Release"
    CACHE STRING "Available build configurations"
    FORCE
)

project(
    Ilm
    VERSION 0.0.1
    SPDX_LICENSE "Apache 2.0, Copyright 2026 Intrynzic Software"
    DESCRIPTION "Intrynzic Lifetime Manager"
    HOMEPAGE_URL "https://github.com/intrynzic/ilm"
    LANGUAGES CXX
)

# Developer targets, default ON only when Ilm is being built.
# Consumers call add_subdirectory()/FetchContent to get just the library.
option(ILM_BUILD_EXAMPLES   "Build the examples"      ${PROJECT_IS_TOP_LEVEL})
option(ILM_BUILD_TESTS      "Build the test programs" ${PROJECT_IS_TOP_LEVEL})
option(ILM_BUILD_BENCHMARKS "Build the benchmarks"    ${PROJECT_IS_TOP_LEVEL})
option(ILM_INSTALL          "Generate install rules"  ${PROJECT_IS_TOP_LEVEL})
option(ILM_ENABLE_MODULE    "Build the 'ilm' C++ module (CMake 4.5+)" OFF)

# Core library source
add_subdirectory(Ilm)

if(ILM_BUILD_EXAMPLES OR ILM_BUILD_TESTS OR ILM_BUILD_BENCHMARKS)
    include(CMake/IlmDevOptions.cmake)
    enable_testing()
endif()

if(ILM_BUILD_EXAMPLES)
    add_subdirectory(Examples)
endif()
if(ILM_BUILD_TESTS)
    add_subdirectory(Tests)
endif()
if(ILM_BUILD_BENCHMARKS)
    add_subdirectory(Benchmarks)
endif()

# Register these files with our IDE (required to correctly apply their configurations by Visual Studio).
if(PROJECT_IS_TOP_LEVEL)
    add_custom_target(
        SolutionItems SOURCES
        .clang-format
        .clang-tidy
        .editorconfig
        CMakeLists.txt
        CMakePresets.json
    )
endif()
