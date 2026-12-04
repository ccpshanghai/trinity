// Copyright © 2026 CCP ehf.
// Port of Snapdragon Game Super Resolution 2 (BSD-3-Clause, see LICENSE in this directory).

// 3-pass compute variant, upscale pass, at display size: a Lanczos upsample of the packed YCoCg
// colour, blended with the reprojected history clamped to the neighbourhood's colour box. The
// history stays in tonemapped YCoCg; the output is RGB with the tonemap undone.

#include "sgsr2_common.hlsli"

Texture2D<float4> PrevHistory : register( t0, space1 );
Texture2D<float4> MotionDepthClipAlpha : register( t1, space1 );
Texture2D<uint> YCoCgColor : register( t2, space1 );
[[vk::image_format( "rgba16f" )]] RWTexture2D<float4> HistoryOutput : register( u0, space1 );
// No format: the output is whatever colour format the caller hands in, which needs the
// shaderStorageImageWriteWithoutFormat feature.
[[vk::image_format( "unknown" )]] RWTexture2D<float4> SceneColorOutput : register( u1, space1 );

float3 DecodeColor( uint sample32 )
{
	const uint x11 = sample32 >> 21u;
	const uint y11 = sample32 & ( 2047u << 10u );
	const uint z10 = sample32 & 1023u;
	float3 color;
	color.x = float( x11 ) * ( 1.0 / 2047.5 );
	color.y = float( y11 ) * 4.76953602e-7 - 0.5;
	color.z = float( z10 ) * ( 1.0 / 1023.5 ) - 0.5;
	return color;
}

[numthreads( 8, 8, 1 )] void main( uint3 id : SV_DispatchThreadID )
{
	const float2 renderSize = RenderSizeAndRcp.xy;
	const float2 renderSizeRcp = RenderSizeAndRcp.zw;
	const float2 displaySize = DisplaySizeAndRcp.xy;
	if( any( id.xy >= uint2( displaySize ) ) )
	{
		return;
	}
	const float2 jitter = JitterAndScale.xy;
	const float reset = FrameParams.z;
	const float biasMaxViewportXScale = min( displaySize.x / renderSize.x, 1.99 );
	const float scaleFactor = min( 20.0, pow( ( displaySize.x / renderSize.x ) * ( displaySize.y / renderSize.y ), 3.0 ) );

	const float2 hruv = ( float2( id.xy ) + 0.5 ) * DisplaySizeAndRcp.zw;
	const float2 jitterUv = saturate( hruv + jitter * renderSizeRcp );
	const int2 inputPos = int2( jitterUv * renderSize );

	const float alphaB = MotionDepthClipAlpha.Load( int3( inputPos, 0 ) ).w;
	const float3 mda = MotionDepthClipAlpha.SampleLevel( LinearClamp, jitterUv, 0.0 ).xyz;
	const float2 motion = mda.xy;
	const float2 prevUv = saturate( Sgsr2PrevUv( motion, hruv ) );

	const float depthFactor = mda.z;
	float historyValue = frac( alphaB );
	const float alphaMask = ( alphaB - historyValue ) * 0.001;
	historyValue *= 2.0;

	const float4 history = PrevHistory.SampleLevel( LinearClamp, prevUv, 0.0 );
	float3 historyColor = history.xyz;
	const float wFactor = max( saturate( abs( history.w ) ), alphaMask );

	const float kernelFactor = saturate( wFactor + reset );
	const float biasMax = biasMaxViewportXScale - biasMaxViewportXScale * kernelFactor;
	const float biasMin = max( 1.0, 0.3 + 0.3 * biasMax );
	const float biasFactor = max( 0.25 * depthFactor, kernelFactor );
	const float kernelBias = 0.5 * lerp( biasMax, biasMin, biasFactor );
	const float kernelBias2 = kernelBias * kernelBias;
	const float motionViewportLength = length( motion * displaySize );
	const float curveBias = lerp( -2.0, -3.0, saturate( motionViewportLength * 0.02 ) );

	const float2 srcPos = float2( inputPos ) + 0.5 - jitter;
	const float2 srcOffset = srcPos - hruv * renderSize;

	// Clamped where upstream reads past the edge: Vulkan leaves an out-of-bounds fetch undefined.
	const int2 btmRightPos = min( inputPos + 1, int2( renderSize ) - 1 );
	const float2 gatherCoord = float2( inputPos ) * renderSizeRcp;
	const uint btmRight = YCoCgColor.Load( int3( btmRightPos, 0 ) );
	const uint4 topLeft = YCoCgColor.GatherRed( PointClamp, gatherCoord );
	const uint2 topRight = YCoCgColor.GatherRed( PointClamp, gatherCoord + float2( renderSizeRcp.x, 0.0 ) ).yz;
	const uint2 bottomLeft = YCoCgColor.GatherRed( PointClamp, gatherCoord + float2( 0.0, renderSizeRcp.y ) ).xy;

	const float3 first = DecodeColor( btmRight );
	Sgsr2Accumulator a = Sgsr2BeginAccumulation( first );
	Sgsr2Accumulate( a, first, srcOffset + float2( 1.0, 1.0 ), kernelBias2, curveBias );
	Sgsr2Accumulate( a, DecodeColor( bottomLeft.x ), srcOffset + float2( -1.0, 1.0 ), kernelBias2, curveBias );
	Sgsr2Accumulate( a, DecodeColor( bottomLeft.y ), srcOffset + float2( 0.0, 1.0 ), kernelBias2, curveBias );
	Sgsr2Accumulate( a, DecodeColor( topRight.x ), srcOffset + float2( 1.0, 0.0 ), kernelBias2, curveBias );
	Sgsr2Accumulate( a, DecodeColor( topRight.y ), srcOffset + float2( 1.0, -1.0 ), kernelBias2, curveBias );
	Sgsr2Accumulate( a, DecodeColor( topLeft.x ), srcOffset + float2( -1.0, 0.0 ), kernelBias2, curveBias );
	Sgsr2Accumulate( a, DecodeColor( topLeft.y ), srcOffset, kernelBias2, curveBias );
	Sgsr2Accumulate( a, DecodeColor( topLeft.z ), srcOffset + float2( 0.0, -1.0 ), kernelBias2, curveBias );
	Sgsr2Accumulate( a, DecodeColor( topLeft.w ), srcOffset + float2( -1.0, -1.0 ), kernelBias2, curveBias );
	Sgsr2EndAccumulation( a );

	float4 upsampled = a.upsampled;
	upsampled.xyz = clamp( upsampled.xyz / upsampled.w, a.boxMin - 0.05, a.boxMax + 0.05 );
	upsampled.w *= 1.0 / 3.0;

	const float oneMinusWFactor = 1.0 - wFactor;
	const float tContribute = historyValue * saturate( a.boxVariance.x * 10.0 ) * oneMinusWFactor;

	float baseUpdate = oneMinusWFactor - oneMinusWFactor * depthFactor;
	baseUpdate = min( baseUpdate, lerp( baseUpdate, upsampled.w * 10.0, saturate( 10.0 * motionViewportLength ) ) );
	baseUpdate = min( baseUpdate, lerp( baseUpdate, upsampled.w, saturate( motionViewportLength * 0.05 ) ) );
	float baseAlpha = baseUpdate;

	const float boxScale = max( depthFactor, saturate( motionViewportLength * 0.05 ) );
	const float boxSize = lerp( scaleFactor, 1.0, boxScale );
	const float3 scaledVariance = a.boxVariance * boxSize;
	const float3 boxMax = min( a.boxMax, a.boxCenter + scaledVariance );
	const float3 boxMin = max( a.boxMin, a.boxCenter - scaledVariance );

	const float3 clampedColor = clamp( historyColor, boxMin, boxMax );
	float lerpContribution = ( any( boxMin > historyColor ) || any( historyColor > boxMax ) ) ? tContribute : 1.0;
	lerpContribution = lerpContribution - lerpContribution * sqrt( alphaMask );
	historyColor = lerp( clampedColor, historyColor, saturate( lerpContribution ) );
	const float baseMin = min( baseAlpha, 0.1 );
	baseAlpha = lerp( baseMin, baseAlpha, saturate( lerpContribution ) );

	const float alphaSum = max( SGSR2_EPSILON, baseAlpha + upsampled.w );
	const float alpha = saturate( upsampled.w / alphaSum + reset );
	upsampled.xyz = lerp( historyColor, upsampled.xyz, alpha );

	HistoryOutput[id.xy] = float4( upsampled.xyz, wFactor );

	const float xMinusZ = upsampled.x - upsampled.z;
	float3 rgb = float3( xMinusZ + upsampled.y, upsampled.x + upsampled.z, xMinusZ - upsampled.y );
	const float compMax = max( max( rgb.x, rgb.y ), rgb.z );
	// Undoes the convert pass's tonemap; the constant is 1 + 1/65504, kept from upstream.
	rgb *= FrameParams.w / ( ( 1.0 + 1.0 / 65504.0 ) - compMax );
	SceneColorOutput[id.xy] = float4( rgb, 1.0 );
}
