# Copyright © 2023 CCP ehf.

project(TrinityALTest VERSION 1.0.0)

set(_SOURCES 
    ALResultTest.cpp
    Astc6x6TwoTone.h
    BitmapDimensions.cpp
    BcDecompressTest.cpp
    Buffer.cpp
    Compute.cpp
    ConstantBuffer.cpp
    ConstantBufferRename.cpp
    # Vulkan-only body, as ResourceArray.cpp has.
    ConstantCells.h
    DepthStencil.cpp
    DrawOffsets.cpp
    Dxt1Image.h
    Dxt3Image.h
    Dxt5Image.h
    Dxt5Volume.h
    FakeGoogleTest.h
    Fence.cpp
    # Vulkan-only body, as ResourceArray.cpp has.
    FrameConstantsVulkan.cpp
    GPUTimer.cpp
    Ktx2AstcRoundTrip.cpp
    OcclusionQuery.cpp
    PipelineCache.cpp
    Raytracing.cpp
    RenderContext.cpp
    RenderContextCreation.cpp
    RenderTarget.cpp
    RenderTargetSwitch.cpp
    # Vulkan-only body (item 12): the same _SOURCES list, an #if around the whole file.
    ResourceArray.cpp
    RenderWindow.h
    RenderWindow_Stub.cpp
    RenderWindow_Win32.cpp
    RenderWindow_Macos.mm
    RenderWindow_iOS.mm
    Rendering.cpp
    SamplerState.cpp
    Shader.cpp
    # Vulkan-only in its entirety (guarded by TRINITY_PLATFORM == TRINITY_VULKAN), but
    # listed here because every backend target compiles this one _SOURCES list. It
    # asserts the descriptor set/binding ABI by walking the shipped SPIR-V modules; no
    # GPU and no device involved.
    ShaderBindingABI.cpp
    StdAfx.h
    StdAfx.cpp
    SwapChain.cpp
    SwapChainResizing.cpp
    Texture.cpp
    # Vulkan-only in its entirety, the same way ShaderBindingABI.cpp is. Asserts the texel
    # extent rule that VkBufferImageCopy imposes on block-compressed mips; no GPU involved.
    TextureCopyExtentVulkan.cpp
    TextureSubresource.cpp
    TrinityALTest.cpp
    VertexBufferRename.cpp
    VertexDefinition.cpp
    VertexLayout.cpp
    VideoAdapterInfo.cpp
    WithRenderContextFixture.h
    WithRenderContextFixture.cpp
    WithValidRenderContextFixture.h
    WithValidRenderContextFixture.cpp
    WithWindowFixture.h
    WithWindowFixture_Stub.cpp
    WithWindowFixture_Win32.cpp
    WithWindowFixture_Macos.mm
    WithWindowFixture_iOS.mm
    XrgbVolume.h
)

set(_SHADERS_DX11
    Shaders.DX11/AddConstantToBuffer.csh
    Shaders.DX11/AddVectors.csh
    Shaders.DX11/ConstantColor.psh
    Shaders.DX11/GroupShared.csh
    Shaders.DX11/InstancedRendering.vsh
    Shaders.DX11/LoadMsaaTexture.psh
    Shaders.DX11/OutputTexCoord.psh
    Shaders.DX11/OutputVector.csh
    Shaders.DX11/PositionOnly.vsh
    Shaders.DX11/PositionOnlyWithPerObjectData.vsh
    Shaders.DX11/SampleTexture.csh
    Shaders.DX11/SampleTextureFromTexCoord.psh
    Shaders.DX11/SampleTextureMipFromTexCoord.psh
    Shaders.DX11/SampleVolumeTexture.psh
    Shaders.DX11/TexCoordAndPosition.vsh
    Shaders.DX11/WriteToUav.psh
)

set(_SHADERS_DX12
    Shaders.DX12/AddConstantToBuffer.csh
    Shaders.DX12/AddVectors.csh
    Shaders.DX12/ClosestHit.rsh
    Shaders.DX12/ClosestHitWithMaterial.rsh
    Shaders.DX12/ConstantColor.psh
    Shaders.DX12/GroupShared.csh
    Shaders.DX12/InstancedRendering.vsh
    Shaders.DX12/LoadMsaaTexture.psh
    Shaders.DX12/Miss.rsh
    Shaders.DX12/OutputTexCoord.psh
    Shaders.DX12/OutputVector.csh
    Shaders.DX12/PositionOnly.vsh
    Shaders.DX12/PositionOnlyWithPerObjectData.vsh
    Shaders.DX12/RayGen.rsh
    Shaders.DX12/SampleTexture.csh
    Shaders.DX12/SampleTextureFromTexCoord.psh
    Shaders.DX12/SampleTextureMipFromTexCoord.psh
    Shaders.DX12/SampleVolumeTexture.psh
    Shaders.DX12/TexCoordAndPosition.vsh
    Shaders.DX12/WriteToUav.psh
)

set(_SHADERS_METAL
    Shaders.metal/AddConstantToBuffer.csh
    Shaders.metal/AddVectors.csh
    Shaders.metal/ClosestHit.rsh
    Shaders.metal/ClosestHitWithMaterial.rsh
    Shaders.metal/ConstantColor.psh
    Shaders.metal/GroupShared.csh
    Shaders.metal/InstancedRendering.vsh
    Shaders.metal/LoadMsaaTexture.psh
    Shaders.metal/MetalDefines.h
    Shaders.metal/Miss.rsh
    Shaders.metal/OutputTexCoord.psh
    Shaders.metal/OutputVector.csh
    Shaders.metal/PositionOnly.vsh
    Shaders.metal/PositionOnlyWithPerObjectData.vsh
    Shaders.metal/RayGen.rsh
    Shaders.metal/SampleTexture.csh
    Shaders.metal/SampleTextureFromTexCoord.psh
    Shaders.metal/SampleTextureMipFromTexCoord.psh
    Shaders.metal/SampleVolumeTexture.psh
    Shaders.metal/TexCoordAndPosition.vsh
    Shaders.metal/WriteToUav.psh
)

set(_SHADERS_VULKAN
    Shaders.vulkan/AddConstantToBuffer.csh
    Shaders.vulkan/AddVectors.csh
    Shaders.vulkan/ColorFromConstant.psh
    Shaders.vulkan/ColorFromLargeConstants.psh
    Shaders.vulkan/ConstantColor.psh
    Shaders.vulkan/GroupShared.csh
    Shaders.vulkan/InstancedRendering.vsh
    Shaders.vulkan/LoadMsaaTexture.psh
    Shaders.vulkan/OutputTexCoord.psh
    Shaders.vulkan/OutputVector.csh
    Shaders.vulkan/PositionOnly.vsh
    Shaders.vulkan/PositionOnlyWithPerObjectData.vsh
    Shaders.vulkan/SampleTexture.csh
    Shaders.vulkan/SampleTextureArrayFromTexCoord.psh
    Shaders.vulkan/SampleTextureFromTexCoord.psh
    Shaders.vulkan/SampleTextureMipFromTexCoord.psh
    Shaders.vulkan/SampleVolumeTexture.psh
    Shaders.vulkan/ShaderRecordConstants.rsh
    Shaders.vulkan/TexCoordAndPosition.vsh
    Shaders.vulkan/WriteToUav.psh
)

set(GENERATED_SOURCES_DIR ${CMAKE_CURRENT_BINARY_DIR}/GeneratedSources)

# The interpreter that runs bin2h.cmd. Linux distributions ship python3 and often no python.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(TRINITYAL_TEST_PYTHON ${Python3_EXECUTABLE})
else()
    set(TRINITYAL_TEST_PYTHON python)
endif()

find_package(GTest CONFIG REQUIRED)

function(set_shared_trinityaltest_properties target)

    target_include_directories(${target}
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/..
    )

    target_compile_definitions(${target} PRIVATE TRINITY_AL_WITH_BLUE_EXPOSURE=0 BLUEBUILD)
    target_precompile_headers(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/StdAfx.h)

    if(BUILD_FOR_PYTHON_2)
        target_link_libraries(${target} PRIVATE GTest::GTest)
    else()
        target_link_libraries(${target} PRIVATE GTest::gtest)
    endif()
    
    if(APPLE)
        file(GLOB_RECURSE _CPP_SOURCES "*.cpp")
        set_source_files_properties(${_CPP_SOURCES} PROPERTIES LANGUAGE OBJCXX)
        target_compile_options(${target} PRIVATE "-fobjc-arc")
        set_target_properties(${target} PROPERTIES LINKER_LANGUAGE OBJCXX)

        target_link_libraries(${target} PRIVATE "-framework CoreFoundation")
        target_link_libraries(${target} PRIVATE "-framework QuartzCore")
        if(NOT IOS)
            target_link_libraries(${target} PRIVATE "-framework Cocoa")
        endif()
    elseif(WIN32)
        target_link_options(${target} PRIVATE "/IGNORE:4049")
    endif()

    target_include_directories(${target} PRIVATE ${GENERATED_SOURCES_DIR})

    set_target_properties(${target} PROPERTIES FOLDER Tests)

endfunction()

# Generates the SPIR-V test-shader headers for `target`. DIRECTX_DXC_TOOL must
# already be resolved by the caller: find_package(directx-dxc) on Windows, the
# host-triplet find_program on Android. The binding-formula comments move here
# with the code -- they are the ABI documentation, not the Windows target's.
function(ccp_add_vulkan_test_shaders target)
    target_sources(${target} PRIVATE ${_SHADERS_VULKAN})
    source_group(Shaders FILES ${_SHADERS_VULKAN})

    # Reproduces Tr2ShaderProgramALVulkan.cpp's binding formula from the shader
    # side: binding = registerIndex + classOffset * 6 * 32 + shaderType * 32,
    # with classOffset b=0, s=2, t=1, u=0 (RegisterClassOffset) and shaderType
    # from Tr2RenderContextEnum::ShaderType (VERTEX=0, PIXEL=1, COMPUTE=2).
    # Constant buffers stay in space0 -> descriptor set 0 (m_constantLayout);
    # t/s/u are declared space1 in the sources -> set 1 (m_resourceLayout).
    # These two sides are one ABI. Change neither alone.
    set(_VK_REGISTER_SIZE 32)
    set(_VK_CLASS_BLOCK 192)   # 6 * _VK_REGISTER_SIZE

    # Matches the instance floor in
    # trinityal/vulkan/Tr2VideoAdapterInfoALVulkan.cpp: the shader pipeline emits
    # SPIR-V 1.6 for vulkan1.3, and a module built for a newer environment than
    # the declared instance is a validation error. This target env therefore
    # tracks that 1.3 floor and is not a free choice. It is now one floor for two
    # targets -- Windows and Android compile these shaders through this same
    # function, and both create the instance from that same file.
    set(_VK_TARGET_ENV vulkan1.3)

    foreach(shaderSource ${_SHADERS_VULKAN})
        string(REGEX REPLACE "h$" ".h" shaderOutput ${shaderSource})
        set(_VK_ENTRY -E main)
        if(${shaderSource} MATCHES ".*psh$")
            set(SHADER_TARGET "ps_6_0")
            set(_VK_STAGE 1)
        elseif(${shaderSource} MATCHES ".*vsh$")
            set(SHADER_TARGET "vs_6_0")
            set(_VK_STAGE 0)
        elseif(${shaderSource} MATCHES ".*rsh$")
            # A ray tracing library: no single entry point, and the global registers have the
            # compute stage's numbers (Tr2ShaderProgramAL::CreateRtGlobalVulkan).
            set(SHADER_TARGET "lib_6_3")
            set(_VK_STAGE 2)
            set(_VK_ENTRY)
        else()
            set(SHADER_TARGET "cs_6_0")
            set(_VK_STAGE 2)
        endif()

        math(EXPR _VK_STAGE_BASE "${_VK_STAGE} * ${_VK_REGISTER_SIZE}")
        math(EXPR _VK_B_SHIFT "0 * ${_VK_CLASS_BLOCK} + ${_VK_STAGE_BASE}")
        math(EXPR _VK_T_SHIFT "1 * ${_VK_CLASS_BLOCK} + ${_VK_STAGE_BASE}")
        math(EXPR _VK_S_SHIFT "2 * ${_VK_CLASS_BLOCK} + ${_VK_STAGE_BASE}")
        math(EXPR _VK_U_SHIFT "0 * ${_VK_CLASS_BLOCK} + ${_VK_STAGE_BASE}")

        add_custom_command(
            OUTPUT ${GENERATED_SOURCES_DIR}/${shaderOutput}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${GENERATED_SOURCES_DIR}/Shaders.vulkan
            COMMAND ${DIRECTX_DXC_TOOL} -nologo -spirv -T ${SHADER_TARGET} ${_VK_ENTRY}
                    -fspv-target-env=${_VK_TARGET_ENV}
                    -fvk-b-shift ${_VK_B_SHIFT} 0
                    -fvk-t-shift ${_VK_T_SHIFT} 1
                    -fvk-s-shift ${_VK_S_SHIFT} 1
                    -fvk-u-shift ${_VK_U_SHIFT} 1
                    -Fo ${GENERATED_SOURCES_DIR}/${shaderSource}.bin ${CMAKE_CURRENT_SOURCE_DIR}/${shaderSource}
            COMMAND ${TRINITYAL_TEST_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/bin2h.cmd ${GENERATED_SOURCES_DIR}/${shaderSource}.bin ${GENERATED_SOURCES_DIR}/${shaderOutput}
            MAIN_DEPENDENCY ${shaderSource}
        )
    endforeach()
endfunction()

if(WIN32)
    if (BUILD_DX11)
        ccp_add_executable(TrinityALTest_dx11 ${_SOURCES})
        target_link_libraries(TrinityALTest_dx11 PRIVATE TrinityAL_dx11)
        target_compile_definitions(TrinityALTest_dx11 PRIVATE TRINITY_PLATFORM=TRINITY_DIRECTX11)
        set_shared_trinityaltest_properties(TrinityALTest_dx11)

        # Copy DLL dependencies
        add_custom_command(
            TARGET TrinityALTest_dx11 POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:TrinityALTest_dx11> $<TARGET_FILE_DIR:TrinityALTest_dx11>
            COMMAND_EXPAND_LISTS
        )

        target_sources(TrinityALTest_dx11 PRIVATE ${_SHADERS_DX11})
        source_group(Shaders FILES ${_SHADERS_DX11})

        if(BUILD_FOR_PYTHON_2)
            find_package(fxc CONFIG REQUIRED)
        else()
            find_program(FXC_TOOL fxc REQUIRED)
        endif()
        
        foreach(shaderSource ${_SHADERS_DX11})
            string(REGEX REPLACE "h$" ".h" shaderOutput ${shaderSource})
            if(${shaderSource} MATCHES ".*psh$")
                set(SHADER_TARGET "/Tps_5_0")
            elseif(${shaderSource} MATCHES ".*vsh$")
                set(SHADER_TARGET "/Tvs_5_0")
            else()
                set(SHADER_TARGET "/Tcs_5_0")
            endif()
            add_custom_command(
                OUTPUT ${GENERATED_SOURCES_DIR}/${shaderOutput}
                COMMAND ${CMAKE_COMMAND} -E make_directory ${GENERATED_SOURCES_DIR}/Shaders.metal
                COMMAND ${FXC_TOOL} /nologo ${SHADER_TARGET} /Fo ${GENERATED_SOURCES_DIR}/${shaderSource}.bin ${CMAKE_CURRENT_SOURCE_DIR}/${shaderSource} 
                COMMAND ${TRINITYAL_TEST_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/bin2h.cmd ${GENERATED_SOURCES_DIR}/${shaderSource}.bin ${GENERATED_SOURCES_DIR}/${shaderOutput}
                MAIN_DEPENDENCY ${shaderSource}
            )
        endforeach()

        gtest_discover_tests(TrinityALTest_dx11 TEST_PREFIX TrinityAL_dx11.)
    endif()

    if (BUILD_DX12)
        ccp_add_executable(TrinityALTest_dx12 ${_SOURCES})
        target_link_libraries(TrinityALTest_dx12 PRIVATE TrinityAL_dx12)
        target_compile_definitions(TrinityALTest_dx12 PRIVATE TRINITY_PLATFORM=TRINITY_DIRECTX12)
        set_shared_trinityaltest_properties(TrinityALTest_dx12)

        # Copy DLL dependencies
        add_custom_command(
            TARGET TrinityALTest_dx12 POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:TrinityALTest_dx12> $<TARGET_FILE_DIR:TrinityALTest_dx12>
            COMMAND_EXPAND_LISTS
        )

        target_sources(TrinityALTest_dx12 PRIVATE ${_SHADERS_DX12})
        source_group(Shaders FILES ${_SHADERS_DX12})

        if(BUILD_FOR_PYTHON_2)
            find_package(dxc CONFIG REQUIRED)
            set(DIRECTX_DXC_TOOL ${dxc_ROOT}/bin/${CCP_VENDOR_ARCH_PREFIX}/dxc.exe)
            find_package(fxc CONFIG REQUIRED)
        else()
            find_package(directx-dxc CONFIG REQUIRED)
            find_program(FXC_TOOL fxc REQUIRED)
        endif()
        
        foreach(shaderSource ${_SHADERS_DX12})
            string(REGEX REPLACE "h$" ".h" shaderOutput ${shaderSource})
            set(FXC "${FXC_TOOL}")
            if(${shaderSource} MATCHES ".*psh$")
                set(SHADER_TARGET "/Tps_5_0")
            elseif(${shaderSource} MATCHES ".*vsh$")
                set(SHADER_TARGET "/Tvs_5_0")
            elseif(${shaderSource} MATCHES ".*csh$")
                set(SHADER_TARGET "/Tcs_5_0")
            else()
                set(FXC "${DIRECTX_DXC_TOOL}")
                set(SHADER_TARGET "/Tlib_6_3")
            endif()
            add_custom_command(
                OUTPUT ${GENERATED_SOURCES_DIR}/${shaderOutput}
                COMMAND ${CMAKE_COMMAND} -E make_directory ${GENERATED_SOURCES_DIR}/Shaders.metal
                COMMAND ${FXC} /nologo ${SHADER_TARGET} /Fo ${GENERATED_SOURCES_DIR}/${shaderSource}.bin ${CMAKE_CURRENT_SOURCE_DIR}/${shaderSource} 
                COMMAND ${TRINITYAL_TEST_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/bin2h.cmd ${GENERATED_SOURCES_DIR}/${shaderSource}.bin ${GENERATED_SOURCES_DIR}/${shaderOutput}
                MAIN_DEPENDENCY ${shaderSource}
            )
        endforeach()

        #GTest
        set_target_properties(TrinityALTest_dx12 PROPERTIES FOLDER "Tests")
        gtest_discover_tests(TrinityALTest_dx12 DISCOVERY_MODE PRE_TEST TEST_PREFIX TrinityALTest_dx12.)

    endif()

    if (BUILD_VULKAN)
        ccp_add_executable(TrinityALTest_vulkan ${_SOURCES})
        target_link_libraries(TrinityALTest_vulkan PRIVATE TrinityAL_vulkan)
        target_compile_definitions(TrinityALTest_vulkan PRIVATE TRINITY_PLATFORM=TRINITY_VULKAN)
        set_shared_trinityaltest_properties(TrinityALTest_vulkan)

        # Copy DLL dependencies
        add_custom_command(
            TARGET TrinityALTest_vulkan POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:TrinityALTest_vulkan> $<TARGET_FILE_DIR:TrinityALTest_vulkan>
            COMMAND_EXPAND_LISTS
        )

        # dxc only -- never fxc. fxc cannot emit SPIR-V, and it is fetched from the
        # internal host vcpkg-prebuilt-sdks.ccpgames.com, which would tie the one
        # Windows configuration that builds outside the CCP network to that host (R6).
        #
        # directx-dxc-config.cmake sets DIRECTX_DXC_TOOL itself, as a CACHE PATH
        # pointing at tools/directx-dxc/dxc.exe relative to the package root, so
        # find_package is the whole resolution -- no find_program, and no path into
        # the binary dir written down here. (Its two imported targets,
        # Microsoft::DirectXShaderCompiler and Microsoft::DXIL, are the dxcompiler.dll
        # library, not the driver executable, so $<TARGET_FILE:...> is not what we
        # want.) The dx12 block above only assigns DIRECTX_DXC_TOOL by hand on the
        # BUILD_FOR_PYTHON_2 path, where the port is the older `dxc` package that
        # does not set it.
        #
        # Guarded because directx-dxc-config.cmake declares its two imported targets
        # with a bare add_library and no if(TARGET) of its own, so a second
        # find_package in this same directory scope is a hard error. The dx12 block
        # above makes exactly that second call once BUILD_DX12 and BUILD_VULKAN are
        # both ON -- which is the desktop configuration since M6. DIRECTX_DXC_TOOL is
        # a CACHE PATH, so whichever block resolves the package first leaves it set
        # for the other.
        if(NOT TARGET Microsoft::DirectXShaderCompiler)
            find_package(directx-dxc CONFIG REQUIRED)
        endif()
        ccp_add_vulkan_test_shaders(TrinityALTest_vulkan)

        set_target_properties(TrinityALTest_vulkan PROPERTIES FOLDER "Tests")

        enable_testing()
        add_test(NAME TrinityALTest_vulkan COMMAND TrinityALTest_vulkan)
    endif()

elseif(ANDROID)
    if(BUILD_VULKAN)
        # The tests are a SHARED library on Android: android.app.NativeActivity
        # loads it and TrinityALTest.cpp's ANativeActivity_onCreate is the entry
        # point. Everywhere else they are an executable.
        # Other platforms' window implementations, dropped by suffix. _iOS.mm joined
        # the list when M3 merged in: the NDK toolchain has no Objective-C++, so an
        # .mm file that reaches this target is a build error, not a no-op.
        list(FILTER _SOURCES EXCLUDE REGEX "_Win32\\.cpp$|_Macos\\.mm$|_iOS\\.mm$|_Stub\\.cpp$")
        list(APPEND _SOURCES
            AndroidTestHost.h
            AndroidBringup.cpp
            RenderWindow_Android.cpp
            WithWindowFixture_Android.cpp
        )
        ccp_add_library(TrinityALTest_vulkan SHARED ${_SOURCES})
        target_link_libraries(TrinityALTest_vulkan PRIVATE TrinityAL_vulkan log android)
        target_compile_definitions(TrinityALTest_vulkan PRIVATE TRINITY_PLATFORM=TRINITY_VULKAN)
        set_shared_trinityaltest_properties(TrinityALTest_vulkan)

        # ANativeActivity_onCreate is looked up with dlsym by the framework.
        # ccp_add_library clears PREFIX; NativeActivity's loadLibrary("TrinityALTest_vulkan")
        # looks for libTrinityALTest_vulkan.so, so restore the Android lib prefix here.
        set_target_properties(TrinityALTest_vulkan PROPERTIES
            CXX_VISIBILITY_PRESET default
            PREFIX "lib"
            LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/android-jniLibs/arm64-v8a)

        # dxc is a HOST tool here; Task 2 put it in the closure for the host triplet.
        find_program(DIRECTX_DXC_TOOL dxc
            PATHS "${VCPKG_INSTALLED_DIR}/${VCPKG_HOST_TRIPLET}/tools/directx-dxc"
            NO_DEFAULT_PATH REQUIRED)
        ccp_add_vulkan_test_shaders(TrinityALTest_vulkan)
    endif()

elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(BUILD_VULKAN)
        # Desktop Wayland. Built, not run: the window files give it the stub window
        # (RenderWindow_Stub.cpp), which has no surface a device could present to. Building it
        # proves that a program linking only TrinityAL_vulkan resolves everything the backend
        # uses, VMA included.
        list(FILTER _SOURCES EXCLUDE REGEX "_Win32\\.cpp$|\\.mm$")
        ccp_add_executable(TrinityALTest_vulkan ${_SOURCES})
        target_link_libraries(TrinityALTest_vulkan PRIVATE TrinityAL_vulkan)
        target_compile_definitions(TrinityALTest_vulkan PRIVATE TRINITY_PLATFORM=TRINITY_VULKAN)
        set_shared_trinityaltest_properties(TrinityALTest_vulkan)

        # dxc is a host tool, as on Android.
        find_program(DIRECTX_DXC_TOOL dxc
            PATHS "${VCPKG_INSTALLED_DIR}/${VCPKG_HOST_TRIPLET}/tools/directx-dxc"
            NO_DEFAULT_PATH REQUIRED)
        ccp_add_vulkan_test_shaders(TrinityALTest_vulkan)
    endif()
endif()

if(APPLE)
    if (BUILD_METAL)
        ccp_add_executable(TrinityALTest_metal ${_SOURCES})
        target_link_libraries(TrinityALTest_metal PRIVATE TrinityAL_metal)
        target_compile_definitions(TrinityALTest_metal PRIVATE TRINITY_PLATFORM=TRINITY_METAL)
        set_shared_trinityaltest_properties(TrinityALTest_metal)

        target_sources(TrinityALTest_metal PRIVATE ${_SHADERS_METAL})
        source_group(Shaders FILES ${_SHADERS_METAL})

        # The tests include their shaders as byte arrays via INCLUDE_SHADER_CODE
        # (StdAfx.h maps TRINITY_METAL to Shaders.metal/<name>.h), and the backend
        # loads them with newLibraryWithData — so each MSL source becomes a metallib
        # at build time, then a generated header. The SDK is a cache variable so the
        # same block serves macosx, iphoneos and iphonesimulator builds.
        if(NOT DEFINED TRINITY_METAL_TEST_SDK)
            if(IOS)
                if(CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
                    set(TRINITY_METAL_TEST_SDK iphonesimulator)
                else()
                    set(TRINITY_METAL_TEST_SDK iphoneos)
                endif()
            else()
                set(TRINITY_METAL_TEST_SDK macosx)
            endif()
        endif()

        # The metallib deployment target follows the OS min version, not -std:
        # the iOS 26 SDK default produces air64_v28 (0x00020008), and the
        # simulator's software Metal device ("Apple iOS simulator GPU") only
        # loads up to air64_v26 (0x00020006) -- newComputePipelineStateWithFunction
        # then fails with "deployment target incompatible with this OS" and the
        # dispatch silently drops. 17.0 selects air64_v26 for both iOS SDKs;
        # macOS stays on its SDK default.
        if(TRINITY_METAL_TEST_SDK STREQUAL "iphonesimulator")
            set(TRINITY_METAL_TEST_MIN_VERSION -mios-simulator-version-min=17.0)
        elseif(TRINITY_METAL_TEST_SDK STREQUAL "iphoneos")
            set(TRINITY_METAL_TEST_MIN_VERSION -mios-version-min=17.0)
        else()
            set(TRINITY_METAL_TEST_MIN_VERSION)
        endif()

        foreach(shaderSource ${_SHADERS_METAL})
            if(${shaderSource} MATCHES "\\.h$")
                continue()   # MetalDefines.h is an include, not a shader
            endif()
            string(REGEX REPLACE "h$" ".h" shaderOutput ${shaderSource})
            add_custom_command(
                OUTPUT ${GENERATED_SOURCES_DIR}/${shaderOutput}
                COMMAND ${CMAKE_COMMAND} -E make_directory ${GENERATED_SOURCES_DIR}/Shaders.metal
                COMMAND xcrun -sdk ${TRINITY_METAL_TEST_SDK} metal -x metal -std=metal3.0
                        ${TRINITY_METAL_TEST_MIN_VERSION}
                        -I ${CMAKE_CURRENT_SOURCE_DIR}/Shaders.metal
                        ${CMAKE_CURRENT_SOURCE_DIR}/${shaderSource}
                        -o ${GENERATED_SOURCES_DIR}/${shaderSource}.bin
                COMMAND ${TRINITYAL_TEST_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/bin2h.cmd ${GENERATED_SOURCES_DIR}/${shaderSource}.bin ${GENERATED_SOURCES_DIR}/${shaderOutput}
                MAIN_DEPENDENCY ${shaderSource}
            )
        endforeach()

        set_target_properties(TrinityALTest_metal PROPERTIES FOLDER "Tests")

        enable_testing()
        add_test(NAME TrinityALTest_metal COMMAND TrinityALTest_metal)
    endif()
endif()



