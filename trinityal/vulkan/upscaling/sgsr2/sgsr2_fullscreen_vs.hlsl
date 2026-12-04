// Copyright © 2026 CCP ehf.
// Port of Snapdragon Game Super Resolution 2 (BSD-3-Clause, see LICENSE in this directory).

// The 2-pass fragment variant's vertex shader: one triangle that covers the target. The pixel
// shaders work from SV_Position alone.

float4 main( float3 position : POSITION ) : SV_Position
{
	return float4( position.xy, 0.0, 1.0 );
}
