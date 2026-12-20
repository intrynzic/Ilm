# GoogleTest
include(FetchContent)

FetchContent_Declare(
    googletest
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Vendor/googletest"
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)
set_target_properties(
    gtest
    gtest_main
    gmock
    gmock_main
    PROPERTIES
        FOLDER "Vendor"
)

# Options
option(ILM_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(ILM_ENABLE_COMPILE_FAIL_TESTS "Run negative compilation tests" ON)
option(ILM_ENABLE_BUILD_MODULE_TEST "Run the C++23 module build test" ${ILM_ENABLE_MODULE})

# Unit testing executable
ilm_add_program(
    IlmUnitTests
    Unit/TestSupport.hpp
    Unit/main.cpp
    Unit/CompileTimeTests.cpp
    Unit/ScopeTests.cpp
    Unit/RefTests.cpp
    Unit/WeakRefTests.cpp
    Unit/CastUtilityTests.cpp
)
target_include_directories(
    IlmUnitTests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(
    IlmUnitTests
    PRIVATE
        GTest::gtest
)
set_target_properties(
    IlmUnitTests
    PROPERTIES
        FOLDER "Tests"
)

# Compiler warnings
if(MSVC)
    target_compile_options(
        IlmUnitTests
        PRIVATE
            /W4
            /permissive-
    )
else()
    target_compile_options(
        IlmUnitTests
        PRIVATE
            -Wall
            -Wextra
            -Wpedantic
    )
endif()

# Sanitizers
if(ILM_ENABLE_SANITIZERS)
    if(MSVC)
        message(FATAL_ERROR "ILM_ENABLE_SANITIZERS currently supports GCC and Clang only.")
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(
            IlmUnitTests
            PRIVATE
                -fsanitize=address,undefined
                -fno-omit-frame-pointer
        )
        target_link_options(
            IlmUnitTests
            PRIVATE
                -fsanitize=address,undefined
        )
    else()
        message(FATAL_ERROR "Unsupported compiler for ILM_ENABLE_SANITIZERS.")
    endif()
endif()

# Unit tests
add_test(
    NAME Ilm.UnitTests
    COMMAND IlmUnitTests
)

# Negative compilation tests - doesn't work with msvc!
if(ILM_ENABLE_COMPILE_FAIL_TESTS AND NOT MSVC)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)

    # Python runner
    add_test(
        NAME Ilm.CompileFailTests
        COMMAND "${CMAKE_COMMAND}" -E env
            "CXX=${CMAKE_CXX_COMPILER}"
            "ILM_CXX_STANDARD=c++23"    # Required by the python runner
            "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/compile_fail_tests.py"
    )
endif()

# Build module test
if(ILM_ENABLE_BUILD_MODULE_TEST)
    ilm_add_program(IlmBuildModuleTest BuildModule/main.cpp)
    target_include_directories(
        IlmBuildModuleTest
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
    )
    target_link_libraries(
        IlmBuildModuleTest
        PRIVATE
            ilm::module
    )
    set_target_properties(
        IlmBuildModuleTest
        PROPERTIES
            FOLDER "Tests"
    )
    add_test(
        NAME Ilm.BuildModuleTest
        COMMAND IlmBuildModuleTest
    )
endif()

# Guard against stale cache variables
if(ILM_ENABLE_BUILD_MODULE_TEST AND NOT TARGET ilm::module)
    message(FATAL_ERROR "ILM_ENABLE_BUILD_MODULE_TEST requires ILM_ENABLE_MODULE=ON")
endif()
