// Copyright © 2026 CCP ehf.
// Port of Snapdragon Game Super Resolution 2 (BSD-3-Clause, see LICENSE in this directory).

// 2-pass fragment variant, convert pass, at render size: the depth clip of the 4x4 depth block
// around the pixel and the pixel's motion, from the velocity map or reprojected through the
// nearest depth.

#include "sgsr2_common.hlsli"

Texture2D<float> InputDepth : register( t0, space1 );
Texture2D<float4> InputVelocity : register( t1, space1 );

float4 main( float4 position : SV_Position ) : SV_Target0
{
	const float2 renderSize = RenderSizeAndRcp.xy;
	const float2 renderSizeRcp = RenderSizeAndRcp.zw;
	const float2 texCoord = position.xy * renderSizeRcp;
	const int2 inputPos = int2( position.xy );
	const float2 gatherCoord = texCoord - 0.5 * renderSizeRcp;

	const float4 btmLeft = Sgsr2StandardDepth4( InputDepth.GatherRed( PointClamp, gatherCoord ) );
	const float4 btmRight = Sgsr2StandardDepth4( InputDepth.GatherRed( PointClamp, gatherCoord + float2( renderSizeRcp.x * 2.0, 0.0 ) ) );
	const float4 topLeft = Sgsr2StandardDepth4( InputDepth.GatherRed( PointClamp, gatherCoord + float2( 0.0, renderSizeRcp.y * 2.0 ) ) );
	const float4 topRight = Sgsr2StandardDepth4( InputDepth.GatherRed( PointClamp, gatherCoord + renderSizeRcp * 2.0 ) );
	const float maxC = min( min( min( btmLeft.z, btmRight.w ), topLeft.y ), topRight.x );
	const float btmLeft4 = min( min( min( btmLeft.y, btmLeft.x ), btmLeft.z ), btmLeft.w );
	const float btmLeftMax9 = min( topLeft.x, min( min( maxC, btmLeft4 ), btmRight.x ) );

	float depthClip = 0.0;
	if( maxC < 1.0 - 1.0e-05f )
	{
		const float btmRight4 = min( min( min( btmRight.y, btmRight.x ), btmRight.z ), btmRight.w );
		const float topLeft4 = min( min( min( topLeft.y, topLeft.x ), topLeft.z ), topLeft.w );
		const float topRight4 = min( min( min( topRight.y, topRight.x ), topRight.z ), topRight.w );

		const float kSep = 1.37e-05f;
		const float kSepFovDiagonal = kSep * FrameParams.x * length( renderSize );
		const float depthSep = kSepFovDiagonal * ( 1.0 - maxC );
		float wDepth = 0.0;
		wDepth += saturate( depthSep / ( abs( maxC - btmLeft4 ) + SGSR2_EPSILON ) );
		wDepth += saturate( depthSep / ( abs( maxC - btmRight4 ) + SGSR2_EPSILON ) );
		wDepth += saturate( depthSep / ( abs( maxC - topLeft4 ) + SGSR2_EPSILON ) );
		wDepth += saturate( depthSep / ( abs( maxC - topRight4 ) + SGSR2_EPSILON ) );
		depthClip = saturate( 1.0 - wDepth * 0.25 );
	}

	const float2 motion = Sgsr2Motion( InputVelocity.Load( int3( inputPos, 0 ) ).xy, texCoord, btmLeftMax9 );
	return float4( motion, depthClip, 0.0 );
}
