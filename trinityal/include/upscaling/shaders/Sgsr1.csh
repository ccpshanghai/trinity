// Copyright © 2026 CCP ehf.
//
// Snapdragon GSR1 as a compute shader for the Vulkan backend (prototype-frame-pacing).
// The filter is ../sgsr/sgsr1_mobile.h unchanged; this file supplies what its sample pixel
// shader (sgsr1_shader_mobile.hlsl) supplies -- the texture fetches and the constants --
// and runs it once per output pixel. OperationMode 1 (RGBA), no edge direction: the
// header's defaults.

#define SGSR_MOBILE

cbuffer UpscaleConstants : register(b0)
{
    float4 ViewportInfo;   // 1/render w, 1/render h, render w, render h
    float4 OutputInfo;     // the same for the display size
};

Texture2D<float4> InputTexture : register(t0, space1);
SamplerState InputSampler : register(s0, space1);
// Unknown format: the target is RGBA8 or RGBA16F (GetUavCompatibleFormat), written through
// shaderStorageImageWriteWithoutFormat, which the device enables when the GPU has it.
[[vk::image_format("unknown")]] RWTexture2D<float4> OutputTexture : register(u0, space1);

half4 SGSRRH(float2 p) { return half4(InputTexture.GatherRed(InputSampler, p)); }
half4 SGSRGH(float2 p) { return half4(InputTexture.GatherGreen(InputSampler, p)); }
half4 SGSRBH(float2 p) { return half4(InputTexture.GatherBlue(InputSampler, p)); }
half4 SGSRAH(float2 p) { return half4(InputTexture.GatherAlpha(InputSampler, p)); }
half4 SGSRRGBH(float2 p) { return half4(InputTexture.SampleLevel(InputSampler, p, 0)); }

half4 SGSRH(float2 p, uint channel)
{
    if (channel == 0)
        return SGSRRH(p);
    if (channel == 1)
        return SGSRGH(p);
    if (channel == 2)
        return SGSRBH(p);
    return SGSRAH(p);
}

#include "../sgsr/sgsr1_mobile.h"

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= uint2(OutputInfo.zw)))
    {
        return;
    }
    float2 uv = (float2(id.xy) + 0.5) * OutputInfo.xy;
    half4 color = half4(0, 0, 0, 1);
    SgsrYuvH(color, uv, ViewportInfo);
    OutputTexture[id.xy] = float4(color);
}
