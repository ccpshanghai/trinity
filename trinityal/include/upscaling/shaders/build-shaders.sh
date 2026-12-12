#!/bin/sh
# Rebuilds the upscaling shader bytecode headers next to this directory (prototype-frame-pacing).
# Like Fsr1DX.h and Fsr1Metal.h, the bytecode is checked in: the engine library builds no
# shaders (vcpkg.json's vulkan feature note). Run on a Mac after changing a source here:
#
#   DXC=/path/to/dxc FFX_INCLUDE=/path/to/include/amd-fidelityfx-fsr ./build-shaders.sh
#
# DXC is dxc 1.8 or newer with SPIR-V; FFX_INCLUDE holds ffx_a.h and ffx_fsr1.h (the
# amd-fidelityfx-fsr port's include directory, e.g. a build tree's vcpkg_installed). The
# ffx headers need -HV 2018 (vector ternaries); the Metal kernel needs Xcode's metal and metallib. dxc validates the SPIR-V it writes.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=$(dirname "$here")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
: "${DXC:?set DXC to the dxc binary}"
: "${FFX_INCLUDE:?set FFX_INCLUDE to the directory with ffx_a.h and ffx_fsr1.h}"

# vulkan/Tr2ShaderBindingABIVulkan.h for a compute shader (stage 2): register size 32, class
# block 6 * 32; b and u in class 0, t in class 1, s in class 2.
stage=$((2 * 32)); block=$((6 * 32))
spirv() {
    "$DXC" -nologo -spirv -T cs_6_0 -E main -HV 2018 -fspv-target-env=vulkan1.1 \
        -fvk-b-shift $stage 0 -fvk-t-shift $((block + stage)) 1 \
        -fvk-s-shift $((2 * block + stage)) 1 -fvk-u-shift $stage 1 \
        -I "$FFX_INCLUDE" -Fo "$tmp/$1.spv" "$here/$1.csh"
    python3 "$here/bin2h.py" "$tmp/$1.spv" "$out/$2"
}
spirv Fsr1Easu Fsr1Vulkan.h
spirv Bilinear BilinearVulkan.h
spirv Sgsr1 Sgsr1Vulkan.h

metallib() {
    # $4: the app's minimum OS (iOS 17.0); without it the library targets the SDK's own OS and
    # older devices refuse the function.
    xcrun -sdk "$1" metal -c -std="$2" "$4" "$here/Sgsr1.metal" -o "$tmp/Sgsr1-$1.air"
    xcrun -sdk "$1" metallib "$tmp/Sgsr1-$1.air" -o "$tmp/Sgsr1-$1.metallib"
    python3 "$here/bin2h.py" "$tmp/Sgsr1-$1.metallib" "$out/$3"
}
metallib iphoneos ios-metal2.4 Sgsr1Metal.h -mios-version-min=17.0
metallib iphonesimulator ios-metal2.4 Sgsr1MetalSimulator.h -mios-simulator-version-min=17.0
echo "build-shaders: done"
