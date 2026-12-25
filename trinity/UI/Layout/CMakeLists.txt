# Copyright © 2026 CCP ehf.

# The UI layout library. It uses the C++ standard library and nothing else: no include path of blue,
# Python or the rest of trinity may be added to this target.
#
# It is part of the trinity build, and it also configures by itself. GTest is the only thing the
# tests need, so any prefix that has it will do, for example the vcpkg tree of a trinity build:
#
#   cmake -S trinity/UI/Layout -B .cmake-build-ui-layout -DCMAKE_BUILD_TYPE=Release
#         -DCMAKE_PREFIX_PATH=<trinity build>/vcpkg_installed/<triplet>
#   cmake --build .cmake-build-ui-layout
#   ctest --test-dir .cmake-build-ui-layout --output-on-failure

cmake_minimum_required(VERSION 3.16)

project(trinity-ui-layout LANGUAGES CXX)

if(PROJECT_IS_TOP_LEVEL)
    option(BUILD_TESTING "Build tests. Enabled by default." ON)
    if(BUILD_TESTING)
        enable_testing()
    endif()
    set_property(GLOBAL PROPERTY USE_FOLDERS ON)

    # The warning level that the toolchain files set in the trinity build.
    if(MSVC)
        add_compile_options(/W3 /permissive-)
    else()
        add_compile_options(-Wall)
    endif()
endif()

add_library(TrinityUiLayout STATIC
    Tr2UiLayout.cpp
    Tr2UiLayout.h
    Tr2UiText.cpp
    Tr2UiText.h
)
target_include_directories(TrinityUiLayout PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(TrinityUiLayout PUBLIC cxx_std_17)
set_target_properties(TrinityUiLayout PROPERTIES
    CXX_EXTENSIONS OFF
    COMPILE_WARNING_AS_ERROR ON
    POSITION_INDEPENDENT_CODE ON
)

# An iOS test would have to be an app; the other platforms run the same code.
if(BUILD_TESTING AND NOT IOS)
    add_subdirectory(tests)
endif()
