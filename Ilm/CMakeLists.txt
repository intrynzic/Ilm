# ILM Header-only target: to be linked-to by consumers.
add_library(ilm INTERFACE)
add_library(ilm::ilm ALIAS ilm)

target_compile_features(
    ilm
    INTERFACE
        cxx_std_23
)
target_sources(
    ilm
    INTERFACE
        FILE_SET HEADERS
        BASE_DIRS src/include
        FILES src/include/Ilm/Ilm.hpp
)

# Optional 'import ilm;' target. A module has to be compiled, so it cannot be INTERFACE.
if(ILM_ENABLE_MODULE)
    if(CMAKE_VERSION VERSION_LESS 4.5)
        message(FATAL_ERROR "ILM_ENABLE_MODULE needs CMake 4.5+ (for 'import std')!")
    endif()

    add_library(IlmModule STATIC)
    add_library(ilm::module ALIAS IlmModule)

    target_compile_features(
        IlmModule
        PUBLIC
            cxx_std_23
    )
    target_include_directories(
        IlmModule
        PRIVATE
            src/include
    )
    target_sources(
        IlmModule
        PUBLIC
            FILE_SET CXX_MODULES
            BASE_DIRS src/include
            FILES src/include/Ilm.ixx
    )
endif()

if(ILM_INSTALL)
    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)
    set(ilm_cmake_dir ${CMAKE_INSTALL_DATADIR}/cmake/Ilm)

    install(
        TARGETS ilm
        EXPORT IlmTargets
        FILE_SET HEADERS
    )
    install(
        EXPORT IlmTargets
        NAMESPACE ilm::
        FILE IlmConfig.cmake
        DESTINATION ${ilm_cmake_dir}
    )
    write_basic_package_version_file(
        ${CMAKE_CURRENT_BINARY_DIR}/IlmConfigVersion.cmake
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMinorVersion
        ARCH_INDEPENDENT
    )
    install(
        FILES ${CMAKE_CURRENT_BINARY_DIR}/IlmConfigVersion.cmake
        DESTINATION ${ilm_cmake_dir}
    )
endif()
