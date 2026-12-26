// Copyright © 2026 CCP ehf.

cbuffer Globals: register(b0)
{
    float4 globalValue;
};

// The local constant buffer: the bytes that follow the group handle in the shader record.
[[vk::shader_record_ext]]
cbuffer Record: register(b1)
{
    float4 recordValue;
};

RWBuffer<float4> output: register(u0, space1);

[shader("raygeneration")]
void RayGen()
{
    output[0] = recordValue;
    output[1] = globalValue;
}
