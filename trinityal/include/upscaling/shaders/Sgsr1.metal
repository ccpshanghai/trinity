// Copyright © 2026 CCP ehf.
//
// Snapdragon GSR1 as a Metal compute kernel (prototype-frame-pacing). The body of SgsrYuvH
// and its helpers is a line-by-line port of ../sgsr/sgsr1_mobile.h (BSD-3-Clause, Qualcomm
// Innovation Center; see ../sgsr/LICENSE) at the header's defaults -- OperationMode 1
// (RGBA), no edge direction, EdgeThreshold 8/255, EdgeSharpness 2 -- because the toolchain
// has no SPIR-V to MSL cross-compiler. Only the language changes: `out` becomes a thread
// reference, literals are typed half, and a local named std is renamed. Keep it in step
// with the header by hand.
//
// Slots are the Metal backend's (metal/MetalWorkQueue.h, tests/Shaders.metal/MetalDefines.h):
// the SRV texture at 1 and the UAV texture at 24 as Fsr1Metal.h uses them, constant buffer 0
// at buffer(4), sampler 0.

#include <metal_stdlib>
using namespace metal;

struct UpscaleConstants
{
    float4 ViewportInfo;   // 1/render w, 1/render h, render w, render h
    float4 OutputInfo;     // the same for the display size
};

constant int OperationMode = 1;
constant half EdgeThreshold = half(8.0 / 255.0);
constant half EdgeSharpness = half(2.0);

static half fastLanczos2(half x)
{
    half wA = x - half(4.0);
    half wB = x * wA - wA;
    wA *= wA;
    return wB * wA;
}

static half2 weightY(half dx, half dy, half c, half data)
{
    half stdv = data;
    half x = ((dx * dx) + (dy * dy)) * half(0.5) + clamp(abs(c) * stdv, half(0.0), half(1.0));
    half w = fastLanczos2(x);
    return half2(w, w * c);
}

static half4 SGSRH(texture2d<float> tex, sampler s, float2 p, int channel)
{
    switch (channel)
    {
    case 0: return half4(tex.gather(s, p, int2(0), component::x));
    case 1: return half4(tex.gather(s, p, int2(0), component::y));
    case 2: return half4(tex.gather(s, p, int2(0), component::z));
    default: return half4(tex.gather(s, p, int2(0), component::w));
    }
}

static void SgsrYuvH(thread half4& pix, float2 uv, float4 con1, texture2d<float> tex, sampler s)
{
    int mode = OperationMode;
    half edgeThreshold = EdgeThreshold;
    half edgeSharpness = EdgeSharpness;
    half4 rgb = half4(tex.sample(s, uv, level(0.0)));
    if (mode == 1)
        pix.xyz = rgb.xyz;
    else
        pix.xyzw = rgb.xyzw;

    if (mode != 4)
    {
        float2 imgCoord = ((uv.xy * con1.zw) + float2(-0.5, 0.5));
        float2 imgCoordPixel = floor(imgCoord);
        float2 coord = (imgCoordPixel * con1.xy);
        half2 pl = half2(imgCoord + (-imgCoordPixel));
        half4 left = SGSRH(tex, s, coord, mode);

        half edgeVote = abs(left.z - left.y) + abs(pix[mode] - left.y) + abs(pix[mode] - left.z);
        if (edgeVote > edgeThreshold)
        {
            coord.x += con1.x;

            half4 right = SGSRH(tex, s, coord + float2(con1.x, 0.0), mode);
            half4 upDown;
            upDown.xy = SGSRH(tex, s, coord + float2(0.0, -con1.y), mode).wz;
            upDown.zw = SGSRH(tex, s, coord + float2(0.0, con1.y), mode).yx;

            half mean = (left.y + left.z + right.x + right.w) * half(0.25);
            left = left - half4(mean);
            right = right - half4(mean);
            upDown = upDown - half4(mean);
            pix.w = pix[mode] - mean;

            half sum = (((((abs(left.x) + abs(left.y)) + abs(left.z)) + abs(left.w)) + (((abs(right.x) + abs(right.y)) + abs(right.z)) + abs(right.w))) + (((abs(upDown.x) + abs(upDown.y)) + abs(upDown.z)) + abs(upDown.w)));
            half sumMean = half(1.014185e+01) / sum;
            half stdv = (sumMean * sumMean);

            half data = stdv;

            half2 aWY = weightY(pl.x, pl.y + half(1.0), upDown.x, data);
            aWY += weightY(pl.x - half(1.0), pl.y + half(1.0), upDown.y, data);
            aWY += weightY(pl.x - half(1.0), pl.y - half(2.0), upDown.z, data);
            aWY += weightY(pl.x, pl.y - half(2.0), upDown.w, data);
            aWY += weightY(pl.x + half(1.0), pl.y - half(1.0), left.x, data);
            aWY += weightY(pl.x, pl.y - half(1.0), left.y, data);
            aWY += weightY(pl.x, pl.y, left.z, data);
            aWY += weightY(pl.x + half(1.0), pl.y, left.w, data);
            aWY += weightY(pl.x - half(1.0), pl.y - half(1.0), right.x, data);
            aWY += weightY(pl.x - half(2.0), pl.y - half(1.0), right.y, data);
            aWY += weightY(pl.x - half(2.0), pl.y, right.z, data);
            aWY += weightY(pl.x - half(1.0), pl.y, right.w, data);

            half finalY = aWY.y / aWY.x;

            half max4 = max(max(left.y, left.z), max(right.x, right.w));
            half min4 = min(min(left.y, left.z), min(right.x, right.w));
            finalY = clamp(edgeSharpness * finalY, min4, max4);

            half deltaY = finalY - pix.w;

            pix.x = saturate((pix.x + deltaY));
            pix.y = saturate((pix.y + deltaY));
            pix.z = saturate((pix.z + deltaY));
        }
    }
    pix.w = half(1.0);
}

kernel void mainCS(texture2d<float> input [[texture(1)]],
                   texture2d<float, access::write> output [[texture(24)]],
                   sampler inputSampler [[sampler(0)]],
                   constant UpscaleConstants& constants [[buffer(4)]],
                   uint2 id [[thread_position_in_grid]])
{
    if (id.x >= uint(constants.OutputInfo.z) || id.y >= uint(constants.OutputInfo.w))
    {
        return;
    }
    float2 uv = (float2(id) + 0.5) * constants.OutputInfo.xy;
    half4 color = half4(0.0h, 0.0h, 0.0h, 1.0h);
    SgsrYuvH(color, uv, constants.ViewportInfo, input, inputSampler);
    output.write(float4(color), id);
}
