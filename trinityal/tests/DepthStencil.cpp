// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "WithValidRenderContextFixture.h"
#include "WithRenderContextFixture.h"

using namespace Tr2RenderContextEnum;

struct DepthStencil : public WithValidRenderContext
{
};


TEST_F( DepthStencil, DepthStencilIsInvalidBeforeCreation )
{
	Tr2TextureAL ds;
	EXPECT_FALSE( ds.IsValid() );
}

TEST_F( WithRenderContext, CreatingDepthStencilWithoutRenderContextFails )
{
	Tr2TextureAL ds;
	ASSERT_HRESULT_FAILED( ds.Create( Tr2BitmapDimensions( 128, 128, 1, PIXEL_FORMAT_D24_UNORM_S8_UINT ), Tr2GpuUsage::DEPTH_STENCIL, *renderContext ) );
	EXPECT_FALSE( ds.IsValid() );
}

TEST_F( DepthStencil, DepthStencilIsValidAfterCreation )
{
	ENSURE_GPU_OR_SKIP
	Tr2TextureAL ds;
	ASSERT_HRESULT_SUCCEEDED( ds.Create( Tr2BitmapDimensions( 128, 64, 1, PIXEL_FORMAT_D24_UNORM_S8_UINT ), Tr2GpuUsage::DEPTH_STENCIL, *renderContext ) );
	EXPECT_TRUE( ds.IsValid() );
	EXPECT_EQ( 128, ds.GetWidth() );
	EXPECT_EQ( 64, ds.GetHeight() );
	EXPECT_EQ( ConvertDepthStencilFormat( DSFMT_D24S8 ), ds.GetFormat() );
	EXPECT_EQ( 1, ds.GetMsaaDesc().samples );
	EXPECT_EQ( 0, ds.GetMsaaDesc().quality );
}

TEST_F( DepthStencil, MsaaDepthStencilIsValidAfterCreation )
{
	ENSURE_GPU_OR_SKIP
	Tr2TextureAL ds;
	ASSERT_HRESULT_SUCCEEDED( ds.Create( Tr2BitmapDimensions( 128, 64, 1, PIXEL_FORMAT_D24_UNORM_S8_UINT ), Tr2MsaaDesc( 4 ), Tr2GpuUsage::DEPTH_STENCIL, *renderContext ) );
	EXPECT_TRUE( ds.IsValid() );
	EXPECT_EQ( 128, ds.GetWidth() );
	EXPECT_EQ( 64, ds.GetHeight() );
	EXPECT_EQ( ConvertDepthStencilFormat( DSFMT_D24S8 ), ds.GetFormat() );
	EXPECT_EQ( 4, ds.GetMsaaDesc().samples );
	EXPECT_EQ( 0, ds.GetMsaaDesc().quality );
}

TEST_F( DepthStencil, DepthStencilEqualsItself )
{
	ENSURE_GPU_OR_SKIP
	Tr2TextureAL ds;
	ASSERT_HRESULT_SUCCEEDED( ds.Create( Tr2BitmapDimensions( 128, 64, 1, PIXEL_FORMAT_D24_UNORM_S8_UINT ), Tr2GpuUsage::DEPTH_STENCIL, *renderContext ) );
	EXPECT_TRUE( ds == ds );
}

TEST_F( DepthStencil, DifferentDepthStencilsAreNotEqual )
{
	ENSURE_GPU_OR_SKIP
	Tr2TextureAL ds1;
	ASSERT_HRESULT_SUCCEEDED( ds1.Create( Tr2BitmapDimensions( 128, 64, 1, PIXEL_FORMAT_D24_UNORM_S8_UINT ), Tr2GpuUsage::DEPTH_STENCIL, *renderContext ) );
	Tr2TextureAL ds2;
	ASSERT_HRESULT_SUCCEEDED( ds2.Create( Tr2BitmapDimensions( 128, 64, 1, PIXEL_FORMAT_D24_UNORM_S8_UINT ), Tr2GpuUsage::DEPTH_STENCIL, *renderContext ) );
	EXPECT_FALSE( ds1 == ds2 );
}

TEST_F( DepthStencil, CanCreateReadableDepthStencil )
{
	ENSURE_GPU_OR_SKIP
	Tr2TextureAL ds;
	ASSERT_HRESULT_SUCCEEDED( ds.Create( Tr2BitmapDimensions( 128, 64, 1, PIXEL_FORMAT_D24_UNORM_S8_UINT ), Tr2GpuUsage::DEPTH_STENCIL | Tr2GpuUsage::SHADER_RESOURCE, *renderContext ) );
	EXPECT_TRUE( ds.IsValid() );
	EXPECT_EQ( 128, ds.GetWidth() );
	EXPECT_EQ( 64, ds.GetHeight() );
	EXPECT_EQ( ConvertDepthStencilFormat( DSFMT_READABLE ), ds.GetFormat() );
	EXPECT_EQ( 1, ds.GetMsaaDesc().samples );
	EXPECT_EQ( 0, ds.GetMsaaDesc().quality );
	EXPECT_TRUE( Tr2GpuUsage::HasFlag( ds.GetGpuUsage(), Tr2GpuUsage::SHADER_RESOURCE ) );
	EXPECT_EQ( 1, ds.GetMipCount() );
}

TEST_F( DepthStencil, DepthStencilHasMemoryClass )
{
	ENSURE_GPU_OR_SKIP
	Tr2TextureAL ds;
	ASSERT_HRESULT_SUCCEEDED( ds.Create( Tr2BitmapDimensions( 128, 64, 1, PIXEL_FORMAT_D24_UNORM_S8_UINT ), Tr2GpuUsage::DEPTH_STENCIL | Tr2GpuUsage::SHADER_RESOURCE, *renderContext ) );
	auto memoryClass = ds.GetMemoryClass();
	EXPECT_TRUE( memoryClass == AL_MEMORY_VIDEO || memoryClass == AL_MEMORY_MANAGED );
}

namespace
{
const uint32_t READ_ONLY_TEST_SIZE = 16;

// Two triangles that cover the target, at depth 0.25 and then at depth 0.75.
const float NEAR_THEN_FAR[] = {
	-1.0f, -1.0f, 0.25f,
	-1.0f,  3.0f, 0.25f,
	 3.0f, -1.0f, 0.25f,
	-1.0f, -1.0f, 0.75f,
	-1.0f,  3.0f, 0.75f,
	 3.0f, -1.0f, 0.75f,
};
}

// Read-only depth wins over RS_ZWRITEENABLE. The scene draws materials that ask for depth writes
// while the depth buffer is read-only, because a shader samples it at the same time: such a draw
// tests against the depth and must leave it alone. The Vulkan AL passed the write on
// (VUID-vkCmdDrawIndexed-None-06886), where the other backends mask it.
//
// The near triangle is drawn first with writes asked for, and then the far one. The far one shows
// only if the near one left the depth alone. The writable round is the control: there it must not.
TEST_F( DepthStencil, ReadOnlyDepthIsNotWritten )
{
	ENSURE_GPU_OR_SKIP

	uint8_t vsBytecode[] = {
#include INCLUDE_SHADER_CODE( PositionOnly.vs )
	};
	uint8_t psBytecode[] = {
#include INCLUDE_SHADER_CODE( ConstantColor.ps )
	};
	Tr2ShaderAL shaders[2];
	ASSERT_HRESULT_SUCCEEDED( shaders[0].Create( VERTEX_SHADER, vsBytecode,
		Tr2ShaderSignatureAL().Add( Tr2VertexDefinition::POSITION, 0, 0, Tr2ShaderPipelineInputAL::FLOAT, 3 ), "", *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( shaders[1].Create( PIXEL_SHADER, psBytecode, Tr2ShaderSignatureAL(), "", *renderContext ) );
	Tr2ShaderProgramAL program;
	ASSERT_HRESULT_SUCCEEDED( program.Create( shaders, 2, *renderContext ) );

	const uint32_t stride = 3 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( stride, sizeof( NEAR_THEN_FAR ) / stride, Tr2GpuUsage::VERTEX_BUFFER,
		Tr2CpuUsage::NONE, NEAR_THEN_FAR, *renderContext ) );
	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	Tr2VertexLayoutAL layout;
	ASSERT_HRESULT_SUCCEEDED( layout.Create( definition, *renderContext ) );

	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( READ_ONLY_TEST_SIZE, READ_ONLY_TEST_SIZE, 1, PIXEL_FORMAT_B8G8R8A8_UNORM ),
		Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::READ, *renderContext ) );
	Tr2TextureAL ds;
	ASSERT_HRESULT_SUCCEEDED( ds.Create( Tr2BitmapDimensions( READ_ONLY_TEST_SIZE, READ_ONLY_TEST_SIZE, 1, PIXEL_FORMAT_D24_UNORM_S8_UINT ),
		Tr2GpuUsage::DEPTH_STENCIL | Tr2GpuUsage::SHADER_RESOURCE, *renderContext ) );

	for( bool readOnly : { false, true } )
	{
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( ds ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetViewport( Tr2Viewport( READ_ONLY_TEST_SIZE, READ_ONLY_TEST_SIZE ) ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( CLEARFLAGS_TARGET | CLEARFLAGS_ZBUFFER, 0xff000000u, 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, stride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( layout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( program ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_CULLMODE, CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ZENABLE, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ZFUNC, CMP_LESS ) );

		renderContext->SetReadOnlyDepth( readOnly );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ZWRITEENABLE, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		renderContext->SetReadOnlyDepth( false );

		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( CLEARFLAGS_TARGET, 0xff000000u, 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 3, 1 ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );

		const void* mapped = nullptr;
		uint32_t pitch = 0;
		ASSERT_HRESULT_SUCCEEDED( rt.MapForReading( Tr2TextureSubresource( 0 ), mapped, pitch, *renderContext ) );
		ASSERT_NE( nullptr, mapped );
		const uint8_t* pixel = static_cast<const uint8_t*>( mapped ) + ( READ_ONLY_TEST_SIZE / 2 ) * ( size_t( pitch ) + 4 );
		const uint32_t red = pixel[2];
		rt.UnmapForReading( *renderContext );
		EXPECT_EQ( readOnly ? 255u : 0u, red )
			<< ( readOnly ? "a draw wrote depth while it was read-only" : "the control: a writable depth was not written" );
	}

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
}
