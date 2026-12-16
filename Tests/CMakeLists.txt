# GoogleTest
include(FetchContent)

FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.16.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# Options
option(ILM_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(ILM_ENABLE_COMPILE_FAIL_TESTS "Run negative compilation tests" ON)

# Unit testing executable
ilm_add_program(
    ilm_unit_tests
    Unit/main.cpp
    Unit/CompileTimeTests.cpp
    Unit/ScopeTests.cpp
    Unit/RefTests.cpp
    Unit/WeakRefTests.cpp
    Unit/CastUtilityTests.cpp
)
target_include_directories(
    ilm_unit_tests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(
    ilm_unit_tests
    PRIVATE
        GTest::gtest
)

# Compiler warnings
if(MSVC)
    target_compile_options(
        ilm_unit_tests
        PRIVATE
            /W4
            /permissive-
    )
else()
    target_compile_options(
        ilm_unit_tests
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
            ilm_unit_tests
            PRIVATE
                -fsanitize=address,undefined
                -fno-omit-frame-pointer
        )
        target_link_options(
            ilm_unit_tests
            PRIVATE
                -fsanitize=address,undefined
        )
    else()
        message(FATAL_ERROR "Unsupported compiler for ILM_ENABLE_SANITIZERS.")
    endif()
endif()

# Unit tests
add_test(
    NAME Ilm.Unit
    COMMAND ilm_unit_tests
)

# Negative compilation tests
if(ILM_ENABLE_COMPILE_FAIL_TESTS AND NOT MSVC)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)

    # Python runner
    add_test(
        NAME Ilm.CompileFail
        COMMAND "${CMAKE_COMMAND}" -E env
            "CXX=${CMAKE_CXX_COMPILER}"
            "ILM_CXX_STANDARD=c++23"    # Required by the python runner
            "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/compile_fail_tests.py"
    )
endif()
