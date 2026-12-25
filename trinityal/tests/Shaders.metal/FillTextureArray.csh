// Copyright © 2026 CCP ehf.

#include "MetalDefines.h"
#include <metal_stdlib>
using namespace metal;

struct Constants
{
    float4 value;
};

// [numthreads(8, 8, 1)]
kernel void mainCS( constant Constants& c [[ CBUFFER(1) ]], texture2d_array<float, access::write> Output [[ UAVT(0) ]], uint3 id [[ thread_position_in_grid ]] )
{
    if( id.x < Output.get_width() && id.y < Output.get_height() )
    {
        Output.write( c.value, id.xy, id.z );
    }
}
