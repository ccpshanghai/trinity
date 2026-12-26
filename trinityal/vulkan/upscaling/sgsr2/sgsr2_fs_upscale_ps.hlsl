// Copyright © 2026 CCP ehf.
// Port of Snapdragon Game Super Resolution 2 (BSD-3-Clause, see LICENSE in this directory).

// 2-pass fragment variant, upscale pass, at display size: a Lanczos upsample of the jittered
// colour, blended with the reprojected history clamped to the neighbourhood's colour box. The
// result is both the next frame's history and the output.

#include "sgsr2_common.hlsli"

Texture2D<float4> PrevHistory : register( t0, space1 );
Texture2D<float4> MotionDepthClip : register( t1, space1 );
Texture2D<float4> InputColor : register( t2, space1 );

struct Sgsr2UpscaleOutput
{
	float4 history : SV_Target0;
	float4 output : SV_Target1;
};

Sgsr2UpscaleOutput main( float4 position : SV_Position )
{
	const float2 renderSize = RenderSizeAndRcp.xy;
	const float2 renderSizeRcp = RenderSizeAndRcp.zw;
	const float2 displaySize = DisplaySizeAndRcp.xy;
	const float2 jitter = JitterAndScale.xy;
	const float biasMaxViewportXScale = JitterAndScale.z;
	const float scaleFactor = JitterAndScale.w;

	const float2 hruv = position.xy * DisplaySizeAndRcp.zw;
	const float2 jitterUv = saturate( hruv + jitter * renderSizeRcp );
	const int2 inputPos = int2( jitterUv * renderSize );

	const float3 mda = MotionDepthClip.SampleLevel( LinearClamp, jitterUv, 0.0 ).xyz;
	const float2 motion = mda.xy;
	const float2 prevUv = saturate( Sgsr2PrevUv( motion, hruv ) );
	const float depthFactor = mda.z;

	float3 historyColor = PrevHistory.SampleLevel( LinearClamp, prevUv, 0.0 ).xyz;

	const float biasMax = biasMaxViewportXScale;
	const float biasMin = max( 1.0, 0.3 + 0.3 * biasMax );
	const float biasFactor = 0.25 * depthFactor;
	const float kernelBias = 0.5 * lerp( biasMax, biasMin, biasFactor );
	const float kernelBias2 = kernelBias * kernelBias;
	const float motionViewportLength = length( motion * displaySize );
	const float curveBias = lerp( -2.0, -3.0, saturate( motionViewportLength * 0.02 ) );

	const float2 srcPos = float2( inputPos ) + 0.5 - jitter;
	const float2 srcOffset = srcPos - hruv * renderSize;

	const float3 topMid = InputColor.Load( int3( inputPos + int2( 0, 1 ), 0 ) ).xyz;
	Sgsr2Accumulator a = Sgsr2BeginAccumulation( topMid );
	Sgsr2Accumulate( a, topMid, srcOffset + float2( 0.0, 1.0 ), kernelBias2, curveBias );
	Sgsr2Accumulate( a, InputColor.Load( int3( inputPos + int2( 1, 0 ), 0 ) ).xyz, srcOffset + float2( 1.0, 0.0 ), kernelBias2, curveBias );
	Sgsr2Accumulate( a, InputColor.Load( int3( inputPos + int2( -1, 0 ), 0 ) ).xyz, srcOffset + float2( -1.0, 0.0 ), kernelBias2, curveBias );
	Sgsr2Accumulate( a, InputColor.Load( int3( inputPos, 0 ) ).xyz, srcOffset, kernelBias2, curveBias );
	Sgsr2Accumulate( a, InputColor.Load( int3( inputPos + int2( 0, -1 ), 0 ) ).xyz, srcOffset + float2( 0.0, -1.0 ), kernelBias2, curveBias );
	Sgsr2EndAccumulation( a );

	float4 upsampled = a.upsampled;
	upsampled.xyz = clamp( upsampled.xyz / upsampled.w, a.boxMin - 0.075, a.boxMax + 0.075 );
	upsampled.w *= 1.0 / 3.0;

	float baseUpdate = 1.0 - depthFactor;
	baseUpdate = min( baseUpdate, lerp( baseUpdate, upsampled.w * 10.0, saturate( 10.0 * motionViewportLength ) ) );
	baseUpdate = min( baseUpdate, lerp( baseUpdate, upsampled.w, saturate( motionViewportLength * 0.05 ) ) );
	float baseAlpha = baseUpdate;

	const float boxScale = max( depthFactor, saturate( motionViewportLength * 0.05 ) );
	const float boxSize = lerp( scaleFactor, 1.0, boxScale );
	const float3 scaledVariance = a.boxVariance * boxSize;
	const float3 boxMax = min( a.boxMax, a.boxCenter + scaledVariance );
	const float3 boxMin = max( a.boxMin, a.boxCenter - scaledVariance );

	const float3 clampedColor = clamp( historyColor, boxMin, boxMax );
	float startLerpValue = FrameParams.y;
	if( abs( mda.x ) + abs( mda.y ) > 0.000001 )
	{
		startLerpValue = 0.0;
	}
	const float lerpContribution = ( any( boxMin > historyColor ) || any( historyColor > boxMax ) ) ? startLerpValue : 1.0;

	historyColor = lerp( clampedColor, historyColor, saturate( lerpContribution ) );
	const float baseMin = min( baseAlpha, 0.1 );
	baseAlpha = lerp( baseMin, baseAlpha, saturate( lerpContribution ) );

	const float alphaSum = max( SGSR2_EPSILON, baseAlpha + upsampled.w );
	const float alpha = saturate( upsampled.w / alphaSum + FrameParams.z );
	upsampled.xyz = lerp( historyColor, upsampled.xyz, alpha );

	Sgsr2UpscaleOutput result;
	result.history = float4( upsampled.xyz, 0.0 );
	result.output = float4( upsampled.xyz, 1.0 );
	return result;
}
