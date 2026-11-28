// Copyright © 2026 CCP ehf.

#include "../../../../../include/Carbon/System.fxh"
#include "../../../../../include/Carbon/SpaceScene/GpuParticles.fxh"

struct PerObjectVSData
{
    uint bufferSize;
} PerObjectVS;

RWStructuredBuffer<uint> DeadBuffer;
#if PLATFORM == PLATFORM_VULKAN
// On Vulkan a typed RWBuffer is a storage texel buffer, and the Adreno 740 driver fails to
// build a compute pipeline that does atomics on one (vkCreateComputePipelines returns
// VK_ERROR_UNKNOWN for PopulateDead). As a structured buffer the same memory is a plain storage
// buffer. Probe for prototype-android-shaders, 2026-11-28; other platforms are unchanged.
RWStructuredBuffer<int> ParticleCounters;
#else
RWBuffer<int> ParticleCounters;
#endif
RWStructuredBuffer<GpuParticleData> ParticleBuffer;


[numthreads( 1, 1, 1 )]
void ClearCounter()
{
    ParticleCounters[0] = 0;
}

#define POPULATE_DEAD_DIM 16

[numthreads( POPULATE_DEAD_DIM, POPULATE_DEAD_DIM, 1 )]
void PopulateDead( uint groupIndex : SV_GroupIndex )
{
    uint iterations = PerObjectVS.bufferSize / POPULATE_DEAD_DIM / POPULATE_DEAD_DIM;
    for( uint i = 0; i < iterations; ++i )
    {
        GpuParticleData particle = (GpuParticleData)0;
        particle.age = -1;
        ParticleBuffer[groupIndex + POPULATE_DEAD_DIM * POPULATE_DEAD_DIM * i] = particle;
        int index;
        InterlockedAdd( ParticleCounters[0], 1, index );
        DeadBuffer[index] = groupIndex + POPULATE_DEAD_DIM * POPULATE_DEAD_DIM * i;
    }

    GroupMemoryBarrierWithGroupSync();

    if( groupIndex == 0 )
    {
        for( uint i = iterations * POPULATE_DEAD_DIM * POPULATE_DEAD_DIM; i < PerObjectVS.bufferSize; ++i )
        {
            GpuParticleData particle = (GpuParticleData)0;
            particle.age = -1;
            ParticleBuffer[i] = particle;
            int index;
            InterlockedAdd( ParticleCounters[0], 1, index );
            DeadBuffer[index] = i;
        }
    }
}


technique Main
{
    pass p0
    {
        ComputeShader = compile cs_5_0 ClearCounter();
    }
    pass p1
    {
        ComputeShader = compile cs_5_0 PopulateDead();
    }
}
