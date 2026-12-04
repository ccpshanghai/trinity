// Copyright © 2026 CCP ehf.
// Port of Snapdragon Game Super Resolution 2 (BSD-3-Clause, see LICENSE in this directory).

// What every SGSR2 pass shares: the constant block, the samplers, and trinity's input conventions.
// Registers follow trinity's Vulkan binding ABI: constants in space0, everything else in space1.

#ifndef SGSR2_COMMON_HLSLI
#define SGSR2_COMMON_HLSLI

cbuffer Sgsr2Constants : register( b0 )
{
	// The rows of trinity's row-vector matrix from current to previous clip space.
	float4 ClipToPrevClip[4];
	// xy: render size in pixels, zw: its reciprocal.
	float4 RenderSizeAndRcp;
	// xy: display size in pixels, zw: its reciprocal.
	float4 DisplaySizeAndRcp;
	// xy: the frame's jitter in render pixels, z: the kernel's widest bias, w: the box scale factor.
	float4 JitterAndScale;
	// x: tan(horizontal fov / 2), y: the 2-pass history lerp floor, z: 1 to drop the history,
	// w: previous pre-exposure over this frame's.
	float4 FrameParams;
};

SamplerState PointClamp : register( s0, space1 );
SamplerState LinearClamp : register( s1, space1 );

static const float SGSR2_EPSILON = 1.19e-07f;

// trinity renders with reversed depth (1 at the near plane). The passes work on standard depth,
// as upstream does, and convert back only to reproject.
float Sgsr2StandardDepth( float deviceDepth )
{
	return 1.0 - deviceDepth;
}

float4 Sgsr2StandardDepth4( float4 deviceDepth )
{
	return 1.0 - deviceDepth;
}

// SGSR2's motion: current minus previous position in NDC, y up (upstream's REQUEST_NDC_Y_UP).
// trinity's velocity map holds previous minus current position in texture space, y down, camera
// motion included, and zero where nothing moved by more than 1/256 pixel or nothing wrote it.
// Those pixels are reprojected through their depth instead, as upstream does for static geometry.
float2 Sgsr2Motion( float2 velocity, float2 viewportUv, float nearestStandardDepth )
{
	if( any( velocity != 0.0 ) )
	{
		return float2( -2.0 * velocity.x, 2.0 * velocity.y );
	}
	const float2 screenPos = float2( 2.0 * viewportUv.x - 1.0, 1.0 - 2.0 * viewportUv.y );
	const float deviceDepth = 1.0 - nearestStandardDepth;
	const float4 prevClip = ClipToPrevClip[3] + ClipToPrevClip[2] * deviceDepth + ClipToPrevClip[1] * screenPos.y + ClipToPrevClip[0] * screenPos.x;
	return screenPos - prevClip.xy / prevClip.w;
}

// Where the pixel at viewportUv was in the previous frame, from SGSR2's motion.
float2 Sgsr2PrevUv( float2 motion, float2 viewportUv )
{
	return float2( -0.5 * motion.x + viewportUv.x, 0.5 * motion.y + viewportUv.y );
}

float Sgsr2FastLanczos( float base )
{
	const float y = base - 1.0;
	const float y2 = y * y;
	const float yTemp = 0.75 * y + y2;
	return yTemp * y2;
}

// The upscale passes' accumulation over the render pixels around an output pixel: a Lanczos-weighted
// colour and a weighted box (bounds, mean and variance) that clamps the history.
struct Sgsr2Accumulator
{
	float4 upsampled;
	float3 boxMin;
	float3 boxMax;
	float3 boxCenter;
	float3 boxVariance;
	float boxWeight;
};

Sgsr2Accumulator Sgsr2BeginAccumulation( float3 firstColor )
{
	Sgsr2Accumulator a;
	a.upsampled = 0.0;
	a.boxMin = firstColor;
	a.boxMax = firstColor;
	a.boxCenter = 0.0;
	a.boxVariance = 0.0;
	a.boxWeight = 0.0;
	return a;
}

void Sgsr2Accumulate( inout Sgsr2Accumulator a, float3 color, float2 offset, float kernelBias2, float curveBias )
{
	const float offsetDot = dot( offset, offset );
	const float weight = Sgsr2FastLanczos( saturate( offsetDot * kernelBias2 ) );
	a.upsampled += float4( color * weight, weight );
	const float boxWeight = exp( offsetDot * curveBias );
	a.boxMin = min( a.boxMin, color );
	a.boxMax = max( a.boxMax, color );
	const float3 weighted = color * boxWeight;
	a.boxCenter += weighted;
	a.boxVariance += color * weighted;
	a.boxWeight += boxWeight;
}

void Sgsr2EndAccumulation( inout Sgsr2Accumulator a )
{
	const float rcpWeight = 1.0 / a.boxWeight;
	a.boxCenter *= rcpWeight;
	a.boxVariance *= rcpWeight;
	a.boxVariance = sqrt( abs( a.boxVariance - a.boxCenter * a.boxCenter ) );
}

#endif
