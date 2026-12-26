// Copyright © 2026 CCP ehf.
// Port of Snapdragon Game Super Resolution 2 (BSD-3-Clause, see LICENSE in this directory).

// 3-pass compute variant, convert pass, at render size: the nearest depth of the 3x3 block, the
// pixel's motion, the colour as packed YCoCg after a reversible tonemap, and the alpha mask of what
// transparency changed against the opaque-only colour.

#include "sgsr2_common.hlsli"

Texture2D<float4> InputOpaqueColor : register( t0, space1 );
Texture2D<float4> InputColor : register( t1, space1 );
Texture2D<float> InputDepth : register( t2, space1 );
Texture2D<float4> InputVelocity : register( t3, space1 );
[[vk::image_format( "r32ui" )]] RWTexture2D<uint> YCoCgColor : register( u0, space1 );
[[vk::image_format( "rgba16f" )]] RWTexture2D<float4> MotionDepthAlpha : register( u1, space1 );

[numthreads( 8, 8, 1 )] void main( uint3 id : SV_DispatchThreadID )
{
	const uint2 renderSize = uint2( RenderSizeAndRcp.xy );
	if( any( id.xy >= renderSize ) )
	{
		return;
	}
	const float h0 = FrameParams.w;
	const float2 rcp = RenderSizeAndRcp.zw;
	const float2 gatherCoord = float2( id.xy ) * rcp;
	const float2 viewportUv = gatherCoord + 0.5 * rcp;

	// Clamped where upstream reads past the edge: Vulkan leaves an out-of-bounds fetch undefined.
	const int2 btmRightPos = int2( min( id.xy + 1, renderSize - 1 ) );
	float nearestZ = Sgsr2StandardDepth( InputDepth.Load( int3( btmRightPos, 0 ) ) );
	const float4 topLeft = Sgsr2StandardDepth4( InputDepth.GatherRed( PointClamp, gatherCoord ) );
	nearestZ = min( min( min( min( topLeft.x, topLeft.y ), topLeft.z ), topLeft.w ), nearestZ );
	const float2 topRight = Sgsr2StandardDepth4( InputDepth.GatherRed( PointClamp, gatherCoord + float2( rcp.x, 0.0 ) ) ).yz;
	nearestZ = min( min( topRight.x, topRight.y ), nearestZ );
	const float2 bottomLeft = Sgsr2StandardDepth4( InputDepth.GatherRed( PointClamp, gatherCoord + float2( 0.0, rcp.y ) ) ).xy;
	nearestZ = min( min( bottomLeft.x, bottomLeft.y ), nearestZ );

	const float2 motion = Sgsr2Motion( InputVelocity.Load( int3( id.xy, 0 ) ).xy, viewportUv, nearestZ );

	float3 colorRgb = InputColor.Load( int3( id.xy, 0 ) ).xyz;
	colorRgb /= max( max( colorRgb.x, colorRgb.y ), colorRgb.z ) + h0;

	float3 colorYCoCg;
	colorYCoCg.x = 0.25 * ( colorRgb.x + 2.0 * colorRgb.y + colorRgb.z );
	colorYCoCg.y = saturate( 0.5 * colorRgb.x + 0.5 - 0.5 * colorRgb.z );
	colorYCoCg.z = saturate( colorYCoCg.x + colorYCoCg.y - colorRgb.x );

	const uint x11 = uint( colorYCoCg.x * 2047.5 );
	const uint y11 = uint( colorYCoCg.y * 2047.5 );
	const uint z10 = uint( colorYCoCg.z * 1023.5 );

	float3 opaqueRgb = InputOpaqueColor.Load( int3( id.xy, 0 ) ).xyz;
	opaqueRgb /= max( max( opaqueRgb.x, opaqueRgb.y ), opaqueRgb.z ) + h0;
	const float3 delta = abs( colorRgb - opaqueRgb );
	const float alphaMask = ( 0.35 * 1000.0 ) * max( delta.x, max( delta.y, delta.z ) );

	YCoCgColor[id.xy] = ( x11 << 21u ) | ( y11 << 10u ) | z10;
	MotionDepthAlpha[id.xy] = float4( motion, nearestZ, alphaMask );
}
