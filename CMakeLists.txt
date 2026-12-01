# Copyright © 2021 CCP ehf.

cmake_minimum_required(VERSION 3.16)

cmake_policy(SET CMP0111 NEW)

if(BUILD_FOR_PYTHON_2)

    set(BUILD_DX11 ON)
    set(BUILD_DX12 ON)
    set(BUILD_METAL ON)
    set(BUILD_SHADER_COMPILER ON)
    set(INSTALL_TO_MONOLITH ON)
    set(BUILD_TESTING OFF)

else()
    # Feature options
    option(BUILD_SHADER_COMPILER "Build shader compiler." OFF)
    if(WIN32)
        option(BUILD_DX11 "Build dx11." OFF)
        option(BUILD_DX12 "Build dx12." OFF)
        # vulkan-headers and vulkan-memory-allocator are core, non-feature
        # dependencies in vcpkg.json, so the backend's own compile surface widens the
        # closure by nothing. The "vulkan" manifest feature carries exactly two ports:
        #
        #   directx-dxc   -- the TrinityALTest_vulkan shader step needs it to emit
        #                    SPIR-V (fxc cannot), and it is otherwise gated behind
        #                    dx11/dx12/shader-compiler, all OFF here.
        #   vulkan-loader -- the import library for the vk* entry points. The headers
        #                    ship no library, which nothing noticed while Phase 1 built
        #                    the backend as a static archive and linked no executable
        #                    against it (85 unresolved vk* symbols; see
        #                    docs/spikes/M4-phase2a-test-harness.md §4a).
        #
        # Both are public ports from the vendored default microsoft/vcpkg registry, so
        # this preserves the property that the Vulkan configuration is the one Windows
        # configuration that builds outside the CCP network -- which is the argument to
        # re-check against this list, not against this comment, before adding a third.
        option(BUILD_VULKAN "Build Vulkan." OFF)
    elseif(ANDROID)
        # The same backend as the Windows Vulkan configuration, minus the two
        # Windows-only feature ports (see vcpkg.json's vulkan feature comment).
        option(BUILD_VULKAN "Build Vulkan." OFF)
    elseif(APPLE)
        option(BUILD_METAL "Build Metal." OFF)
    endif()

    # BUILD_TESTING has to exist as a cache variable here, before project(),
    # because the manifest feature carrying the test suite's host tool is chosen
    # in this block. trinityal/CMakeLists.txt declares the same option again
    # after project(); option() is a no-op once the cache entry exists, so this
    # is the declaration and that one reads it back. Nothing in the tree calls
    # include(CTest), so there is no CTest-owned BUILD_TESTING to collide with --
    # the bare enable_testing() below is the whole of CTest here.
    option(BUILD_TESTING "Build the test suites." ON)

    if (BUILD_DX11)
        list(APPEND VCPKG_MANIFEST_FEATURES "dx11")
    endif()

    if (BUILD_DX12)
        list(APPEND VCPKG_MANIFEST_FEATURES "dx12")
    endif()

    if (BUILD_METAL)
        list(APPEND VCPKG_MANIFEST_FEATURES "metal")
    endif()

    if (BUILD_VULKAN)
        list(APPEND VCPKG_MANIFEST_FEATURES "vulkan")
    endif()

    # The test suite's dxc is its own feature, so the engine library's closure
    # holds no host tool at all -- which is what lets the Android engine
    # configure resolve on macOS, where directx-dxc has no upstream port and a
    # platform expression cannot say "the host is not osx". See vcpkg.json's
    # vulkan feature comment.
    if (BUILD_VULKAN AND BUILD_TESTING)
        list(APPEND VCPKG_MANIFEST_FEATURES "vulkan-tests")
    endif()

    if (BUILD_SHADER_COMPILER)
        list(APPEND VCPKG_MANIFEST_FEATURES "shader-compiler")
    endif()

    set(WITH_GRANNY_DEFAULT_FLAG OFF)

    option(WITH_GRANNY "Compile with Granny for .gr2 file support" ${WITH_GRANNY_DEFAULT_FLAG})

    if (WITH_GRANNY)
        list(APPEND VCPKG_MANIFEST_FEATURES "with-granny")
    endif()

endif()

project(carbon-trinity VERSION 1.0.0)

# Diagnostics for the mobile prototypes (trinityal/include/CarbonDiagnosticsAL.h): off unless
# asked for, with -DCARBON_DIAGNOSTICS=ON or CARBON_DIAGNOSTICS=1 in the environment of the
# configure (carbon-trinity-mobile configures with `cmake --preset --fresh`). Nothing of it is
# compiled in when off.
if(DEFINED ENV{CARBON_DIAGNOSTICS} AND "$ENV{CARBON_DIAGNOSTICS}")
    set(_carbon_diagnostics_default ON)
else()
    set(_carbon_diagnostics_default OFF)
endif()
option(CARBON_DIAGNOSTICS "Compile the prototype diagnostics" ${_carbon_diagnostics_default})
add_compile_definitions(CARBON_DIAGNOSTICS=$<BOOL:${CARBON_DIAGNOSTICS}>)

if(PROJECT_IS_TOP_LEVEL)
    option(BUILD_TESTING "Build tests. Enabled by default." ON)
endif()

if(BUILD_TESTING)
    enable_testing()
endif()

if (BUILD_FOR_PYTHON_2)
    if(NOT DEFINED ENV{CCP_EVE_PERFORCE_BRANCH_PATH})
        message(FATAL_ERROR "Missing required environment variable CCP_EVE_PERFORCE_BRANCH_PATH")
    elseif(NOT IS_ABSOLUTE $ENV{CCP_EVE_PERFORCE_BRANCH_PATH})
        message(FATAL_ERROR "CCP_EVE_PERFORCE_BRANCH_PATH needs to be an absolute path")
    elseif(NOT EXISTS $ENV{CCP_EVE_PERFORCE_BRANCH_PATH})
        message(FATAL_ERROR "CCP_EVE_PERFORCE_BRANCH_PATH is pointing at a non-existing location $ENV{CCP_EVE_PERFORCE_BRANCH_PATH}")
    elseif(NOT IS_DIRECTORY $ENV{CCP_EVE_PERFORCE_BRANCH_PATH})
        message(FATAL_ERROR "CCP_EVE_PERFORCE_BRANCH_PATH needs to be a directory")
    else()
        message(STATUS "Using CCP_EVE_PERFORCE_BRANCH_PATH located at $ENV{CCP_EVE_PERFORCE_BRANCH_PATH}")
    endif()

    file(TO_CMAKE_PATH "$ENV{CCP_EVE_PERFORCE_BRANCH_PATH}" BRANCH_ROOT_DIR)
    list(INSERT CMAKE_MODULE_PATH 0 ${BRANCH_ROOT_DIR}/cmake)
    include(CcpGlobalSettings)
    include(CcpPackageConfigHelpers)
else()
    include(cmake/CcpTargetConfigurations.cmake)
    include(cmake/CcpDocsGenerator.cmake)
    include(cmake/CcpPackageConfigHelpers.cmake)
    include(cmake/CcpBuildConfigurations.cmake)
endif()

function(ccp_enable_vs_analizers target)
    set_target_properties(${target} PROPERTIES
        VS_GLOBAL_RunCodeAnalysis false
        VS_GLOBAL_EnableMicrosoftCodeAnalysis false
        VS_GLOBAL_EnableClangTidyCodeAnalysis true
    )
endfunction()

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

if(BUILD_FOR_PYTHON_2)
    set(CMAKE_COMPILE_WARNING_AS_ERROR ON) 
endif ()

if (BUILD_SHADER_COMPILER OR BUILD_FOR_PYTHON_2)
    add_subdirectory(shadercompiler)
endif ()

add_subdirectory(trinityal)
add_subdirectory(trinity)
add_subdirectory(shaders)

if(CMAKE_PROJECT_NAME STREQUAL carbon-trinity AND NOT BUILD_FOR_PYTHON_2)
    # Determine if/when to generate/build documentation. The rules are as follows:
    # - If running locally - Build documentation is OFF by default
    # - If running on a build agent (TeamCity) - Build documentation is ON by default
    # - If -DBUILD_DOCUMENTATION=ON/OFF flag is explicitly set, use it.
    set(BUILD_DOCUMENTATION_DEFAULT_FLAG OFF)
    if(DEFINED ENV{TEAMCITY_VERSION})
        set(BUILD_DOCUMENTATION_DEFAULT_FLAG ON)
    endif()
    message(STATUS "Document generation settings: default=${BUILD_DOCUMENTATION_DEFAULT_FLAG}, option BUILD_DOCUMENTATION=${BUILD_DOCUMENTATION}")
    option(BUILD_DOCUMENTATION "Build Documentation" ${BUILD_DOCUMENTATION_DEFAULT_FLAG})

    if(BUILD_DOCUMENTATION)
        set(SPHINX_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/doc/source)
        set(SPHINX_BUILD ${CMAKE_CURRENT_BINARY_DIR}/doc/build)

        find_package(Python3 COMPONENTS Interpreter REQUIRED)

        file(GLOB_RECURSE TRINITY_DOCS_SOURCE_FILES CONFIGURE_DEPENDS
            ${CMAKE_CURRENT_SOURCE_DIR}/trinity/Eve/SpaceObject/*.h
            ${CMAKE_CURRENT_SOURCE_DIR}/trinity/Eve/SpaceObject/*.cpp)

        create_carbon_docs_sphinx_target(
                PYTHON_EXE ${Python3_EXECUTABLE}
                VENV_NAME docs_generation_venv
                PYTHONPATH_ENV $ENV{PYTHONPATH}
                SPHINX_SOURCE ${SPHINX_SOURCE}
                SPHINX_BUILD ${SPHINX_BUILD}
                DOXYGEN_SRC_FILES ${TRINITY_DOCS_SOURCE_FILES}
                SPHINX_TARGET_NAME Sphinx
                DOXYGEN_TARGET_NAME Doxygen
                INSTALL_DESTINATION documentation/trinity
        )
    endif()
endif()

