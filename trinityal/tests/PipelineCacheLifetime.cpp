// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "WithValidRenderContextFixture.h"
#if TRINITY_PLATFORM == TRINITY_DIRECTX12
#include "dx12/Tr2ShaderProgramALDx12.h"
#endif

using namespace Tr2RenderContextEnum;

// A shader program that is destroyed must not leave its pipeline to the next one.
//
// The Vulkan AL keyed its pipelines on the addresses of the program and the vertex layout, and
// kept a pipeline after its program was gone. The allocator hands a freed address out again, so a
// new program could be drawn with an old program's pipeline: the wrong shaders, and a pipeline
// layout that does not match the bound descriptor sets (VUID-vkCmdDraw-None-08600, in a different
// test on every run of the suite).
//
// Two programs that draw the same triangle in different places, made and destroyed in turn, with
// everything else a pipeline is keyed on equal. Each draw is read back, and has to be where its
// own vertex shader puts it.
struct PipelineCacheLifetime : public WithValidRenderContext
{
};

namespace
{
const uint32_t RT_WIDTH = 64;
const uint32_t RT_HEIGHT = 8;
const uint32_t CLEAR_ARGB = 0xff000000u;
const uint32_t RED_ARGB = 0xffff0000u;
const int PROGRAMS = 64;

struct PerObjectData
{
	float x;
	float y;
	float padding[2];
};

ALResult CreateMovingVS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( PositionOnlyWithPerObjectData.vs )
	};
	auto input = Tr2ShaderSignatureAL()
					 .Add( Tr2VertexDefinition::POSITION, 0, 0, Tr2ShaderPipelineInputAL::FLOAT, 3 )
					 .Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 );
	return shader.Create( VERTEX_SHADER, bytecode, input, "", renderContext );
}

ALResult CreateStillVS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( PositionOnly.vs )
	};
	auto input = Tr2ShaderSignatureAL().Add( Tr2VertexDefinition::POSITION, 0, 0, Tr2ShaderPipelineInputAL::FLOAT, 3 );
	return shader.Create( VERTEX_SHADER, bytecode, input, "", renderContext );
}

ALResult CreateRedPS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( ConstantColor.ps )
	};
	return shader.Create( PIXEL_SHADER, bytecode, Tr2ShaderSignatureAL(), "", renderContext );
}

// A small triangle around the origin, x from -0.4 to 0.4; the constant moves it by -0.5.
const float VERTICES[] = {
	-0.4f, -1.0f, 0.0f,
	 0.0f,  1.0f, 0.0f,
	 0.4f, -1.0f, 0.0f,
};
const uint32_t VB_STRIDE = 3 * sizeof( float );

uint32_t PixelAt( const uint8_t* data, uint32_t pitch, uint32_t x, uint32_t y )
{
	const uint8_t* row = data + size_t( y ) * pitch;
	return 0xff000000u | ( uint32_t( row[x * 4 + 2] ) << 16 ) | ( uint32_t( row[x * 4 + 1] ) << 8 ) | row[x * 4 + 0];
}
}

TEST_F( PipelineCacheLifetime, ANewProgramIsNotDrawnWithADestroyedOnesPipeline )
{
	ENSURE_GPU_OR_SKIP

	Tr2ShaderAL movingVS, stillVS, ps;
	ASSERT_HRESULT_SUCCEEDED( CreateMovingVS( movingVS, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( CreateStillVS( stillVS, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( CreateRedPS( ps, *renderContext ) );

	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( VB_STRIDE, sizeof( VERTICES ) / VB_STRIDE, Tr2GpuUsage::VERTEX_BUFFER,
		Tr2CpuUsage::NONE, VERTICES, *renderContext ) );
	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	Tr2ConstantBufferAL cb;
	ASSERT_HRESULT_SUCCEEDED( cb.Create( sizeof( PerObjectData ), *renderContext ) );

	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( RT_WIDTH, RT_HEIGHT, 1, PIXEL_FORMAT_B8G8R8A8_UNORM ),
		Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::READ, *renderContext ) );

	for( int i = 0; i < PROGRAMS; ++i )
	{
		const bool moving = i % 2 == 0;
		Tr2ShaderAL shaders[] = { moving ? movingVS : stillVS, ps };
		Tr2ShaderProgramAL sp;
		ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( Tr2TextureAL() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetViewport( Tr2Viewport( RT_WIDTH, RT_HEIGHT ) ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( CLEARFLAGS_TARGET, CLEAR_ARGB, 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, VB_STRIDE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_CULLMODE, CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( TOP_TRIANGLES ) );

		PerObjectData* data = nullptr;
		ASSERT_HRESULT_SUCCEEDED( cb.Lock( reinterpret_cast<void**>( &data ), *renderContext ) );
		ASSERT_NE( nullptr, data );
		data->x = -0.5f;
		data->y = 0.0f;
		ASSERT_HRESULT_SUCCEEDED( cb.Unlock( *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, VERTEX_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );

		// The context's reference goes, so that sp's is the last one when the iteration ends.
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );

		const void* mapped = nullptr;
		uint32_t pitch = 0;
		ASSERT_HRESULT_SUCCEEDED( rt.MapForReading( Tr2TextureSubresource( 0 ), mapped, pitch, *renderContext ) );
		ASSERT_NE( nullptr, mapped );
		const uint8_t* pixels = static_cast<const uint8_t*>( mapped );
		const uint32_t y = RT_HEIGHT - 1;
		// One column only the moved triangle covers, and one only the still one does.
		const uint32_t movedOnly = PixelAt( pixels, pitch, RT_WIDTH / 8, y );
		const uint32_t stillOnly = PixelAt( pixels, pitch, RT_WIDTH * 5 / 8, y );
		rt.UnmapForReading( *renderContext );
		ASSERT_EQ( moving ? RED_ARGB : CLEAR_ARGB, movedOnly ) << "program " << i << " was drawn with another program's pipeline";
		ASSERT_EQ( moving ? CLEAR_ARGB : RED_ARGB, stillOnly ) << "program " << i << " was drawn with another program's pipeline";
	}

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( Tr2ConstantBufferAL(), VERTEX_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
}

#if TRINITY_PLATFORM == TRINITY_DIRECTX12 || TRINITY_PLATFORM == TRINITY_VULKAN || TRINITY_PLATFORM == TRINITY_METAL
namespace
{
size_t CachedPipelines( Tr2PrimaryRenderContextAL& renderContext )
{
#if TRINITY_PLATFORM == TRINITY_DIRECTX12
	return renderContext.m_pipelineStates.size();
#elif TRINITY_PLATFORM == TRINITY_METAL
	return renderContext.GetMetalContext()->GetCachedPipelineCount();
#else
	return renderContext.m_pipelines.size();
#endif
}

void DestroyProgram( Tr2ShaderProgramAL& program )
{
#if TRINITY_PLATFORM == TRINITY_DIRECTX12
	// The cache holds a reference of its own here, so letting go of this one destroys nothing.
	program.TrinityALImpl_GetObject()->Destroy();
#endif
	program = Tr2ShaderProgramAL();
}
}

// The cache kept the pipelines of destroyed programs and vertex layouts until the device went. Both
// are destroyed here while the frame that draws with them is still being recorded: the picture has
// to be right, and validation finds a pipeline that is destroyed before the GPU is done with it.
TEST_F( PipelineCacheLifetime, ADestroyedProgramOrLayoutTakesItsPipelinesAlong )
{
	ENSURE_GPU_OR_SKIP

	Tr2ShaderAL vs, ps;
	ASSERT_HRESULT_SUCCEEDED( CreateStillVS( vs, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( CreateRedPS( ps, *renderContext ) );
	Tr2ShaderAL shaders[] = { vs, ps };

	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( VB_STRIDE, sizeof( VERTICES ) / VB_STRIDE, Tr2GpuUsage::VERTEX_BUFFER,
		Tr2CpuUsage::NONE, VERTICES, *renderContext ) );
	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( RT_WIDTH, RT_HEIGHT, 1, PIXEL_FORMAT_B8G8R8A8_UNORM ),
		Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::READ, *renderContext ) );

	for( const bool destroyProgram : { true, false } )
	{
#if TRINITY_PLATFORM == TRINITY_DIRECTX12 || TRINITY_PLATFORM == TRINITY_METAL
		if( !destroyProgram )
		{
			// DX12: the cache's own reference keeps a layout alive as well, and nothing here can
			// destroy it. Metal: a pipeline is keyed on what the layout says, and equal ones share it.
			break;
		}
#endif
		SCOPED_TRACE( destroyProgram ? "program" : "vertex layout" );
		Tr2ShaderProgramAL sp;
		ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );
		Tr2VertexLayoutAL vertexLayout;
		ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );
		const size_t before = CachedPipelines( *renderContext );

		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( Tr2TextureAL() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetViewport( Tr2Viewport( RT_WIDTH, RT_HEIGHT ) ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( CLEARFLAGS_TARGET, CLEAR_ARGB, 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, VB_STRIDE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_CULLMODE, CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		EXPECT_EQ( before + 1, CachedPipelines( *renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( Tr2VertexLayoutAL() ) );
		if( destroyProgram )
		{
			DestroyProgram( sp );
		}
		else
		{
			vertexLayout = Tr2VertexLayoutAL();
		}
		EXPECT_EQ( before, CachedPipelines( *renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );

		const void* mapped = nullptr;
		uint32_t pitch = 0;
		ASSERT_HRESULT_SUCCEEDED( rt.MapForReading( Tr2TextureSubresource( 0 ), mapped, pitch, *renderContext ) );
		ASSERT_NE( nullptr, mapped );
		const uint32_t middle = PixelAt( static_cast<const uint8_t*>( mapped ), pitch, RT_WIDTH / 2, RT_HEIGHT - 1 );
		rt.UnmapForReading( *renderContext );
		EXPECT_EQ( RED_ARGB, middle );
	}

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
}

#if TRINITY_PLATFORM == TRINITY_METAL
// Metal keeps compute pipelines in a cache of their own, under the same number.
TEST_F( PipelineCacheLifetime, ADestroyedComputeProgramTakesItsPipelineAlong )
{
	ENSURE_GPU_OR_SKIP
	// The slot of the first UAV on Metal, as in Compute.cpp.
	const uint32_t UAV_0 = 24;

	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( FillTexture.cs )
	};
	auto signature = Tr2ShaderSignatureAL()
						 .Add( Tr2ShaderRegisterAL::UAV_TEXTURE2D, UAV_0 )
						 .Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 1 )
						 .Add( Tr2ShaderThreadGroupSizeAL( 8, 8, 1 ) );
	Tr2ShaderAL cs;
	ASSERT_HRESULT_SUCCEEDED( cs.Create( COMPUTE_SHADER, bytecode, signature, "", *renderContext ) );
	Tr2ShaderAL shaders[] = { cs };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 1, *renderContext ) );

	Tr2TextureAL texture;
	ASSERT_HRESULT_SUCCEEDED( texture.Create( Tr2BitmapDimensions( 8, 8, 1, PIXEL_FORMAT_R11G11B10_FLOAT ),
		Tr2GpuUsage::SHADER_RESOURCE | Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::READ, *renderContext ) );
	const float value[4] = { 1.0f, 2.0f, 0.5f, 1.0f };
	Tr2ConstantBufferAL constants;
	ASSERT_HRESULT_SUCCEEDED( constants.Create( sizeof( value ), *renderContext ) );
	void* data = nullptr;
	ASSERT_HRESULT_SUCCEEDED( constants.Lock( &data, *renderContext ) );
	memcpy( data, value, sizeof( value ) );
	ASSERT_HRESULT_SUCCEEDED( constants.Unlock( *renderContext ) );

	const size_t before = CachedPipelines( *renderContext );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( constants, COMPUTE_SHADER, 1 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( COMPUTE_SHADER, UAV_0, texture ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->RunComputeShader( 1, 1, 1 ) );
	EXPECT_EQ( before + 1, CachedPipelines( *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->ResetResourceBindings() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	DestroyProgram( sp );
	EXPECT_EQ( before, CachedPipelines( *renderContext ) );

	const void* mapped = nullptr;
	uint32_t pitch = 0;
	ASSERT_HRESULT_SUCCEEDED( texture.MapForReading( Tr2TextureSubresource( 0 ), mapped, pitch, *renderContext ) );
	EXPECT_EQ( ( 15u << 6 ) | ( 16u << 17 ) | ( 14u << 27 ), *static_cast<const uint32_t*>( mapped ) );
	texture.UnmapForReading( *renderContext );
}
#endif
#endif
