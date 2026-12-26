// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "WithValidRenderContextFixture.h"

#include <algorithm>

#if TRINITY_PLATFORM_SUPPORTS_COMPUTE

struct Compute : public WithValidRenderContext
{
};

using namespace Tr2RenderContextEnum;

// The Metal AL's buffer slot IS the register index -- one shared namespace, and
// production's EffectCompilerMetal assigns absolute slots the same way, so the
// runtime offsets cannot change (they broke here once: SRV/UAV 0 are the same
// slot, the April-2025 register reallocation zeroed the offsets but never
// updated these tests). Slots 0-3 are vertex streams and 4-23 constant buffers;
// Shaders.metal/MetalDefines.h already declares SRV(i) at buffer(4+i) and
// UAV(i) at buffer(24+i), so the Metal arm pins the compute registers to those
// slots. Identity on every other backend. (The fork's fix, re-applied after
// upstream #90 moved these tests from resource sets to SetSrv/SetUav.)
#if ( TRINITY_PLATFORM == TRINITY_METAL )
#define METAL_COMPUTE_SRV_REGISTER( i ) ( 4 + ( i ) )
#define METAL_COMPUTE_UAV_REGISTER( i ) ( 24 + ( i ) )
#else
#define METAL_COMPUTE_SRV_REGISTER( i ) ( i )
#define METAL_COMPUTE_UAV_REGISTER( i ) ( i )
#endif

TEST_F( Compute, CanReadCSResult )
{
	ENSURE_GPU_OR_SKIP
	uint8_t vsBytecode[] = {
#include INCLUDE_SHADER_CODE( OutputVector.cs )
	};

	auto signature = Tr2ShaderSignatureAL()
						 .Add( Tr2ShaderRegisterAL::UAV_BUFFER, METAL_COMPUTE_UAV_REGISTER( 0 ) )
						 .Add( Tr2ShaderThreadGroupSizeAL( 1, 1, 1 ) );
	Tr2ShaderAL cs;
	ASSERT_HRESULT_SUCCEEDED( cs.Create( COMPUTE_SHADER, vsBytecode, signature, "", *renderContext ) );

	Tr2ShaderAL shaders[] = { cs };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 1, *renderContext ) );

	Tr2BufferAL output;
	ASSERT_HRESULT_SUCCEEDED( output.Create( PIXEL_FORMAT_R32G32B32A32_FLOAT, 1, Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::READ, nullptr, *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( Tr2RenderContextEnum::COMPUTE_SHADER, METAL_COMPUTE_UAV_REGISTER( 0 ), output ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->RunComputeShader( 1, 1, 1 ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->ResetResourceBindings() );

	const float* data;
	ASSERT_HRESULT_SUCCEEDED( output.MapForReading( data, *renderContext ) );

	EXPECT_EQ( 1.0f, data[0] );
	EXPECT_EQ( 2.0f, data[1] );
	EXPECT_EQ( 3.0f, data[2] );
	EXPECT_EQ( 4.0f, data[3] );
	output.UnmapForReading( *renderContext );
}


TEST_F( Compute, CanAddInCS )
{
	ENSURE_GPU_OR_SKIP
	uint8_t vsBytecode[] = {
#include INCLUDE_SHADER_CODE( AddVectors.cs )
	};

	auto signature = Tr2ShaderSignatureAL()
						 .Add( Tr2ShaderRegisterAL::UAV_BUFFER, METAL_COMPUTE_UAV_REGISTER( 0 ) )
						 .Add( Tr2ShaderRegisterAL::SRV_BUFFER, METAL_COMPUTE_SRV_REGISTER( 0 ) )
						 .Add( Tr2ShaderRegisterAL::SRV_BUFFER, METAL_COMPUTE_SRV_REGISTER( 1 ) )
						 .Add( Tr2ShaderThreadGroupSizeAL( 1, 1, 1 ) );

	Tr2ShaderAL cs;
	ASSERT_HRESULT_SUCCEEDED( cs.Create( COMPUTE_SHADER, vsBytecode, signature, "", *renderContext ) );

	Tr2ShaderAL shaders[] = { cs };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 1, *renderContext ) );

	float data1[] = { 1.f, 2.f, 3.f, 4.f };
	float data2[] = { 100.f, 200.f, 300.f, 400.f };

	Tr2BufferAL arg1;
	ASSERT_HRESULT_SUCCEEDED( arg1.Create( PIXEL_FORMAT_R32G32B32A32_FLOAT, 1, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, data1, *renderContext ) );
	Tr2BufferAL arg2;
	ASSERT_HRESULT_SUCCEEDED( arg2.Create( PIXEL_FORMAT_R32G32B32A32_FLOAT, 1, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, data2, *renderContext ) );

	Tr2BufferAL output;
	ASSERT_HRESULT_SUCCEEDED( output.Create( PIXEL_FORMAT_R32G32B32A32_FLOAT, 1, Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::READ, nullptr, *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::COMPUTE_SHADER, METAL_COMPUTE_SRV_REGISTER( 0 ), arg1 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::COMPUTE_SHADER, METAL_COMPUTE_SRV_REGISTER( 1 ), arg2 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( Tr2RenderContextEnum::COMPUTE_SHADER, METAL_COMPUTE_UAV_REGISTER( 0 ), output ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->RunComputeShader( 1, 1, 1 ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->ResetResourceBindings() );

	const float* data;
	ASSERT_HRESULT_SUCCEEDED( output.MapForReading( data, *renderContext ) );

	EXPECT_EQ( 101.0f, data[0] );
	EXPECT_EQ( 202.0f, data[1] );
	EXPECT_EQ( 303.0f, data[2] );
	EXPECT_EQ( 404.0f, data[3] );
	output.UnmapForReading( *renderContext );
}


TEST_F( Compute, CanAddConstantInCS )
{
	ENSURE_GPU_OR_SKIP
	uint8_t vsBytecode[] = {
#include INCLUDE_SHADER_CODE( AddConstantToBuffer.cs )
	};

	auto signature = Tr2ShaderSignatureAL()
						 .Add( Tr2ShaderRegisterAL::UAV_BUFFER, METAL_COMPUTE_UAV_REGISTER( 0 ) )
						 .Add( Tr2ShaderRegisterAL::SRV_BUFFER, METAL_COMPUTE_SRV_REGISTER( 0 ) )
						 .Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 1 )
						 .Add( Tr2ShaderThreadGroupSizeAL( 1, 1, 1 ) );

	Tr2ShaderAL cs;
	ASSERT_HRESULT_SUCCEEDED( cs.Create( COMPUTE_SHADER, vsBytecode, signature, "", *renderContext ) );

	Tr2ShaderAL shaders[] = { cs };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 1, *renderContext ) );

	float data1[] = { 1.f, 2.f, 3.f, 4.f };
	float data2[] = { 100.f, 200.f, 300.f, 400.f };

	Tr2BufferAL arg1;
	ASSERT_HRESULT_SUCCEEDED( arg1.Create( PIXEL_FORMAT_R32G32B32A32_FLOAT, 1, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, data1, *renderContext ) );
	Tr2ConstantBufferAL arg2;
	ASSERT_HRESULT_SUCCEEDED( arg2.Create( sizeof( data2 ), *renderContext ) );
	float* data;
	ASSERT_HRESULT_SUCCEEDED( arg2.Lock( (void**)&data, *renderContext ) );
	memcpy( data, data2, sizeof( data2 ) );
	ASSERT_HRESULT_SUCCEEDED( arg2.Unlock( *renderContext ) );

	Tr2BufferAL output;
	ASSERT_HRESULT_SUCCEEDED( output.Create( PIXEL_FORMAT_R32G32B32A32_FLOAT, 1, Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::READ, nullptr, *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::COMPUTE_SHADER, METAL_COMPUTE_SRV_REGISTER( 0 ), arg1 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( Tr2RenderContextEnum::COMPUTE_SHADER, METAL_COMPUTE_UAV_REGISTER( 0 ), output ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( arg2, COMPUTE_SHADER, 1 ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->RunComputeShader( 1, 1, 1 ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->ResetResourceBindings() );

	const float* readData = nullptr;
	ASSERT_HRESULT_SUCCEEDED( output.MapForReading( readData, *renderContext ) );

	EXPECT_EQ( 101.0f, readData[0] );
	EXPECT_EQ( 202.0f, readData[1] );
	EXPECT_EQ( 303.0f, readData[2] );
	EXPECT_EQ( 404.0f, readData[3] );
	output.UnmapForReading( *renderContext );
}


TEST_F( Compute, CanRead2DTextureInCS )
{
	ENSURE_GPU_OR_SKIP
	uint8_t vsBytecode[] = {
#include INCLUDE_SHADER_CODE( SampleTexture.cs )
	};

	auto signature = Tr2ShaderSignatureAL()
						 .Add( Tr2ShaderRegisterAL::UAV_BUFFER, METAL_COMPUTE_UAV_REGISTER( 0 ) )
						 .Add( Tr2ShaderRegisterAL::SRV_TEXTURE2D, 0 )
						 .Add( Tr2ShaderRegisterAL::SAMPLER, 0 )
						 .Add( Tr2ShaderThreadGroupSizeAL( 1, 1, 1 ) );

	Tr2ShaderAL cs;
	ASSERT_HRESULT_SUCCEEDED( cs.Create( COMPUTE_SHADER, vsBytecode, signature, "", *renderContext ) );
	Tr2ShaderAL shaders[] = { cs };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 1, *renderContext ) );

	// 1, 2, 3, 4 and 100 as half floats: a device need not filter 32-bit ones, and the S23 does not.
	uint16_t data1[] = { 0x3c00, 0x4000, 0x4200, 0x4400 };
	uint16_t data2[] = { 0x5640 };

	Tr2SubresourceData texData[2];
	texData[0].m_sysMem = data1;
	texData[0].m_sysMemPitch = 2 * sizeof( uint16_t );
	texData[0].m_sysMemSlicePitch = sizeof( data1 );
	texData[1].m_sysMem = data2;
	texData[1].m_sysMemPitch = sizeof( uint16_t );
	texData[1].m_sysMemSlicePitch = sizeof( data2 );


	Tr2TextureAL input;
	ASSERT_HRESULT_SUCCEEDED( input.Create( Tr2BitmapDimensions( 2, 2, 2, PIXEL_FORMAT_R16_FLOAT ), Tr2GpuUsage::SHADER_RESOURCE, texData, *renderContext ) );

	float border[4] = { 0 };
	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_LINEAR,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			100.f ),
		*renderContext ) );

	Tr2BufferAL output;
	ASSERT_HRESULT_SUCCEEDED( output.Create( PIXEL_FORMAT_R32G32B32A32_FLOAT, 1, Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::READ, nullptr, *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::COMPUTE_SHADER, 0, input ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::COMPUTE_SHADER, 0, sampl ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( Tr2RenderContextEnum::COMPUTE_SHADER, METAL_COMPUTE_UAV_REGISTER( 0 ), output ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->RunComputeShader( 1, 1, 1 ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->ResetResourceBindings() );

	const float* data;
	ASSERT_HRESULT_SUCCEEDED( output.MapForReading( data, *renderContext ) );

	EXPECT_EQ( 10.0f, data[0] );
	EXPECT_EQ( 2.5f, data[1] );
	output.UnmapForReading( *renderContext );
}

// Each clear waits for the one before it, and the reader for the last. Nothing ordered them on
// Vulkan; the validation layer says so when it checks synchronization.
TEST_F( Compute, ClearsABufferAgain )
{
	ENSURE_GPU_OR_SKIP
	const uint32_t count = 64;
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( PIXEL_FORMAT_R32_UINT, count, Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::READ, nullptr, *renderContext ) );

	auto expectAll = [&]( uint32_t expected ) {
		const uint32_t* data = nullptr;
		ASSERT_HRESULT_SUCCEEDED( buffer.MapForReading( data, *renderContext ) );
		EXPECT_EQ( int( count ), int( std::count( data, data + count, expected ) ) ) << "expected " << expected << ", the first is " << data[0];
		buffer.UnmapForReading( *renderContext );
	};

	const uint32_t first[4] = { 1, 1, 1, 1 };
	const uint32_t second[4] = { 2, 2, 2, 2 };
	ASSERT_HRESULT_SUCCEEDED( renderContext->ClearUav( buffer, first ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->ClearUav( buffer, second ) );
	ASSERT_NO_FATAL_FAILURE( expectAll( 2 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->ClearUav( buffer, first ) );
	ASSERT_NO_FATAL_FAILURE( expectAll( 1 ) );
}


namespace
{
const uint32_t CUBE_MIPS = 3;
const uint32_t CUBE_SIZE = 8;
}

// Fills each mip level through a UAV of its own and reads every one back. The reflection probe does
// this with a cube and seven levels; Vulkan bound level 0 for all of them. The format is the probe's
// too: a shader that declares another one writes undefined values.
static void FillEveryMipLevel( Tr2PrimaryRenderContextAL& renderContext, const Tr2ShaderBytecodeAL& bytecode, Tr2ShaderRegisterAL::RegisterType uavType, Tr2RenderContextEnum::TextureType textureType, Tr2TextureAL& texture )
{
	const uint32_t layers = textureType == TEX_TYPE_CUBE ? 6 : 1;

	auto signature = Tr2ShaderSignatureAL()
						 .Add( uavType, METAL_COMPUTE_UAV_REGISTER( 0 ) )
						 .Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 1 )
						 .Add( Tr2ShaderThreadGroupSizeAL( 8, 8, 1 ) );
	Tr2ShaderAL cs;
	ASSERT_HRESULT_SUCCEEDED( cs.Create( COMPUTE_SHADER, bytecode, signature, "", renderContext ) );
	Tr2ShaderAL shaders[] = { cs };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 1, renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( texture.Create( Tr2BitmapDimensions( textureType, PIXEL_FORMAT_R11G11B10_FLOAT, CUBE_SIZE, CUBE_SIZE, 1, CUBE_MIPS ), Tr2GpuUsage::SHADER_RESOURCE | Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::READ, renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext.SetShaderProgram( sp ) );
	Tr2ConstantBufferAL constants[CUBE_MIPS];
	for( uint32_t mip = 0; mip < CUBE_MIPS; ++mip )
	{
		// 1, 2, 4 in red and twice that in green: exact in 11-bit floats.
		const float value[4] = { float( 1 << mip ), float( 2 << mip ), 0.5f, 1.0f };
		ASSERT_HRESULT_SUCCEEDED( constants[mip].Create( sizeof( value ), renderContext ) );
		void* data = nullptr;
		ASSERT_HRESULT_SUCCEEDED( constants[mip].Lock( &data, renderContext ) );
		memcpy( data, value, sizeof( value ) );
		ASSERT_HRESULT_SUCCEEDED( constants[mip].Unlock( renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext.SetConstants( constants[mip], COMPUTE_SHADER, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.SetUav( COMPUTE_SHADER, METAL_COMPUTE_UAV_REGISTER( 0 ), texture, mip ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.RunComputeShader( 1, 1, layers ) );
	}
	ASSERT_HRESULT_SUCCEEDED( renderContext.ResetResourceBindings() );
}

// The levels that FillEveryMipLevel wrote, in every one of `layers` layers.
static void ExpectEveryMipLevelFilled( Tr2PrimaryRenderContextAL& renderContext, Tr2TextureAL& texture, uint32_t layers )
{
	for( uint32_t layer = 0; layer < layers; ++layer )
	{
		for( uint32_t mip = 0; mip < CUBE_MIPS; ++mip )
		{
			// R11G11B10: five exponent bits (bias 15) over six, six and five mantissa bits.
			const uint32_t expected = ( ( 15 + mip ) << 6 ) | ( ( 16 + mip ) << 17 ) | ( 14u << 27 );
			const void* data = nullptr;
			uint32_t pitch = 0;
			ASSERT_HRESULT_SUCCEEDED( texture.MapForReading( Tr2TextureSubresource( layer, mip ), data, pitch, renderContext ) );
			const uint32_t size = CUBE_SIZE >> mip;
			uint32_t wrong = 0;
			for( uint32_t y = 0; y < size; ++y )
			{
				auto row = reinterpret_cast<const uint32_t*>( static_cast<const uint8_t*>( data ) + y * pitch );
				for( uint32_t x = 0; x < size; ++x )
				{
					wrong += row[x] != expected;
				}
			}
			EXPECT_EQ( 0u, wrong ) << "mip " << mip << ", layer " << layer << ": expected 0x" << std::hex << expected
								   << ", the first texel is 0x" << *static_cast<const uint32_t*>( data );
			texture.UnmapForReading( renderContext );
		}
	}
}

TEST_F( Compute, WritesEachMipLevelOfATexture )
{
	ENSURE_GPU_OR_SKIP
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( FillTexture.cs )
	};
	Tr2TextureAL texture;
	ASSERT_NO_FATAL_FAILURE( FillEveryMipLevel( *renderContext, bytecode, Tr2ShaderRegisterAL::UAV_TEXTURE2D, TEX_TYPE_2D, texture ) );
	ExpectEveryMipLevelFilled( *renderContext, texture, 1 );
}

TEST_F( Compute, WritesEachMipLevelOfACube )
{
	ENSURE_GPU_OR_SKIP
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( FillTextureArray.cs )
	};
	Tr2TextureAL texture;
	ASSERT_NO_FATAL_FAILURE( FillEveryMipLevel( *renderContext, bytecode, Tr2ShaderRegisterAL::UAV_TEXTURE2DARRAY, TEX_TYPE_CUBE, texture ) );
	ExpectEveryMipLevelFilled( *renderContext, texture, 6 );
}

// A subresource range names faces and levels, and all of them are copied. Vulkan copied the first
// level of the first face, whatever the range said.
TEST_F( Compute, CopiesEveryLevelAndFaceOfARange )
{
	ENSURE_GPU_OR_SKIP
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( FillTextureArray.cs )
	};
	Tr2TextureAL source;
	ASSERT_NO_FATAL_FAILURE( FillEveryMipLevel( *renderContext, bytecode, Tr2ShaderRegisterAL::UAV_TEXTURE2DARRAY, TEX_TYPE_CUBE, source ) );

	const Tr2BitmapDimensions cube( TEX_TYPE_CUBE, PIXEL_FORMAT_R11G11B10_FLOAT, CUBE_SIZE, CUBE_SIZE, 1, CUBE_MIPS );
	Tr2TextureAL whole;
	ASSERT_HRESULT_SUCCEEDED( whole.Create( cube, Tr2GpuUsage::SHADER_RESOURCE | Tr2GpuUsage::COPY_DESTINATION, Tr2CpuUsage::READ, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( whole.CopySubresourceRegion( Tr2TextureSubresource(), source, Tr2TextureSubresource(), *renderContext ) );
	ExpectEveryMipLevelFilled( *renderContext, whole, 6 );

	// The same in two halves, each a range of three faces.
	Tr2TextureAL halves;
	ASSERT_HRESULT_SUCCEEDED( halves.Create( cube, Tr2GpuUsage::SHADER_RESOURCE | Tr2GpuUsage::COPY_DESTINATION, Tr2CpuUsage::READ, *renderContext ) );
	for( uint32_t first = 0; first < 6; first += 3 )
	{
		Tr2TextureSubresource range;
		range.m_startFace = first;
		range.m_endFace = first + 3;
		ASSERT_HRESULT_SUCCEEDED( halves.CopySubresourceRegion( range, source, range, *renderContext ) );
	}
	ExpectEveryMipLevelFilled( *renderContext, halves, 6 );
}

// The destination can have fewer levels than the range that is copied. Metal went on to levels the
// destination does not have.
TEST_F( Compute, CopiesOnlyTheLevelsTheDestinationHas )
{
	ENSURE_GPU_OR_SKIP
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( FillTexture.cs )
	};
	Tr2TextureAL source;
	ASSERT_NO_FATAL_FAILURE( FillEveryMipLevel( *renderContext, bytecode, Tr2ShaderRegisterAL::UAV_TEXTURE2D, TEX_TYPE_2D, source ) );

	Tr2TextureAL oneLevel;
	ASSERT_HRESULT_SUCCEEDED( oneLevel.Create( Tr2BitmapDimensions( TEX_TYPE_2D, PIXEL_FORMAT_R11G11B10_FLOAT, CUBE_SIZE / 2, CUBE_SIZE / 2, 1, 1 ), Tr2GpuUsage::SHADER_RESOURCE | Tr2GpuUsage::COPY_DESTINATION, Tr2CpuUsage::READ, *renderContext ) );
	Tr2TextureSubresource fromTheSecond;
	fromTheSecond.m_startMipLevel = 1;
	ASSERT_HRESULT_SUCCEEDED( oneLevel.CopySubresourceRegion( Tr2TextureSubresource(), source, fromTheSecond, *renderContext ) );

	const void* data = nullptr;
	uint32_t pitch = 0;
	ASSERT_HRESULT_SUCCEEDED( oneLevel.MapForReading( Tr2TextureSubresource( 0, 0 ), data, pitch, *renderContext ) );
	EXPECT_EQ( ( 16u << 6 ) | ( 17u << 17 ) | ( 14u << 27 ), *static_cast<const uint32_t*>( data ) );
	oneLevel.UnmapForReading( *renderContext );
}

// The reflection probe fills level 0 of a cube and generates the rest. Vulkan did so for the first
// face only, and the light of the other five directions was missing from every hull.
TEST_F( Compute, GeneratesTheMipsOfEveryCubeFace )
{
	ENSURE_GPU_OR_SKIP
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( FillTextureArray.cs )
	};
	auto signature = Tr2ShaderSignatureAL()
						 .Add( Tr2ShaderRegisterAL::UAV_TEXTURE2DARRAY, METAL_COMPUTE_UAV_REGISTER( 0 ) )
						 .Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 1 )
						 .Add( Tr2ShaderThreadGroupSizeAL( 8, 8, 1 ) );
	Tr2ShaderAL cs;
	ASSERT_HRESULT_SUCCEEDED( cs.Create( COMPUTE_SHADER, bytecode, signature, "", *renderContext ) );
	Tr2ShaderAL shaders[] = { cs };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 1, *renderContext ) );

	Tr2TextureAL texture;
	ASSERT_HRESULT_SUCCEEDED( texture.Create( Tr2BitmapDimensions( TEX_TYPE_CUBE, PIXEL_FORMAT_R11G11B10_FLOAT, CUBE_SIZE, CUBE_SIZE, 1, CUBE_MIPS ), Tr2GpuUsage::SHADER_RESOURCE | Tr2GpuUsage::RENDER_TARGET | Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::READ, *renderContext ) );

	const float value[4] = { 1.0f, 2.0f, 0.5f, 1.0f };
	Tr2ConstantBufferAL constants;
	ASSERT_HRESULT_SUCCEEDED( constants.Create( sizeof( value ), *renderContext ) );
	void* data = nullptr;
	ASSERT_HRESULT_SUCCEEDED( constants.Lock( &data, *renderContext ) );
	memcpy( data, value, sizeof( value ) );
	ASSERT_HRESULT_SUCCEEDED( constants.Unlock( *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( constants, COMPUTE_SHADER, 1 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( COMPUTE_SHADER, METAL_COMPUTE_UAV_REGISTER( 0 ), texture ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->RunComputeShader( 1, 1, 6 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->ResetResourceBindings() );
	ASSERT_HRESULT_SUCCEEDED( texture.GenerateMipMaps( *renderContext ) );

	const uint32_t expected = ( 15u << 6 ) | ( 16u << 17 ) | ( 14u << 27 );
	for( uint32_t face = 0; face < 6; ++face )
	{
		for( uint32_t mip = 0; mip < CUBE_MIPS; ++mip )
		{
			const void* texel = nullptr;
			uint32_t pitch = 0;
			ASSERT_HRESULT_SUCCEEDED( texture.MapForReading( Tr2TextureSubresource( face, mip ), texel, pitch, *renderContext ) );
			EXPECT_EQ( expected, *static_cast<const uint32_t*>( texel ) ) << "face " << face << ", mip " << mip;
			texture.UnmapForReading( *renderContext );
		}
	}
}

TEST_F( Compute, CanDispatchCSGroups )
{
	ENSURE_GPU_OR_SKIP
	uint8_t vsBytecode[] = {
#include INCLUDE_SHADER_CODE( GroupShared.cs )
	};

	auto signature = Tr2ShaderSignatureAL()
						 .Add( Tr2ShaderRegisterAL::UAV_BUFFER, METAL_COMPUTE_UAV_REGISTER( 0 ) )
						 .Add( Tr2ShaderThreadGroupSizeAL( 10, 10, 2 ) );

	Tr2ShaderAL cs;
	ASSERT_HRESULT_SUCCEEDED( cs.Create( COMPUTE_SHADER, vsBytecode, signature, "", *renderContext ) );
	Tr2ShaderAL shaders[] = { cs };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 1, *renderContext ) );

	Tr2BufferAL output;
	ASSERT_HRESULT_SUCCEEDED( output.Create( PIXEL_FORMAT_R32_UINT, 1, Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::READ, nullptr, *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( Tr2RenderContextEnum::COMPUTE_SHADER, METAL_COMPUTE_UAV_REGISTER( 0 ), output ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->RunComputeShader( 2, 2, 2 ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->ResetResourceBindings() );

	const uint32_t* data;
	ASSERT_HRESULT_SUCCEEDED( output.MapForReading( data, *renderContext ) );

	EXPECT_EQ( 1900, data[0] );

	output.UnmapForReading( *renderContext );
}

// The group counts of an indirect dispatch come from a buffer, at an offset, and that buffer may
// have been written by the dispatch before. The GPU particles sort themselves this way. The Vulkan
// AL answered E_NOTIMPL, which nothing reports in a release build, and drew them unsorted.
//
// The shader leaves 1900 in its output's first element, whatever the number of groups, unless there
// are none.
TEST_F( Compute, CanDispatchIndirect )
{
	ENSURE_GPU_OR_SKIP
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( GroupShared.cs )
	};
	auto signature = Tr2ShaderSignatureAL()
						 .Add( Tr2ShaderRegisterAL::UAV_BUFFER, METAL_COMPUTE_UAV_REGISTER( 0 ) )
						 .Add( Tr2ShaderThreadGroupSizeAL( 10, 10, 2 ) );
	Tr2ShaderAL cs;
	ASSERT_HRESULT_SUCCEEDED( cs.Create( COMPUTE_SHADER, bytecode, signature, "", *renderContext ) );
	Tr2ShaderAL shaders[] = { cs };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 1, *renderContext ) );

	const uint32_t untouched = 7;
	auto dispatch = [&]( Tr2BufferAL& arguments, uint32_t offset, uint32_t& result ) {
		Tr2BufferAL output;
		ASSERT_HRESULT_SUCCEEDED( output.Create( PIXEL_FORMAT_R32_UINT, 1, Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::READ, &untouched, *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( COMPUTE_SHADER, METAL_COMPUTE_UAV_REGISTER( 0 ), output ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->RunComputeShaderIndirect( arguments, offset ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->ResetResourceBindings() );
		const uint32_t* data = nullptr;
		ASSERT_HRESULT_SUCCEEDED( output.MapForReading( data, *renderContext ) );
		result = data[0];
		output.UnmapForReading( *renderContext );
	};

	const uint32_t fixedCounts[] = { 0, 1, 1, 1, 1, 1 };
	Tr2BufferAL fixedArguments;
	ASSERT_HRESULT_SUCCEEDED( fixedArguments.Create( PIXEL_FORMAT_R32_UINT, 6, Tr2GpuUsage::DRAW_INDIRECT_ARGS, Tr2CpuUsage::NONE, fixedCounts, *renderContext ) );
	uint32_t result = 0;
	ASSERT_NO_FATAL_FAILURE( dispatch( fixedArguments, 0, result ) );
	EXPECT_EQ( untouched, result ) << "no groups were asked for";
	ASSERT_NO_FATAL_FAILURE( dispatch( fixedArguments, 3 * sizeof( uint32_t ), result ) );
	EXPECT_EQ( 1900u, result ) << "one group was asked for, at an offset";

	const uint32_t noGroups[] = { 0, 1, 1 };
	Tr2BufferAL writtenArguments;
	ASSERT_HRESULT_SUCCEEDED( writtenArguments.Create( PIXEL_FORMAT_R32_UINT, 3, Tr2GpuUsage::DRAW_INDIRECT_ARGS | Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::NONE, noGroups, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( COMPUTE_SHADER, METAL_COMPUTE_UAV_REGISTER( 0 ), writtenArguments ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->RunComputeShader( 1, 1, 1 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->ResetResourceBindings() );
	ASSERT_NO_FATAL_FAILURE( dispatch( writtenArguments, 0, result ) );
	EXPECT_EQ( 1900u, result ) << "the dispatch before wrote the group count";
}

// Two compute programs, dispatched in turn several times in one frame, each into its own output,
// then a third program made after the first is gone. Every dispatch must run its own program.
//
// The Vulkan AL once cached a single compute pipeline for the last program dispatched and rebuilt
// it whenever the program changed -- every frame in which SSAO alternates its programs, about a
// quarter of the main thread in the S23's Combat scene. Now each program owns its pipeline; this
// checks that alternating programs still binds the right one. The late program is a smoke check
// that releasing a program (and its pipeline) mid-frame leaves the next dispatch working.
TEST_F( Compute, AlternatingProgramsInOneFrameEachRunTheirOwnShader )
{
	ENSURE_GPU_OR_SKIP
	uint8_t outputBytecode[] = {
#include INCLUDE_SHADER_CODE( OutputVector.cs )
	};
	uint8_t addBytecode[] = {
#include INCLUDE_SHADER_CODE( AddConstantToBuffer.cs )
	};

	auto outputSignature = Tr2ShaderSignatureAL()
							   .Add( Tr2ShaderRegisterAL::UAV_BUFFER, METAL_COMPUTE_UAV_REGISTER( 0 ) )
							   .Add( Tr2ShaderThreadGroupSizeAL( 1, 1, 1 ) );
	auto addSignature = Tr2ShaderSignatureAL()
							.Add( Tr2ShaderRegisterAL::UAV_BUFFER, METAL_COMPUTE_UAV_REGISTER( 0 ) )
							.Add( Tr2ShaderRegisterAL::SRV_BUFFER, METAL_COMPUTE_SRV_REGISTER( 0 ) )
							.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 1 )
							.Add( Tr2ShaderThreadGroupSizeAL( 1, 1, 1 ) );

	Tr2ShaderAL outputCs, addCs;
	ASSERT_HRESULT_SUCCEEDED( outputCs.Create( COMPUTE_SHADER, outputBytecode, outputSignature, "", *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( addCs.Create( COMPUTE_SHADER, addBytecode, addSignature, "", *renderContext ) );
	Tr2ShaderAL outputShaders[] = { outputCs };
	Tr2ShaderAL addShaders[] = { addCs };
	Tr2ShaderProgramAL outputProgram, addProgram;
	ASSERT_HRESULT_SUCCEEDED( outputProgram.Create( outputShaders, 1, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( addProgram.Create( addShaders, 1, *renderContext ) );

	const float input[] = { 1.f, 2.f, 3.f, 4.f };
	const float constants[] = { 100.f, 200.f, 300.f, 400.f };
	Tr2BufferAL arg;
	ASSERT_HRESULT_SUCCEEDED( arg.Create( PIXEL_FORMAT_R32G32B32A32_FLOAT, 1, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, input, *renderContext ) );
	Tr2ConstantBufferAL cb;
	ASSERT_HRESULT_SUCCEEDED( cb.Create( sizeof( constants ), *renderContext ) );
	float* locked = nullptr;
	ASSERT_HRESULT_SUCCEEDED( cb.Lock( (void**)&locked, *renderContext ) );
	memcpy( locked, constants, sizeof( constants ) );
	ASSERT_HRESULT_SUCCEEDED( cb.Unlock( *renderContext ) );

	// Even dispatches run OutputVector (1, 2, 3, 4), odd ones AddConstantToBuffer (101 ... 404),
	// and a last one runs a program made after OutputVector's program has been released.
	const int ROUNDS = 4;
	const int DISPATCHES = ROUNDS * 2 + 1;
	Tr2BufferAL outputs[DISPATCHES];
	for( int i = 0; i < DISPATCHES; ++i )
	{
		ASSERT_HRESULT_SUCCEEDED( outputs[i].Create( PIXEL_FORMAT_R32G32B32A32_FLOAT, 1, Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::READ, nullptr, *renderContext ) );
	}

	for( int i = 0; i < ROUNDS * 2; ++i )
	{
		const bool add = ( i % 2 ) == 1;
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( add ? addProgram : outputProgram ) );
		if( add )
		{
			ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::COMPUTE_SHADER, METAL_COMPUTE_SRV_REGISTER( 0 ), arg ) );
			ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, COMPUTE_SHADER, 1 ) );
		}
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( Tr2RenderContextEnum::COMPUTE_SHADER, METAL_COMPUTE_UAV_REGISTER( 0 ), outputs[i] ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->RunComputeShader( 1, 1, 1 ) );
	}

	// Release OutputVector's program (the render context lets go of it with the next program),
	// then make AddConstantToBuffer's again as a new program and dispatch it.
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( addProgram ) );
	outputProgram = Tr2ShaderProgramAL();
	Tr2ShaderProgramAL lateProgram;
	ASSERT_HRESULT_SUCCEEDED( lateProgram.Create( addShaders, 1, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( lateProgram ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::COMPUTE_SHADER, METAL_COMPUTE_SRV_REGISTER( 0 ), arg ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, COMPUTE_SHADER, 1 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( Tr2RenderContextEnum::COMPUTE_SHADER, METAL_COMPUTE_UAV_REGISTER( 0 ), outputs[DISPATCHES - 1] ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->RunComputeShader( 1, 1, 1 ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->ResetResourceBindings() );

	for( int i = 0; i < DISPATCHES; ++i )
	{
		const bool add = ( i % 2 ) == 1 || i == DISPATCHES - 1;
		const float* data = nullptr;
		ASSERT_HRESULT_SUCCEEDED( outputs[i].MapForReading( data, *renderContext ) );
		for( int k = 0; k < 4; ++k )
		{
			EXPECT_EQ( add ? input[k] + constants[k] : float( k + 1 ), data[k] ) << "dispatch " << i << ", component " << k;
		}
		outputs[i].UnmapForReading( *renderContext );
	}

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( Tr2ConstantBufferAL(), COMPUTE_SHADER, 1 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

#endif
