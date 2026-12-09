// Copyright © 2026 CCP ehf.
//
// Bilinear upscale, the baseline the other two are compared with (prototype-frame-pacing).
// Constants are Tr2SimpleUpscaling's: ViewportInfo = (1/render w, 1/render h, render w,
// render h), OutputInfo = the same for the display size.

cbuffer UpscaleConstants : register(b0)
{
    float4 ViewportInfo;
    float4 OutputInfo;
};

Texture2D<float4> InputTexture : register(t0, space1);
SamplerState InputSampler : register(s0, space1);
// Unknown format: the target is RGBA8 or RGBA16F (GetUavCompatibleFormat), written through
// shaderStorageImageWriteWithoutFormat, which the device enables when the GPU has it.
[[vk::image_format("unknown")]] RWTexture2D<float4> OutputTexture : register(u0, space1);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= uint2(OutputInfo.zw)))
    {
        return;
    }
    float2 uv = (float2(id.xy) + 0.5) * OutputInfo.xy;
    OutputTexture[id.xy] = float4(InputTexture.SampleLevel(InputSampler, uv, 0).rgb, 1.0);
}
