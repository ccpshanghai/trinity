// Copyright © 2024 CCP ehf.

#include <algorithm>
#include "gtest/gtest.h"
#include "EffectCompilerMetal.h"
#include "EffectData.h"
#include "TesingUtils.h"


TEST( MetalConversion, TextureIndexingWorks )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const char* src = R"SRC(
Texture2D<float3> tex;

float4 vs(): SV_Position
{
	return float4( 0.0, 0.0, 0.0, 1.0 );
}

float4 ps(): SV_Target
{
	return float4( tex[int2( 0, 0 )], 1.0 );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();	
		pixelshader = compile ps_3_0 ps();
	}
}

)SRC";

	auto data = Compile<EffectCompilerMetal>( src );
	EXPECT_NE( data.techniques[0].passes[0].stages[1].source.find( "( ( tex ).read( (uint2)( int2( 0, 0 ) ) ) ).xyz" ), std::string::npos );
}

TEST( MetalConversion, AppliesPackedModifiersToCBuffers )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}
	const char* src = R"SRC(
cbuffer cb0: register( b3 )
{
	float3 Color;
	float Intensity;
}

float3 Fog;

float4 vs(): SV_Position
{
	return float4( 0.0, 0.0, 0.0, 1.0 );
}

float4 ps(): SV_Target
{
	return float4( Color + Fog, 1.0 );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();	
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";
	auto data = Compile<EffectCompilerMetal>( src );
	EXPECT_NE( data.techniques[0].passes[0].stages[1].source.find( "packed_float3 Color;" ), std::string::npos );
}

TEST( MetalConversion, AddsRowsToMatrixInitializers )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}
	const char* src = R"SRC(
float4 vs(): SV_Position
{
	return float4( 0.0, 0.0, 0.0, 1.0 );
}

Buffer<float3> Buff;

float4 ps(): SV_Target
{
	float3x3 m = { 
		1, 2, 3,
		4, 5, 6,
		7, 8, 9 };
	return float4( mul( m, Buff[0] ), 1.0 );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();	
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";
	auto data = Compile<EffectCompilerMetal>( src );
	// Transforms { 1, 2, 3, 4, 5, 6, 7, 8, 9 } into { { 1, 2, 3 }, { 4, 5, 6 }, { 7, 8, 9 } }
	EXPECT_NE( data.techniques[0].passes[0].stages[1].source.find( "{ 1, 2, 3 }" ), std::string::npos );
}

TEST( MetalConversion, AppliesPackedModifiersToRtLocalBuffers )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}


	const char* src = R"SRC(
struct HitInfo
{
    float visibility;
};


cbuffer cb0: register( b3 )
{
	float3 Color;
	float Intensity;
}

[shader("miss")]
void Miss(inout HitInfo payload)
{
	payload.visibility = Intensity;
}

technique t0
{
	library p0
	{
		MissShader = compile lib_6_3 Miss();
		payloadsize = 4;
	}
}
)SRC";

	auto data = Compile<EffectCompilerMetal>( src );
	EXPECT_NE( data.techniques[0].libraries[0].source.find( "packed_float3 Color;" ), std::string::npos );
}

TEST( MetalConversion, AllowBindlessResources )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const char* src = R"SRC(

Buffer<float4> HeapView_BufferFloat4[]
<
	bool IsHeapView = true;
>;

Texture2D<float4> HeapView_Texture2D[]
<
	bool IsHeapView = true;
>;

struct VSOut
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

VSOut vs( float4 pos : POSITION, float2 uv : TEXCOORD0 )
{
	VSOut output;
	output.position = pos;
	output.uv = uv;
	return output;
}

float4 ps( VSOut vsOut ): SV_Target
{
	return HeapView_Texture2D[0].Load( uint3( uint2( vsOut.uv ), 0 ) ) + HeapView_BufferFloat4[0][uint(vsOut.uv.x)];
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();	
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";

	ASSERT_TRUE( Compiles<EffectCompilerMetal>( src ) );
}

TEST( MetalConversion, AllowLocalBufferVars )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}
	const char* src = R"SRC(

Buffer<float4> HeapView_BufferFloat4[]
<
	bool IsHeapView = true;
>;

struct VSOut
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

VSOut vs( float4 pos : POSITION, float2 uv : TEXCOORD0 )
{
	VSOut output;
	output.position = pos;
	output.uv = uv;
	return output;
}

float4 ps( VSOut vsOut ): SV_Target
{
	Buffer<float4> buf = HeapView_BufferFloat4[0];
	return buf.Load( uint( vsOut.uv.x ) );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();	
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";

	ASSERT_TRUE( Compiles<EffectCompilerMetal>( src ) );
}


TEST( MetalConversion, AllowManySrvsUavs )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const char* src = R"SRC(

RWTexture2D<float4> Tex0;
Texture2D<float4> Tex1;
Texture2D<float4> Tex2;
Texture2D<float4> Tex3;
Texture2D<float4> Tex4;
Texture2D<float4> Tex5;
Texture2D<float4> Tex6;
Texture2D<float4> Tex7;
Texture2D<float4> Tex8;
Texture2D<float4> Tex9;

RWTexture2D<float4> Tex10;
Texture2D<float4> Tex11;
Texture2D<float4> Tex12;
Texture2D<float4> Tex13;
Texture2D<float4> Tex14;
Texture2D<float4> Tex15;
Texture2D<float4> Tex16;
Texture2D<float4> Tex17;
Texture2D<float4> Tex18;
Texture2D<float4> Tex19;

RWBuffer<float4> Buf20;
Buffer<float4> Buf21;
Buffer<float4> Buf22;
Buffer<float4> Buf23;
Buffer<float4> Buf24;
Buffer<float4> Buf25;
Buffer<float4> Buf26;
Buffer<float4> Buf27;
Buffer<float4> Buf28;
Buffer<float4> Buf29;


struct VSOut
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

VSOut vs( float4 pos : POSITION, float2 uv : TEXCOORD0 )
{
	VSOut output;
	output.position = pos;
	output.uv = uv;
	return output;
}

float4 ps( VSOut vsOut ): SV_Target
{
	float4 color = 0;
	color += Tex0[uint2( vsOut.uv )];
	color += Tex1.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex2.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex3.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex4.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex5.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex6.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex7.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex8.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex9.Load( uint3( uint2( vsOut.uv ), 0 ) );
	
	color += Tex10[uint2( vsOut.uv )];
	color += Tex11.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex12.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex13.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex14.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex15.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex16.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex17.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex18.Load( uint3( uint2( vsOut.uv ), 0 ) );
	color += Tex19.Load( uint3( uint2( vsOut.uv ), 0 ) );
	
	color += Buf20[0];
	color += Buf21[0];
	color += Buf22[0];
	color += Buf23[0];
	color += Buf24[0];
	color += Buf25[0];
	color += Buf26[0];
	color += Buf27[0];
	color += Buf28[0];
	color += Buf29[0];

	return color;
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();	
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";

	auto data = Compile<EffectCompilerMetal>( src );
	EXPECT_EQ( data.techniques[0].passes[0].stages[1].registerInputs.size(), 30 );
	EXPECT_EQ( data.techniques[0].passes[0].stages[1].textures.size(), 27 );
	EXPECT_EQ( data.techniques[0].passes[0].stages[1].uavs.size(), 3 );
	ASSERT_TRUE( Compiles<EffectCompilerMetal>( src ) );
}


TEST( MetalShaderPatching, CanHaveVertexID )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const char* src = R"SRC(

struct VSIn
{
	float4 position : POSITION;
};

struct VSOut
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

VSOut vs( VSIn input, uint vertexID : SV_VertexID )
{
	VSOut output;
	output.position = input.position;
	output.uv = float2( vertexID, 0 );
	return output;
}

float4 ps( VSOut vsOut ) : SV_Target
{
	return float4( 1, 0, 0, 1 );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();	
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";

	auto data = Compile<EffectCompilerMetal>( src );
	EXPECT_NE( data.techniques[0].passes[0].stages[0].source.find( "[[ vertex_id ]]" ), std::string::npos );
	EXPECT_NE( data.techniques[0].passes[0].stages[0].source.find( "[[ base_vertex ]]" ), std::string::npos );
}

TEST( MetalShaderPatching, CanHaveVertexIDWithIAInputs )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const char* src = R"SRC(

struct VSIn
{
	float4 position : POSITION;
	uint vertexID : SV_VertexID;
};

struct VSOut
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

VSOut vs( VSIn input )
{
	VSOut output;
	output.position = input.position;
	output.uv = float2( input.vertexID, 0 );
	return output;
}

float4 ps( VSOut vsOut ) : SV_Target
{
	return float4( 1, 0, 0, 1 );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();	
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";

	auto data = Compile<EffectCompilerMetal>( src );
	EXPECT_NE( data.techniques[0].passes[0].stages[0].source.find( "[[ vertex_id ]]" ), std::string::npos );
	EXPECT_NE( data.techniques[0].passes[0].stages[0].source.find( "[[ base_vertex ]]" ), std::string::npos );
}

TEST( MetalShaderPatching, CanHaveNestedStructs )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const char* src = R"SRC(

struct VSIn
{
	float4 position : POSITION;
};

struct VSInExtended
{
	VSIn base;
	float2 tex : TEXCOORD;
};

struct VSOut
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

VSOut vs( VSInExtended input )
{
	VSOut output;
	output.position = input.base.position;
	output.uv = input.tex;
	return output;
}

float4 ps( VSOut vsOut ) : SV_Target
{
	return float4( 1, 0, 0, 1 );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();	
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";

	ASSERT_TRUE( Compiles<EffectCompilerMetal>( src ) );
}

TEST( MetalShaderPatching, CanHaveNestedStructsWithSystemSemanticsWithIAInputs1 )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const char* src = R"SRC(

struct VSIn
{
	float4 position : POSITION;
	uint vertexID : SV_VertexID;
};

struct VSInExtended
{
	VSIn base;
	float2 tex : TEXCOORD;
};

struct VSOut
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
	float2 uv1 : TEXCOORD1;
};

VSOut vs( VSInExtended input )
{
	VSOut output;
	output.position = input.base.position;
	output.uv = input.tex;
	output.uv1 = float2( input.base.vertexID, 0 );
	return output;
}

float4 ps( VSOut vsOut ) : SV_Target
{
	return float4( 1, 0, 0, 1 );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();	
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";

	ASSERT_TRUE( Compiles<EffectCompilerMetal>( src ) );
}

TEST( MetalShaderPatching, CanHaveNestedStructsWithSystemSemanticsWithIAInputs2 )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const char* src = R"SRC(

struct VSIn
{
	float4 position : POSITION;
};

struct VSInExtended
{
	VSIn base;
	float2 tex : TEXCOORD;
	uint vertexID : SV_VertexID;
};

struct VSOut
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
	float2 uv1 : TEXCOORD1;
};

VSOut vs( VSInExtended input )
{
	VSOut output;
	output.position = input.base.position;
	output.uv = input.tex;
	output.uv1 = float2( input.vertexID, 0 );
	return output;
}

float4 ps( VSOut vsOut ) : SV_Target
{
	return float4( 1, 0, 0, 1 );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();	
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";

	ASSERT_TRUE( Compiles<EffectCompilerMetal>( src ) );
}

TEST( MetalShaderPatching, CanHaveInstanceID )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const char* src = R"SRC(

struct VSIn
{
	float4 position : POSITION;
};

struct VSOut
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

VSOut vs( VSIn input, uint instanceID : SV_InstanceID )
{
	VSOut output;
	output.position = input.position;
	output.uv = float2( instanceID, 0 );
	return output;
}

float4 ps( VSOut vsOut ) : SV_Target
{
	return float4( 1, 0, 0, 1 );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();	
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";

	auto data = Compile<EffectCompilerMetal>( src );
	EXPECT_NE( data.techniques[0].passes[0].stages[0].source.find( "[[ instance_id ]]" ), std::string::npos );
	EXPECT_NE( data.techniques[0].passes[0].stages[0].source.find( "[[ base_instance ]]" ), std::string::npos );
}

TEST( MetalShaderPatching, CanHaveInstanceIDWithIAInputs )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const char* src = R"SRC(

struct VSIn
{
	float4 position : POSITION;
	uint instanceID : SV_InstanceID;
};

struct VSOut
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

VSOut vs( VSIn input )
{
	VSOut output;
	output.position = input.position;
	output.uv = float2( input.instanceID, 0 );
	return output;
}

float4 ps( VSOut vsOut ) : SV_Target
{
	return float4( 1, 0, 0, 1 );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();	
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";

	auto data = Compile<EffectCompilerMetal>( src );
	EXPECT_NE( data.techniques[0].passes[0].stages[0].source.find( "[[ instance_id ]]" ), std::string::npos );
	EXPECT_NE( data.techniques[0].passes[0].stages[0].source.find( "[[ base_instance ]]" ), std::string::npos );
}

TEST( MetalShaderPatching, CanHaveSystemSemanticMixedParameterAndIAInputs )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const char* src = R"SRC(

struct VSIn
{
	float4 position : POSITION;
	uint instanceID : SV_InstanceID;
};

struct VSOut
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

VSOut vs( VSIn input, uint vertexID : SV_VertexID )
{
	VSOut output;
	output.position = input.position;
	output.uv = float2( input.instanceID, vertexID );
	return output;
}

float4 ps( VSOut vsOut ) : SV_Target
{
	return float4( 1, 0, 0, 1 );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();	
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";

	auto data = Compile<EffectCompilerMetal>( src );
	EXPECT_NE( data.techniques[0].passes[0].stages[0].source.find( "[[ vertex_id ]]" ), std::string::npos );
	EXPECT_NE( data.techniques[0].passes[0].stages[0].source.find( "[[ base_vertex ]]" ), std::string::npos );
	EXPECT_NE( data.techniques[0].passes[0].stages[0].source.find( "[[ instance_id ]]" ), std::string::npos );
	EXPECT_NE( data.techniques[0].passes[0].stages[0].source.find( "[[ base_instance ]]" ), std::string::npos );
}

// In a pixel shader SV_Position.w is the distance along the view in Direct3D and one over it in
// Metal. Effects read it as Direct3D has it: a particle that fades out near the camera faded out
// everywhere, and burning debris had no glow. The entry point has to turn it over before the
// effect's own function gets it, and leave a position without a w alone.
TEST( MetalConversion, ThePixelPositionsWIsADistanceAsInDirect3D )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const std::string before = R"SRC(
struct VSOut
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

VSOut vs( float4 pos : POSITION, float2 uv : TEXCOORD0 )
{
	VSOut output;
	output.position = pos;
	output.uv = uv;
	return output;
}
)SRC";
	const std::string after = R"SRC(
technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";
	const auto reciprocals = [&]( const char* ps, int stage ) {
		auto data = Compile<EffectCompilerMetal>( ( before + ps + after ).c_str() );
		const std::string source = data.techniques[0].passes[0].stages[stage].source;
		const std::string turnedOver = ").w ) = ( ( 1.000000 ) / (";
		int count = 0;
		for( size_t at = source.find( turnedOver ); at != std::string::npos; at = source.find( turnedOver, at + 1 ) )
		{
			++count;
		}
		return count;
	};

	const char* inAStruct = "float4 ps( VSOut vsOut ) : SV_Target { return vsOut.position.w; }";
	EXPECT_EQ( reciprocals( inAStruct, 1 ), 1 );
	EXPECT_EQ( reciprocals( inAStruct, 0 ), 0 ) << "the vertex shader's position is no pixel position";
	EXPECT_EQ( reciprocals( "float4 ps( float4 pos : SV_Position, float2 uv : TEXCOORD0 ) : SV_Target { return pos.w + uv.x; }", 1 ), 1 );
	EXPECT_EQ( reciprocals( "float4 ps( float2 pos : VPOS ) : SV_Target { return pos.x; }", 1 ), 0 );
}

// The only level of detail bias Metal has on every device is the shader's own
// (Tr2SamplerStateALMetal.mm), and the scene's bias for upscaling goes this way.
TEST( MetalConversion, SampleBiasReachesTheSampleCall )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const char* src = R"SRC(
Texture2D<float4> tex;
SamplerState sampl;
float SceneBias;

float4 vs( float4 pos : POSITION ) : SV_Position
{
	return pos;
}

float4 ps( float2 uv : TEXCOORD0 ) : SV_Target
{
	return tex.SampleBias( sampl, uv, SceneBias );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";

	const std::string source = Compile<EffectCompilerMetal>( src ).techniques[0].passes[0].stages[1].source;
	const size_t sample = source.find( ".sample(" );
	ASSERT_NE( sample, std::string::npos );
	const std::string call = source.substr( sample, source.find( ';', sample ) - sample );
	EXPECT_NE( call.find( "bias(" ), std::string::npos ) << call;
	EXPECT_NE( call.find( "SceneBias" ), std::string::npos ) << call;
}

// tex[int3( x, y, layer )] used to be taken apart twice: Metal then read position ( x, x ) of layer y.
TEST( MetalConversion, IndexingATextureArraySplitsTheLayerOnce )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const char* src = R"SRC(
Texture2DArray<float4> tex;
RWTexture2DArray<float4> result;

[numthreads( 1, 1, 1 )]
void cs( uint3 id : SV_DispatchThreadID )
{
	result[id] = tex[id];
}

technique t0
{
	pass p0
	{
		ComputeShader = compile cs_5_0 cs();
	}
}
)SRC";

	const auto data = Compile<EffectCompilerMetal>( src );
	std::string source;
	for( const auto& stage : data.techniques[0].passes[0].stages )
	{
		source += stage.source;
	}
	const size_t read = source.find( ".read(" );
	ASSERT_NE( read, std::string::npos ) << source;
	std::string call = source.substr( read, source.find( ';', read ) - read );
	call.erase( std::remove_if( call.begin(), call.end(), []( char c ) { return c == ' ' || c == '\n'; } ), call.end() );
	EXPECT_NE( call.find( "(id).xy,(id).z" ), std::string::npos ) << call;
	EXPECT_EQ( call.find( ".xy)" ), std::string::npos ) << call;
}

// A sampler state's MipMapLodBias was left out of the Metal code without a word: EVE's decals, stars
// and armour impacts lost theirs.
TEST( MetalConversion, ASamplerStatesBiasReachesTheSampleCall )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const std::string shaders = R"SRC(
Texture2D<float4> tex;
SamplerState sampl { MinFilter = Linear; MagFilter = Linear; MipFilter = Linear; AddressU = Wrap; AddressV = Wrap; STATE };
SamplerState plain { MinFilter = Linear; MagFilter = Linear; MipFilter = Linear; AddressU = Wrap; AddressV = Clamp; };

float4 Inner( Texture2D<float4> t, SamplerState s, float2 uv, float b )
{
	return t.SampleBias( s, uv, b );
}

float4 Outer( Texture2D<float4> t, SamplerState s, float2 uv )
{
	return Inner( t, s, uv, 0.5 ) + t.SampleLevel( s, uv, 1 ) + t.SampleGrad( s, uv, uv, uv );
}

float4 vs( float4 pos : POSITION ) : SV_Position
{
	return pos;
}

float4 ps( float2 uv : TEXCOORD0 ) : SV_Target
{
	return tex.Sample( sampl, uv ) + Outer( tex, sampl, uv ) + Outer( tex, plain, uv );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC";
	auto convert = [&]( const std::string& state ) {
		std::string src = shaders;
		src.replace( src.find( "STATE" ), 5, state );
		const auto data = Compile<EffectCompilerMetal>( src.c_str() );
		std::string source = data.techniques[0].passes[0].stages[1].source;
		source = source.substr( source.find( "constexpr sampler" ) );
		source.erase( std::remove_if( source.begin(), source.end(), []( char c ) { return isspace( c ); } ), source.end() );
		return source;
	};

	const std::string biased = convert( "MipMapLodBias = -0.75;" );
	EXPECT_NE( biased.find( "sample(sampl,uv,bias(-0.750000f))" ), std::string::npos ) << biased;
	EXPECT_NE( biased.find( "BiasedSampler(sampl,-0.750000f)" ), std::string::npos ) << biased;
	EXPECT_NE( biased.find( "bias((b)+((s).lodBias))" ), std::string::npos ) << biased;
	EXPECT_NE( biased.find( "level((1)+((s).lodBias))" ), std::string::npos ) << biased;
	EXPECT_NE( biased.find( "gradient2d((uv)*(exp2((s).lodBias)),(uv)*(exp2((s).lodBias)))" ), std::string::npos ) << biased;

	const std::string unbiased = convert( "" );
	EXPECT_EQ( unbiased.find( "odBias" ), std::string::npos ) << unbiased;
	EXPECT_EQ( unbiased.find( "BiasedSampler" ), std::string::npos ) << unbiased;
}

// Whatever a sampler state says has to change the Metal code. One that does not is one the
// conversion drops without a word, as it did MipMapLodBias.
TEST( MetalConversion, EverySamplerStateChangesTheCode )
{
	if( !g_metalCompilerAvailable )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto convert = []( const std::string& states ) {
		const std::string src = "Texture2D<float4> tex;\nSamplerState sampl { " + states + " };\n" + R"SRC(
float4 vs( float4 pos : POSITION ) : SV_Position { return pos; }
float4 ps( float2 uv : TEXCOORD0 ) : SV_Target { return tex.Sample( sampl, uv ); }
technique t0 { pass p0 { vertexshader = compile vs_3_0 vs(); pixelshader = compile ps_3_0 ps(); } }
)SRC";
		return std::string( Compile<EffectCompilerMetal>( src.c_str() ).techniques[0].passes[0].stages[1].source );
	};
	const std::string base = "MinFilter = Linear; MagFilter = Linear; MipFilter = Linear; AddressU = Border; AddressV = Border; AddressW = Border; ";
	const std::string unchanged = convert( base );
	// The later of two assignments to a state counts. SRGBTexture and IsDynamic are the engine's.
	for( const char* state : { "MinFilter = Point;", "MagFilter = Point;", "MipFilter = Point;", "MipFilter = None;", "AddressU = Wrap;", "AddressV = Clamp;", "AddressW = Mirror;", "BorderColor = float4( 1, 1, 1, 1 );", "MinLOD = 1;", "MaxMipLevel = 1;", "MaxLOD = 2;", "MipMapLodBias = 1;", "ComparisonFunc = Less;" } )
	{
		EXPECT_NE( convert( base + state ), unchanged ) << state;
	}
	EXPECT_NE( convert( base + "MinFilter = Anisotropic; MaxAnisotropy = 4;" ), convert( base + "MinFilter = Anisotropic; MaxAnisotropy = 8;" ) );
}
