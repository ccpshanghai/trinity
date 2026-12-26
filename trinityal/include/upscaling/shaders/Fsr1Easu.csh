// Copyright © 2026 CCP ehf.
//
// FSR1 EASU as a compute shader for the Vulkan backend (prototype-frame-pacing). The same
// constants and the same 64-thread, 16x16-pixel group as the DX bytecode in Fsr1DX.h, so
// Tr2Fsr1UpscalingContext dispatches it unchanged. Bindings follow
// vulkan/Tr2ShaderBindingABIVulkan.h: constants in space0, everything else in space1.

#define A_GPU 1
#define A_HLSL 1
#include "ffx_a.h"

cbuffer FsrConstants : register(b0)
{
    uint4 Const0;
    uint4 Const1;
    uint4 Const2;
    uint4 Const3;
};

Texture2D<float4> InputTexture : register(t0, space1);
SamplerState InputSampler : register(s0, space1);
// Unknown format: the target is RGBA8 or RGBA16F (GetUavCompatibleFormat), written through
// shaderStorageImageWriteWithoutFormat, which the device enables when the GPU has it.
[[vk::image_format("unknown")]] RWTexture2D<float4> OutputTexture : register(u0, space1);

#define FSR_EASU_F 1
AF4 FsrEasuRF(AF2 p) { return InputTexture.GatherRed(InputSampler, p, int2(0, 0)); }
AF4 FsrEasuGF(AF2 p) { return InputTexture.GatherGreen(InputSampler, p, int2(0, 0)); }
AF4 FsrEasuBF(AF2 p) { return InputTexture.GatherBlue(InputSampler, p, int2(0, 0)); }
#include "ffx_fsr1.h"

void Filter(AU2 pos)
{
    AF3 c;
    FsrEasuF(c, pos, Const0, Const1, Const2, Const3);
    OutputTexture[pos] = AF4(c, 1.0);
}

[numthreads(64, 1, 1)]
void main(uint3 localId : SV_GroupThreadID, uint3 groupId : SV_GroupID)
{
    AU2 gxy = ARmp8x8(localId.x) + AU2(groupId.x << 4u, groupId.y << 4u);
    Filter(gxy);
    gxy.x += 8u;
    Filter(gxy);
    gxy.y += 8u;
    Filter(gxy);
    gxy.x -= 8u;
    Filter(gxy);
}
