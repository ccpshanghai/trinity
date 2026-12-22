# SGSR2 for trinity's Vulkan backend

An HLSL port of Snapdragon Game Super Resolution 2, used by `Tr2Sgsr2Upscaling.cpp`.

- Upstream: <https://github.com/SnapdragonStudios/snapdragon-gsr>, commit
  `d926f074bcb9d714e179f1ce0fcb9ee2eeb5074e`, `sgsr/v2/include/glsl_2_pass_fs` and
  `sgsr/v2/include/glsl_3_pass_cs`. Licence: BSD-3-Clause, [LICENSE](LICENSE). The 2-pass compute
  variant is not ported.
- CPU-side constants follow the upstream Vulkan sample
  (`adreno-gpu-vulkan-code-sample-framework`, `samples/sgsr2`): the 2-pass history lerp floor of 0.3
  after five still frames, `scaleRatio`, and `cameraFovAngleHor = tan(fov / 2) * renderWidth / renderHeight`.

## Files

| File | Pass |
|------|------|
| `sgsr2_common.hlsli` | constants, samplers, the input conventions below, the upscale accumulation |
| `sgsr2_fullscreen_vs.hlsl` | 2-pass fragment: the full-screen triangle |
| `sgsr2_fs_convert_ps.hlsl`, `sgsr2_fs_upscale_ps.hlsl` | 2-pass fragment: convert, upscale |
| `sgsr2_cs_convert.hlsl`, `sgsr2_cs_activate.hlsl`, `sgsr2_cs_upscale.hlsl` | 3-pass compute |
| `*.spv.h` | the SPIR-V the engine loads, generated |

The Android engine trees have no dxc, so the SPIR-V is checked in. After changing any HLSL here, run
`cb sgsr2-shaders` (desktop Linux, after `cb engine`) and commit the headers; each records the sha256
of its sources and dxc arguments, and `tools/cbdev/tests/test_sgsr2_shaders.py` fails while one is stale.
The target is vulkan1.1 (SPIR-V 1.3), as for every shader outside the ray tracing libraries. Bindings follow
`Tr2ShaderBindingABIVulkan.h`: `b` registers in space 0, `t`, `s` and `u` in space 1.

## Input conventions

Upstream is configured as trinity renders, which differs from its defaults in three places.

- **NDC y is up** (upstream's `REQUEST_NDC_Y_UP`). trinity's Vulkan viewport is flipped so that clip
  space is D3D's, while texture space keeps y down.
- **Depth is reversed** (1 at the near plane). The passes read `1 - depth` and run upstream's
  standard-depth logic unchanged; reprojection converts back to the device depth.
- **Motion comes from trinity's velocity map.** The space shaders (`System/Velocity.fxh`,
  `FinalizeOutputPS`) write `uvPrevious - uvCurrent` in texture space, y down, with
  `ViewProjectionLast`, so static geometry carries the camera's motion. Lengths under 1/256 pixel are
  written as zero, as are pixels nothing drew (the background). SGSR2's motion is
  `ndcCurrent - ndcPrevious` with y up, so `motion = (-2 * v.x, 2 * v.y)`. Zero velocity is
  reprojected through the nearest depth and `clipToPrevClip`, upstream's path for undecoded motion.

`clipToPrevClip` is `EveSpaceScene::GetReprojectionMatrix()`, `inv(P) * inv(V) * Vlast * Plast`
without jitter, in trinity's row-vector convention. Its rows, uploaded as they lie in memory, are the
vectors upstream sums. The jitter is in render pixels: the projection is offset by `(2x/w, -2y/h)` in
clip space, which moves the image by `(x, y)` pixels in texture space. It is a Halton(2, 3) sequence
of `ceil(8 * ratio^2)` phases.
