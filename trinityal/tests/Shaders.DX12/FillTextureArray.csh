// Copyright © 2026 CCP ehf.

// Fills every texel of the bound mip level with one value; the group covers an 8x8 level.
cbuffer Constants: register(b1)
{
    float4 value;
};

RWTexture2DArray<float4> Output: register(u0);

[numthreads(8, 8, 1)]
void main( uint3 id : SV_DispatchThreadID )
{
    Output[id] = value;
}
