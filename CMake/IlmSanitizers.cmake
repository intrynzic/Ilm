# Sanitizer flags for every target defined after this file is included
# (GoogleTest too).
#
# ILM_SANITIZER is empty or one of:
#   - address;undefined (includes LeakSanitizer on Linux)
#   - thread
set(ILM_SANITIZER "" CACHE STRING "Sanitizers to build the tests with")
set_property(
    CACHE ILM_SANITIZER
    PROPERTY
        STRINGS
        ""
        "address;undefined"
        "thread"
        "address"
)

if(NOT ILM_SANITIZER)
    return()
endif()

if(MSVC)
    if(NOT ILM_SANITIZER STREQUAL "address")
        message(FATAL_ERROR "MSVC only supports ILM_SANITIZER=address, got '${ILM_SANITIZER}'!")
    endif()

    # /RTC and incremental-linking are incompatible with ASan.
    string(REGEX REPLACE "/RTC[1csu]+" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
    add_compile_options(
        /fsanitize=address
        /Zi
    )
    add_link_options(
        /INCREMENTAL:NO
        /DEBUG
    )
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    if(NOT ILM_SANITIZER MATCHES "^(address;undefined|thread)$")
        message(
            FATAL_ERROR
                "ILM_SANITIZER must be 'address;undefined' or 'thread', got '${ILM_SANITIZER}'!"
        )
    endif()
    list(JOIN ILM_SANITIZER "," _ilm_sanitizers)
    set(_ilm_flags -fsanitize=${_ilm_sanitizers})
    add_compile_options(
        ${_ilm_flags}
        -fno-sanitize-recover=all
        -fno-omit-frame-pointer
        -g
    )
    add_link_options(
        ${_ilm_flags}
    )
else()
    message(FATAL_ERROR "ILM_SANITIZER is not supported with ${CMAKE_CXX_COMPILER_ID}!")
endif()
