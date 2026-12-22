# Settings shared by Ilm's own programs - not the library itself.

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)

include(CheckIPOSupported)
check_ipo_supported(RESULT ilm_ipo_supported)

add_library(ilm_dev_options INTERFACE)

target_compile_definitions(
    ilm_dev_options
    INTERFACE
        $<$<PLATFORM_ID:Windows>:_PLATFORM_WINDOWS>
        $<$<PLATFORM_ID:Linux>:_PLATFORM_LINUX>
        $<$<PLATFORM_ID:Darwin>:_PLATFORM_OSX>
        # _DEBUG is auto-defined by MSVC
        $<$<AND:$<CONFIG:Debug>,$<NOT:$<BOOL:${MSVC}>>>:_DEBUG>
        $<$<CONFIG:Release>:NDEBUG>
)

target_compile_options(
    ilm_dev_options
    INTERFACE
        $<$<CXX_COMPILER_ID:MSVC>:/MP>
        $<$<AND:$<CONFIG:Release>,$<CXX_COMPILER_ID:MSVC>>:/GS->
        $<$<AND:$<CONFIG:Release>,$<CXX_COMPILER_ID:GNU,Clang,AppleClang>>:-fno-stack-protector>
)

# ilm_add_program(<name> <sources>...)
function(ilm_add_program name)
    add_executable(${name} ${ARGN})
    target_link_libraries(
        ${name}
        PRIVATE
            ilm::ilm
            ilm_dev_options
    )
    set_target_properties(
        ${name}
        PROPERTIES
            VS_DEBUGGER_WORKING_DIRECTORY
            $<TARGET_FILE_DIR:${name}>
    )

    if(ILM_ENABLE_MODULE)
        target_link_libraries(
            ${name}
            PRIVATE
                ilm::module
        )
    endif()

    if(ilm_ipo_supported)
        set_target_properties(
            ${name}
            PROPERTIES
                INTERPROCEDURAL_OPTIMIZATION_RELEASE
                ON
        )
    endif()
endfunction()
