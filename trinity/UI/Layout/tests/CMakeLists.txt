# Copyright © 2026 CCP ehf.

find_package(GTest CONFIG QUIET)
if(NOT TARGET GTest::gtest AND ANDROID)
    # The NDK carries the sources, which saves an Android build of GTest.
    set(_NDK_GTEST ${CMAKE_ANDROID_NDK}/sources/third_party/googletest)
    if(NOT EXISTS ${_NDK_GTEST}/src/gtest-all.cc)
        message(FATAL_ERROR "No GTest: add a prefix that has it to CMAKE_PREFIX_PATH")
    endif()
    add_library(UiLayoutGTest STATIC ${_NDK_GTEST}/src/gtest-all.cc)
    target_include_directories(UiLayoutGTest SYSTEM PUBLIC ${_NDK_GTEST}/include PRIVATE ${_NDK_GTEST})
    target_compile_features(UiLayoutGTest PUBLIC cxx_std_17)
    add_library(GTest::gtest ALIAS UiLayoutGTest)
elseif(NOT TARGET GTest::gtest)
    find_package(GTest CONFIG REQUIRED)
endif()

add_executable(TrinityUiLayoutTest
    ArrangeTest.cpp
    AutoSizeTest.cpp
    Main.cpp
    PartialLayoutTest.cpp
    ScreenTest.cpp
    TestTree.cpp
    TestTree.h
    TextTest.cpp
)
target_link_libraries(TrinityUiLayoutTest PRIVATE TrinityUiLayout GTest::gtest)
set_target_properties(TrinityUiLayoutTest PROPERTIES
    CXX_EXTENSIONS OFF
    COMPILE_WARNING_AS_ERROR ON
    FOLDER "Tests"
)

if(WIN32)
    get_target_property(_GTEST_TYPE GTest::gtest TYPE)
    if(_GTEST_TYPE STREQUAL "SHARED_LIBRARY")
        add_custom_command(
            TARGET TrinityUiLayoutTest POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:TrinityUiLayoutTest> $<TARGET_FILE_DIR:TrinityUiLayoutTest>
            COMMAND_EXPAND_LISTS
        )
    endif()
endif()

# A cross build has nothing to run here. On Android, push the executable to the device and run it.
if(NOT CMAKE_CROSSCOMPILING)
    include(GoogleTest)
    gtest_discover_tests(TrinityUiLayoutTest DISCOVERY_MODE PRE_TEST TEST_PREFIX TrinityUiLayout.)

    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME TrinityUiIncludes
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/../../check_ui_includes.py)
        add_test(NAME TrinityUiIncludesSelfTest
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/test_check_ui_includes.py)
    endif()
endif()
