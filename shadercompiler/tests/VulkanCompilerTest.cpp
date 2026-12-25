// Copyright © 2026 CCP ehf.

#include "TesingUtils.h"
#include "EffectCompilerDX11.h"
#include "EffectCompilerVulkan.h"
#include "StringTable.h"
#include "trinityal/vulkan/Tr2ShaderBindingABIVulkan.h"

#include <algorithm>
#include <map>
#include <set>

extern StringTable g_stringTable;

// Un-gated on 2026-09-08: the SPIR-V back end is built on macOS now. What stays behind
// _WIN32 is the DX11 half only -- CompileDx11Reference asks EffectCompilerDX11 for a
// non-SPIR-V compile, which needs d3dcompiler.dll and which the macOS build answers with
// "DX11/DX12 compilation needs Windows" by design.

namespace
{
// The smallest effect that exercises a cbuffer, a texture and a sampler in both stages.
const char* SIMPLE_EFFECT = R"(
float4x4 WorldViewProj;
Texture2D DiffuseMap;
SamplerState DiffuseSampler { Filter = MIN_MAG_MIP_LINEAR; };

struct VS_IN { float4 pos : POSITION; float2 uv : TEXCOORD0; };
struct VS_OUT { float4 pos : SV_Position; float2 uv : TEXCOORD0; };

VS_OUT MainVS( VS_IN input )
{
	VS_OUT output;
	output.pos = mul( input.pos, WorldViewProj );
	output.uv = input.uv;
	return output;
}

float4 MainPS( VS_OUT input ) : SV_Target
{
	return DiffuseMap.Sample( DiffuseSampler, input.uv );
}

technique T0
{
	pass P0
	{
		VertexShader = compile vs_5_0 MainVS();
		PixelShader = compile ps_5_0 MainPS();
	}
}
)";

// One resource array, which AssignRegisters puts on a space of its own -- space1 for
// the first array, which is already the set the ABI wants. The baseline for the pair
// below: the rewrite must leave this alone rather than refuse it.
const char* ONE_RESOURCE_ARRAY_EFFECT = R"(
Texture2D DiffuseMaps[4];
SamplerState Samp { Filter = MIN_MAG_MIP_LINEAR; };

float4 MainPS( float2 uv : TEXCOORD0 ) : SV_Target
{
	return DiffuseMaps[0].Sample( Samp, uv );
}

technique T0 { pass P0 { PixelShader = compile ps_5_0 MainPS(); } }
)";

// Two resource arrays used by one stage. The space counter is seeded with 0, so the
// second array lands on space2 -- and space is the descriptor set, of which the ABI
// header has exactly two. Nothing downstream can express set 2: -fvk-t-shift's
// trailing "1" stops matching, so the shift silently does not apply and the AL builds
// set 1 while the module says set 2.
const char* TWO_RESOURCE_ARRAYS_EFFECT = R"(
Texture2D DiffuseMaps[4];
Texture2D NormalMaps[4];
SamplerState Samp { Filter = MIN_MAG_MIP_LINEAR; };

float4 MainPS( float2 uv : TEXCOORD0 ) : SV_Target
{
	return DiffuseMaps[0].Sample( Samp, uv ) + NormalMaps[0].Sample( Samp, uv );
}

technique T0 { pass P0 { PixelShader = compile ps_5_0 MainPS(); } }
)";

// A `static const` array beside ordinary globals -- the shape of 30 EVE effects (tonemapping,
// shadowdepth, downsample, ...). CreateGlobalsCB used to sweep the static into the generated
// `cbuffer Globals` with the rest; DXIL shrugged, DXC's SPIR-V back end warned "cbuffer member
// initializer ignored" and then emitted invalid SPIR-V (OpAccessChain out of bounds, or
// "reached non-composite type"). Item 9's whole failure class, in eleven lines.
const char* STATIC_CONST_ARRAY_EFFECT = R"(
static const float4 Colors[4] = { float4( 1, 0, 0, 1 ), float4( 0, 1, 0, 1 ), float4( 0, 0, 1, 1 ), float4( 1, 1, 1, 1 ) };
float Brightness;
float3 Tint;
float Which;

float4 MainPS( float2 uv : TEXCOORD0 ) : SV_Target
{
	return Colors[int( Which )] * Brightness + float4( Tint, 0 );
}

technique T0 { pass P0 { PixelShader = compile ps_5_0 MainPS(); } }
)";

// Globals with HLSL initialisers, the way every EVE effect declares its tunables. Whether the
// compiled stage carries them is the whole difference between a tonemapper with a curve and
// one that divides zero by zero.
const char* DEFAULTED_GLOBALS_EFFECT = R"(
float Brightness < string Group = "Test"; > = 0.75;
float3 Tint = { 0.25, 0.5, 1.0 };
float Weights[3] = { 2, 4, 8 };
int Mode = 3;

float4 MainPS( float2 uv : TEXCOORD0 ) : SV_Target
{
	return float4( Tint * Brightness, Weights[int( uv.x * 2 )] + Mode );
}

technique T0 { pass P0 { PixelShader = compile ps_5_0 MainPS(); } }
)";

// Storage images of every kind the compiler tells apart: float vectors and scalars, an integer
// vector, and the scalar integers Interlocked functions work on -- as a texture and as a buffer.
const char* STORAGE_IMAGES_EFFECT = R"(
RWTexture2DArray<float4> Colour;
RWTexture2D<float> Depth;
RWTexture2D<uint2> Pairs;
RWTexture2D<uint> Counter;
RWBuffer<uint> Total;

[numthreads( 8, 8, 1 )]
void MainCS( uint3 id : SV_DispatchThreadID )
{
	uint previous;
	InterlockedAdd( Counter[id.xy], 1, previous );
	InterlockedAdd( Total[0], 1 );
	Colour[id] = float4( 1, 2, 3, 4 );
	Depth[id.xy] = Depth[id.xy] + 1;
	Pairs[id.xy] = uint2( previous, 0 );
}

technique T0 { pass P0 { ComputeShader = compile cs_5_0 MainCS(); } }
)";

EffectData CompileSpirv( const char* src )
{
	EffectCompilerDX11 compiler;
	[&] { ASSERT_TRUE( compiler.Create() ); }();
	EffectData data;
	bool compiled = compiler.CompileEffect( src + 1, strlen( src ), {},
		data, { "6_0", true, false, true }, nullptr );
	g_messages.Flush();
	[compiled] { ASSERT_TRUE( compiled ); }();
	return data;
}

// CompileSpirv asserts success. This one reports it, for the cases where refusing to
// compile is the correct answer.
bool TryCompileSpirv( const char* src )
{
	EffectCompilerDX11 compiler;
	[&] { ASSERT_TRUE( compiler.Create() ); }();
	EffectData data;
	bool compiled = compiler.CompileEffect( src + 1, strlen( src ), {},
		data, { "6_0", true, false, true }, nullptr );
	g_messages.Flush();
	return compiled;
}

#if _WIN32
EffectData CompileDx11Reference( const char* src )
{
	EffectCompilerDX11 compiler;
	[&] { ASSERT_TRUE( compiler.Create() ); }();
	EffectData data;
	bool compiled = compiler.CompileEffect( src + 1, strlen( src ), {},
		data, { "5_1", true, false }, nullptr );
	g_messages.Flush();
	[compiled] { ASSERT_TRUE( compiled ); }();
	return data;
}
#endif

const uint32_t* ShaderWords( const StageInput& stage, size_t& wordCount )
{
	const char* bytes = g_stringTable.GetString( stage.shaderDataStr );
	wordCount = stage.shaderSize / 4;
	return reinterpret_cast<const uint32_t*>( bytes );
}

struct Decoration
{
	uint32_t set = ~0u;
	uint32_t binding = ~0u;
};

std::map<uint32_t, Decoration> ScanDecorations( const uint32_t* words, size_t wordCount )
{
	std::map<uint32_t, Decoration> byId;
	size_t i = 5;
	while( i < wordCount )
	{
		uint32_t opcode = words[i] & 0xFFFF;
		uint32_t length = words[i] >> 16;
		if( opcode == 71 && length == 4 )
		{
			if( words[i + 2] == 33 )
			{
				byId[words[i + 1]].binding = words[i + 3];
			}
			if( words[i + 2] == 34 )
			{
				byId[words[i + 1]].set = words[i + 3];
			}
		}
		i += std::max<size_t>( length, 1u );
	}
	return byId;
}

// Every register input a stage declares must appear in the module on the set and
// binding the ABI header computes for it. Nothing else in the pipeline can recover
// from a mismatch here, because both sides derive their numbers independently.
void ExpectStageObeysTheAbi( const StageInput& stage )
{
	using namespace Tr2VulkanBindingABI;

	uint32_t shaderType = uint32_t( stage.type );
	size_t wordCount = 0;
	const uint32_t* words = ShaderWords( stage, wordCount );
	auto decorations = ScanDecorations( words, wordCount );

	std::set<std::pair<uint32_t, uint32_t>> present;
	for( auto& d : decorations )
	{
		if( d.second.set != ~0u && d.second.binding != ~0u )
		{
			present.insert( { d.second.set, d.second.binding } );
		}
	}

	for( auto& ri : stage.registerInputs )
	{
		uint32_t expectedSet = DescriptorSetIndex( uint32_t( ri.registerType.Packed() ) );
		uint32_t expectedBinding = BindingNumber( uint32_t( ri.registerType.Packed() ), ri.registerIndex, shaderType );
		EXPECT_TRUE( present.count( { expectedSet, expectedBinding } ) )
			<< "register type " << int( ri.registerType.Packed() ) << " index " << ri.registerIndex
			<< " declared space " << int( ri.registerSpace )
			<< " expected set " << expectedSet << " binding " << expectedBinding;
	}
}
}

// The reflected constant of that name, or null.
const Constant* FindConstant( const StageData& stage, const char* name )
{
	for( auto& constant : stage.constants )
	{
		if( strcmp( g_stringTable.GetString( constant.name ), name ) == 0 )
		{
			return &constant;
		}
	}
	return nullptr;
}

float DefaultAt( const StageData& stage, const Constant& constant, size_t index = 0 )
{
	float value = 0.0f;
	if( constant.offset + ( index + 1 ) * sizeof( float ) > stage.defaultValues.size() )
	{
		ADD_FAILURE() << g_stringTable.GetString( constant.name ) << ": the defaults block ends before this element";
		return value;
	}
	memcpy( &value, &stage.defaultValues[constant.offset + index * sizeof( float )], sizeof( float ) );
	return value;
}

TEST( VulkanCompiler, TheInitialisersOfGlobalsBecomeTheStagesDefaultValues )
{
	EffectData data = CompileSpirv( DEFAULTED_GLOBALS_EFFECT );
	ASSERT_EQ( data.techniques.size(), 1u );
	auto& stage = data.techniques[0].passes[0].stages[0];
	ASSERT_FALSE( stage.defaultValues.empty() ) << "dxc's reflection has no DefaultValue; the AST initialisers must be evaluated instead";

	const Constant* brightness = FindConstant( stage, "Brightness" );
	ASSERT_NE( brightness, nullptr );
	EXPECT_FLOAT_EQ( 0.75f, DefaultAt( stage, *brightness ) );

	const Constant* tint = FindConstant( stage, "Tint" );
	ASSERT_NE( tint, nullptr );
	EXPECT_FLOAT_EQ( 0.25f, DefaultAt( stage, *tint, 0 ) );
	EXPECT_FLOAT_EQ( 0.5f, DefaultAt( stage, *tint, 1 ) );
	EXPECT_FLOAT_EQ( 1.0f, DefaultAt( stage, *tint, 2 ) );

	// An array: D3D lays each element on its own 16-byte row.
	const Constant* weights = FindConstant( stage, "Weights" );
	ASSERT_NE( weights, nullptr );
	EXPECT_FLOAT_EQ( 2.0f, DefaultAt( stage, *weights, 0 ) );
	EXPECT_FLOAT_EQ( 4.0f, DefaultAt( stage, *weights, 4 ) );
	EXPECT_FLOAT_EQ( 8.0f, DefaultAt( stage, *weights, 8 ) );

	const Constant* mode = FindConstant( stage, "Mode" );
	ASSERT_NE( mode, nullptr );
	int32_t modeValue = 0;
	memcpy( &modeValue, &stage.defaultValues[mode->offset], sizeof( modeValue ) );
	EXPECT_EQ( 3, modeValue );
}

TEST( VulkanCompiler, AStaticConstArrayStaysOutOfTheGlobalsCbuffer )
{
	// Compiling at all is the assertion: before the fix this effect was refused with DXC's
	// "generated SPIR-V is invalid". The module is then checked for its magic like the others.
	EffectData data = CompileSpirv( STATIC_CONST_ARRAY_EFFECT );
	ASSERT_EQ( data.techniques.size(), 1u );
	auto& stages = data.techniques[0].passes[0].stages;
	ASSERT_EQ( stages.size(), 1u );
	size_t wordCount = 0;
	const uint32_t* words = ShaderWords( stages[0], wordCount );
	ASSERT_GE( wordCount, 5u );
	EXPECT_EQ( words[0], 0x07230203u );
}

TEST( VulkanCompiler, EmitsSpirvForEveryStage )
{
	EffectData data = CompileSpirv( SIMPLE_EFFECT );
	ASSERT_EQ( data.techniques.size(), 1u );
	ASSERT_EQ( data.techniques[0].passes.size(), 1u );
	auto& stages = data.techniques[0].passes[0].stages;
	ASSERT_EQ( stages.size(), 2u );
	for( auto& stage : stages )
	{
		size_t wordCount = 0;
		const uint32_t* words = ShaderWords( stage, wordCount );
		ASSERT_GE( wordCount, 5u );
		EXPECT_EQ( words[0], 0x07230203u );      // SPIR-V magic
		EXPECT_EQ( words[1], 0x00010300u );      // SPIR-V 1.3: the Adreno 740 fails on 1.4 and later
	}
}

#if _WIN32
// The only test here that needs a second back end to compare against: it asserts the
// SPIR-V path's reflection agrees with the DX11 path's, and the DX11 path is Windows-only.
// Its Vulkan-side numbers are absolute, not relative, so a macOS run would still be worth
// having -- but not at the price of asserting a fact about a compiler that is not there.
TEST( VulkanCompiler, ReflectionSurvivesTheBackendSwap )
{
	EffectData data = CompileSpirv( SIMPLE_EFFECT );
	EffectData dx11Data = CompileDx11Reference( SIMPLE_EFFECT );
	auto& ps = data.techniques[0].passes[0].stages[1];
	auto& dx11Ps = dx11Data.techniques[0].passes[0].stages[1];
	EXPECT_EQ( ps.type, PIXEL_STAGE );
	// The DX11 pass path produces the same counts for this source when static samplers are not collected.
	EXPECT_EQ( ps.registerInputs.size(), 2u );
	EXPECT_EQ( ps.registerInputs.size(), dx11Ps.registerInputs.size() );
	EXPECT_EQ( ps.textures.size(), 1u );
	EXPECT_EQ( ps.textures.size(), dx11Ps.textures.size() );
	EXPECT_EQ( ps.samplers.size(), 1u );
	EXPECT_EQ( ps.samplers.size(), dx11Ps.samplers.size() );
	ASSERT_EQ( ps.constants.size(), 0u ); // WorldViewProj is vs-only
	auto& vs = data.techniques[0].passes[0].stages[0];
	auto& dx11Vs = dx11Data.techniques[0].passes[0].stages[0];
	ASSERT_EQ( vs.constants.size(), 1u );
	EXPECT_EQ( vs.constants.size(), dx11Vs.constants.size() );
	EXPECT_STREQ( g_stringTable.GetString( vs.constants[0].name ), "WorldViewProj" );
	EXPECT_EQ( vs.pipelineInputs.size(), 2u ); // POSITION + TEXCOORD
	EXPECT_EQ( vs.pipelineInputs.size(), dx11Vs.pipelineInputs.size() );
}
#endif

TEST( VulkanCompiler, BindingsObeyTheABIHeader )
{
	EffectData data = CompileSpirv( SIMPLE_EFFECT );
	for( auto& stage : data.techniques[0].passes[0].stages )
	{
		ExpectStageObeysTheAbi( stage );
	}
}

TEST( VulkanCompiler, TheVulkanCompilerSetsThePlatformDefine )
{
	const char* src = R"(
float4 MainPS() : SV_Target
{
#if PLATFORM == 20
	return float4( 0, 0, 0, 0 );
#else
#error wrong platform
#endif
}

technique T0 { pass P0 { PixelShader = compile ps_5_0 MainPS(); } }
)";
	EffectData data = Compile<EffectCompilerVulkan>( src );
	auto& ps = data.techniques[0].passes[0].stages[0];
	size_t wordCount = 0;
	const uint32_t* words = ShaderWords( ps, wordCount );
	EXPECT_EQ( words[0], 0x07230203u );
}

TEST( VulkanCompiler, AResourceArrayLandsInTheResourceDescriptorSet )
{
	EffectData data = CompileSpirv( ONE_RESOURCE_ARRAY_EFFECT );
	auto& stages = data.techniques[0].passes[0].stages;
	ASSERT_EQ( stages.size(), 1u );
	auto& ps = stages[0];
	// AssignRegisters puts the array on a space of its own, which for the first array
	// is space1 -- already the resource set. It has to be left there, not refused.
	ASSERT_EQ( ps.registerInputs.size(), 2u );
	for( auto& ri : ps.registerInputs )
	{
		EXPECT_EQ( int( ri.registerSpace ), int( Tr2VulkanBindingABI::DESCRIPTOR_SET_RESOURCES ) )
			<< "register type " << int( ri.registerType.Packed() ) << " index " << ri.registerIndex;
	}
	ExpectStageObeysTheAbi( ps );
}

TEST( VulkanCompiler, ASecondResourceArrayIsRefusedRatherThanMisbound )
{
	// The second array is assigned space2, which the ABI has no descriptor set for.
	// It used to pass straight through: -fvk-t-shift names space 1 and nothing else,
	// so the shift did not apply and the module declared set 2 while the AL built
	// set 1 -- a wrong binding with no diagnostic on any side.
	testing::internal::CaptureStdout();
	bool compiled = TryCompileSpirv( TWO_RESOURCE_ARRAYS_EFFECT );
	std::string output = testing::internal::GetCapturedStdout();

	EXPECT_FALSE( compiled );
	EXPECT_NE( output.find( "NormalMaps" ), std::string::npos ) << output;
	EXPECT_NE( output.find( "register space 2" ), std::string::npos ) << output;
}

TEST( VulkanCompiler, StorageImagesNameNoFormatUnlessAtomicsNeedOne )
{
	EffectData data = CompileSpirv( STORAGE_IMAGES_EFFECT );
	ASSERT_EQ( data.techniques[0].passes[0].stages.size(), 1u );
	size_t wordCount = 0;
	const uint32_t* words = ShaderWords( data.techniques[0].passes[0].stages[0], wordCount );

	// OpTypeImage: result, sampled type, dim, depth, arrayed, multisampled, sampled (2 = storage), format.
	const uint32_t OP_TYPE_IMAGE = 25, UNKNOWN = 0, R32UI = 33;
	std::map<uint32_t, int> formats;
	for( size_t i = 5; i < wordCount; i += std::max<size_t>( words[i] >> 16, 1u ) )
	{
		if( ( words[i] & 0xFFFF ) == OP_TYPE_IMAGE && words[i + 7] == 2 )
		{
			++formats[words[i + 8]];
		}
	}
	// Colour, Depth and Pairs have none. Counter and Total keep the one their atomics need.
	EXPECT_EQ( formats[UNKNOWN], 3 );
	EXPECT_EQ( formats[R32UI], 2 );
	EXPECT_EQ( formats.size(), 2u );
}

// In a pixel shader SV_Position.w is the distance along the view in Direct3D and one over it in
// Vulkan. Effects read it as Direct3D has it: a particle that fades out near the camera faded out
// everywhere, and burning debris had no glow. The module has to turn it over after reading it.
TEST( VulkanCompiler, ThePixelPositionsWIsADistanceAsInDirect3D )
{
	EffectData data = CompileSpirv( R"(
struct Interpolants { float4 position : SV_Position; };

Interpolants VSMain( float3 position : POSITION )
{
	Interpolants o;
	o.position = float4( position, 4 );
	return o;
}

float4 PSMain( Interpolants input ) : SV_Target
{
	return input.position.w;
}

technique Main
{
	pass P0
	{
		VertexShader = compile vs_5_0 VSMain();
		PixelShader = compile ps_5_0 PSMain();
	}
}
)" );
	const auto& stages = data.techniques[0].passes[0].stages;
	ASSERT_EQ( stages.size(), 2u );
	size_t wordCount = 0;
	const uint32_t* words = ShaderWords( stages[1], wordCount );

	// OpConstant: type, result, value. OpFDiv: type, result, numerator, denominator.
	const uint32_t OP_CONSTANT = 43, OP_F_DIV = 136, ONE = 0x3f800000;
	std::set<uint32_t> ones;
	int reciprocals = 0;
	for( size_t i = 5; i < wordCount; i += std::max<size_t>( words[i] >> 16, 1u ) )
	{
		if( ( words[i] & 0xFFFF ) == OP_CONSTANT && words[i + 3] == ONE )
		{
			ones.insert( words[i + 2] );
		}
		if( ( words[i] & 0xFFFF ) == OP_F_DIV && ones.count( words[i + 3] ) )
		{
			++reciprocals;
		}
	}
	EXPECT_EQ( reciprocals, 1 );
}
