# Snapdragon Game Super Resolution 1 (vendored)

`sgsr1_mobile.h` and `LICENSE` are copied unchanged from
[SnapdragonGameStudios/snapdragon-gsr](https://github.com/SnapdragonGameStudios/snapdragon-gsr)
at commit `d926f07` ("Restore sgsr1 original version and add edge direction variant"),
`sgsr/v1/include/hlsl/sgsr1_mobile.h`. BSD-3-Clause, Qualcomm Innovation Center.

`../shaders/Sgsr1.csh` wraps it as a compute shader for Vulkan; `../shaders/Sgsr1.metal`
is a line-by-line MSL port of the same function (no SPIR-V to MSL cross-compiler is in the
toolchain). See `../shaders/README.md`.
