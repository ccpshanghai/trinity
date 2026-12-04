// Copyright © 2026 CCP ehf.
// Port of Snapdragon Game Super Resolution 2 (BSD-3-Clause, see LICENSE in this directory).

// 3-pass compute variant, activate pass, at render size: the depth clip against the depths around
// the reprojected position, and the luma history that marks flickering pixels.

#include "sgsr2_common.hlsli"

Texture2D<uint> PrevLumaHistory : register( t0, space1 );
Texture2D<float4> MotionDepthAlpha : register( t1, space1 );
Texture2D<uint> YCoCgColor : register( t2, space1 );
[[vk::image_format( "rgba16f" )]] RWTexture2D<float4> MotionDepthClipAlpha : register( u0, space1 );
[[vk::image_format( "r32ui" )]] RWTexture2D<uint> LumaHistory : register( u1, space1 );

float DecodeColorY( uint sample32 )
{
	return float( sample32 >> 21u ) * ( 1.0 / 2047.5 );
}

// The depth clip weight of one gathered quad: its nearest depth against the pixel's.
float DepthClipWeight( float prevDepth, float depth, float kSepFovDiagonal )
{
	const float depthSep = kSepFovDiagonal * ( 1.0 - min( prevDepth, depth ) );
	return saturate( depthSep / ( abs( prevDepth - depth ) + SGSR2_EPSILON ) );
}

[numthreads( 8, 8, 1 )] void main( uint3 id : SV_DispatchThreadID )
{
	const float2 renderSize = RenderSizeAndRcp.xy;
	if( any( id.xy >= uint2( renderSize ) ) )
	{
		return;
	}
	const float2 rcp = RenderSizeAndRcp.zw;
	const float2 viewportUv = ( float2( id.xy ) + 0.5 ) * rcp;
	const float2 gatherCoord = viewportUv + 0.5 * rcp;
	const float lumaReference = DecodeColorY( YCoCgColor.GatherRed( PointClamp, gatherCoord ).w );

	const float4 mda = MotionDepthAlpha.Load( int3( id.xy, 0 ) );
	const float depth = mda.z;
	float alphaMask = mda.w;
	const float2 motion = mda.xy;
	const float2 prevUv = Sgsr2PrevUv( motion, viewportUv );

	float depthClip = 0.0;
	if( depth < 1.0 - 1.0e-05f )
	{
		const float2 prevSample = prevUv * renderSize - 0.5;
		const float2 prevFrac = prevSample - floor( prevSample );
		const float oneMinusX = 1.0 - prevFrac.x;
		const float bilinearWeights[4] = {
			oneMinusX - oneMinusX * prevFrac.y,
			prevFrac.x - prevFrac.x * prevFrac.y,
			oneMinusX * prevFrac.y,
			prevFrac.x * prevFrac.y
		};

		const float kSep = 1.37e-05f;
		const float kSepFovDiagonal = kSep * FrameParams.x * length( renderSize );
		float wDepth = 0.0;

		// Upstream's loop over the offsets (-1,-1), (-1,0), (0,-1), (0,0), written out because a
		// gather offset has to be a literal.
		const float4 g0 = MotionDepthAlpha.GatherBlue( PointClamp, prevUv, int2( -1, -1 ) );
		const float g0zw = min( g0.z, g0.w );
		wDepth += DepthClipWeight( min( min( g0.x, g0.y ), g0zw ), depth, kSepFovDiagonal ) * bilinearWeights[0];
		const float2 g1 = MotionDepthAlpha.GatherBlue( PointClamp, prevUv, int2( -1, 0 ) ).zw;
		wDepth += DepthClipWeight( min( min( g1.x, g1.y ), g0zw ), depth, kSepFovDiagonal ) * bilinearWeights[1];

		const float4 g2 = MotionDepthAlpha.GatherBlue( PointClamp, prevUv, int2( 0, -1 ) );
		const float g2zw = min( g2.z, g2.w );
		wDepth += DepthClipWeight( min( min( g2.x, g2.y ), g2zw ), depth, kSepFovDiagonal ) * bilinearWeights[2];
		const float2 g3 = MotionDepthAlpha.GatherBlue( PointClamp, prevUv, int2( 0, 0 ) ).zw;
		wDepth += DepthClipWeight( min( min( g3.x, g3.y ), g2zw ), depth, kSepFovDiagonal ) * bilinearWeights[3];

		depthClip = saturate( 1.0 - wDepth );
	}

	const uint prevLumaDiffPack = PrevLumaHistory.GatherRed( PointClamp, prevUv ).w;
	const float2 prevLumaDiff = float2( f16tof32( prevLumaDiffPack >> 16u ), f16tof32( prevLumaDiffPack & 0xFFFFu ) );

	bool enable = false;
	if( depthClip + FrameParams.z < 0.1 )
	{
		enable = all( prevUv >= 0.0 ) && all( prevUv <= 1.0 );
	}
	const float lumaDiff = lumaReference - prevLumaDiff.x;
	float2 currentLumaDiff = 0.0;
	if( enable )
	{
		currentLumaDiff.x = lumaReference;
		if( prevLumaDiff.y != 0.0 )
		{
			currentLumaDiff.y = ( sign( lumaDiff ) == sign( prevLumaDiff.y ) ) ? sign( lumaDiff ) * min( abs( prevLumaDiff.y ), abs( lumaDiff ) ) : prevLumaDiff.y;
		}
		else
		{
			currentLumaDiff.y = lumaDiff;
		}
	}

	alphaMask = floor( alphaMask ) + 0.5 * float( ( currentLumaDiff.x != 0.0 ) && ( abs( currentLumaDiff.y ) != abs( lumaDiff ) ) );
	LumaHistory[id.xy] = ( f32tof16( currentLumaDiff.x ) << 16u ) | f32tof16( currentLumaDiff.y );
	MotionDepthClipAlpha[id.xy] = float4( motion, depthClip, alphaMask );
}
