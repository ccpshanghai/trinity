// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "WithValidRenderContextFixture.h"

#include <algorithm>

using namespace Tr2RenderContextEnum;

struct Rendering : public WithValidRenderContext
{
};

namespace
{

struct PerObjectData
{
	float x;
	float y;
	float padding[2];
};


ALResult CreatePositionOnlyVS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( PositionOnly.vs )
	};

	auto input = Tr2ShaderSignatureAL().Add( Tr2VertexDefinition::POSITION, 0, 0, Tr2ShaderPipelineInputAL::FLOAT, 3 );

	return shader.Create( VERTEX_SHADER, bytecode, input, "", renderContext );
}

ALResult CreateConstantColorPS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( ConstantColor.ps )
	};

	return shader.Create( PIXEL_SHADER, bytecode, Tr2ShaderSignatureAL(), "", renderContext );
}

ALResult CreateTexCoordAndPositionVS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( TexCoordAndPosition.vs )
	};

	auto input = Tr2ShaderSignatureAL()
					 .Add( Tr2VertexDefinition::TEXCOORD, 0, 0, Tr2ShaderPipelineInputAL::FLOAT, 2 )
					 .Add( Tr2VertexDefinition::POSITION, 0, 1, Tr2ShaderPipelineInputAL::FLOAT, 3 );

	return shader.Create( VERTEX_SHADER, bytecode, input, "", renderContext );
}

ALResult CreateSampleTextureFromTexCoordPS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( SampleTextureFromTexCoord.ps )
	};

	auto input = Tr2ShaderSignatureAL()
					 .Add( Tr2ShaderRegisterAL::SRV_TEXTURE2D, 0 )
					 .Add( Tr2ShaderRegisterAL::SAMPLER, 0 );

	return shader.Create( PIXEL_SHADER, bytecode, input, "", renderContext );
}

ALResult CreatePositionOnlyWithPerObjectDataVS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( PositionOnlyWithPerObjectData.vs )
	};

	auto input = Tr2ShaderSignatureAL()
					 .Add( Tr2VertexDefinition::POSITION, 0, 0, Tr2ShaderPipelineInputAL::FLOAT, 3 )
					 .Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 );

	return shader.Create( VERTEX_SHADER, bytecode, input, "", renderContext );
}

ALResult CreateInstancedRenderingVS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( InstancedRendering.vs )
	};

	auto input = Tr2ShaderSignatureAL()
					 .Add( Tr2VertexDefinition::POSITION, 0, 0, Tr2ShaderPipelineInputAL::FLOAT, 3 )
					 .Add( Tr2VertexDefinition::POSITION, 8, 1, Tr2ShaderPipelineInputAL::FLOAT, 2 );

	return shader.Create( VERTEX_SHADER, bytecode, input, "", renderContext );
}

ALResult CreateOutputTexCoordPS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( OutputTexCoord.ps )
	};

	return shader.Create( PIXEL_SHADER, bytecode, Tr2ShaderSignatureAL(), "", renderContext );
}

ALResult CreateSampleTextureMipFromTexCoordPS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( SampleTextureMipFromTexCoord.ps )
	};

	auto input = Tr2ShaderSignatureAL()
					 .Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 )
					 .Add( Tr2ShaderRegisterAL::SRV_TEXTURE2D, 0 )
					 .Add( Tr2ShaderRegisterAL::SAMPLER, 0 );

	return shader.Create( PIXEL_SHADER, bytecode, input, "", renderContext );
}

ALResult CreateSampleVolumeTexturePS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( SampleVolumeTexture.ps )
	};

	auto input = Tr2ShaderSignatureAL()
					 .Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 )
					 .Add( Tr2ShaderRegisterAL::SRV_TEXTURE3D, 0 )
					 .Add( Tr2ShaderRegisterAL::SAMPLER, 0 );

	return shader.Create( PIXEL_SHADER, bytecode, input, "", renderContext );
}

#if TRINITY_PLATFORM_SUPPORTS_UNORDERED_ACCESS

ALResult CreateWriteToUavPS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( WriteToUav.ps )
	};

	auto input = Tr2ShaderSignatureAL()
					 .Add( Tr2ShaderRegisterAL::UAV_TEXTURE2D, 1 );

	return shader.Create( PIXEL_SHADER, bytecode, input, "", renderContext );
}

#endif

#if TRINITY_PLATFORM_SUPPORTS_MSAA_SAMPLE

ALResult CreateLoadMsaaTexturePS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( LoadMsaaTexture.ps )
	};

	auto input = Tr2ShaderSignatureAL()
					 .Add( Tr2ShaderRegisterAL::SRV_TEXTURE2DMS, 0 );

	return shader.Create( PIXEL_SHADER, bytecode, input, "", renderContext );
}

#endif

}

TEST_F( Rendering, CanClearBackBuffer )
{
	ENSURE_GPU_OR_SKIP
	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 8 ), 1.0f ) );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );
}

TEST_F( Rendering, CanRenderASingleTriangle )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
	};
	const uint32_t vbStride = 3 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanRenderTriangleStrip )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		0.5f,
		0.5f,
		0.0f,
	};
	const uint32_t vbStride = 3 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xffff0000 | ( ( g & 0xff ) << 8 ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLE_STRIP ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanRenderIndexedTriangles )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		0.5f,
		0.5f,
		0.0f,
	};
	const uint32_t vbStride = 3 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	uint16_t indices[] = { 0, 1, 2, 1, 2, 3 };
	Tr2BufferAL ib;
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( indices ) / sizeof( indices[0] ), Tr2GpuUsage::INDEX_BUFFER, Tr2CpuUsage::NONE, indices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff550000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetIndices( ib ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawIndexedPrimitive( 4, 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetIndices( Tr2BufferAL() ) );
}

TEST_F( Rendering, CanReorderInputsToVertexShader )
{
	ENSURE_GPU_OR_SKIP
	// This test case checks if AL will correctly match (Position, TexCoord) vertex layout
	// to (TexCoord, Position) vertex input (notice the different order here). This test
	// mostly makes sence for platforms that don't provide out of the box layout matching
	// (these are OpenGL and Orbis).

	uint8_t vsBytecode[] = {
#include INCLUDE_SHADER_CODE( TexCoordAndPosition.vs )
	};

	auto vsInput = Tr2ShaderSignatureAL()
					   .Add( Tr2VertexDefinition::TEXCOORD, 0, 0, Tr2ShaderPipelineInputAL::FLOAT, 2 )
					   .Add( Tr2VertexDefinition::POSITION, 0, 1, Tr2ShaderPipelineInputAL::FLOAT, 3 );

	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( vs.Create( VERTEX_SHADER, vsBytecode, vsInput, "", *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateOutputTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanSampleTexture )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t texturePixels0[] = {
		0xff00ff00,
		0xff0000ff,
		0xff00ff00,
		0xff0000ff,
		0xffff0000,
		0x00ffffff,
		0xffff0000,
		0x00ffffff,
		0xff00ff00,
		0xff0000ff,
		0xff00ff00,
		0xff0000ff,
		0xffff0000,
		0x00ffffff,
		0xffff0000,
		0x00ffffff,
	};
	Tr2SubresourceData textureData[1];
	textureData[0].m_sysMem = texturePixels0;
	textureData[0].m_sysMemPitch = 16;
	textureData[0].m_sysMemSlicePitch = sizeof( texturePixels0 );

	Tr2TextureAL tex;
	ASSERT_HRESULT_SUCCEEDED( tex.Create( Tr2BitmapDimensions( 4, 4, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2GpuUsage::SHADER_RESOURCE, textureData, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_POINT,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, tex ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}


TEST_F( Rendering, CanSampleMipMappedTexture )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t texturePixels0[] = {
		0xff00ff00,
		0xff0000ff,
		0xff00ff00,
		0xff0000ff,
		0xffff0000,
		0x00ffffff,
		0xffff0000,
		0x00ffffff,
		0xff00ff00,
		0xff0000ff,
		0xff00ff00,
		0xff0000ff,
		0xffff0000,
		0x00ffffff,
		0xffff0000,
		0x00ffffff,
	};
	uint32_t texturePixels1[] = {
		0xff00ff00,
		0xff0000ff,
		0xffff0000,
		0x00ffffff,
	};
	uint32_t texturePixels2[] = {
		0xff00ff00,
	};
	Tr2SubresourceData textureData[3];
	textureData[0].m_sysMem = texturePixels0;
	textureData[0].m_sysMemPitch = 16;
	textureData[0].m_sysMemSlicePitch = sizeof( texturePixels0 );
	textureData[1].m_sysMem = texturePixels1;
	textureData[1].m_sysMemPitch = 8;
	textureData[1].m_sysMemSlicePitch = sizeof( texturePixels1 );
	textureData[2].m_sysMem = texturePixels2;
	textureData[2].m_sysMemPitch = 4;
	textureData[2].m_sysMemSlicePitch = sizeof( texturePixels2 );

	Tr2TextureAL tex;
	ASSERT_HRESULT_SUCCEEDED( tex.Create( Tr2BitmapDimensions( 4, 4, 3, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2GpuUsage::SHADER_RESOURCE, textureData, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		Tr2SamplerStateAL sampl;
		ASSERT_HRESULT_SUCCEEDED( sampl.Create(
			Tr2SamplerDescription(
				Tr2RenderContextEnum::TF_LINEAR,
				Tr2RenderContextEnum::TA_WRAP,
				1,
				float( ( g & 0xff ) / 128 ),
				std::numeric_limits<float>::max() ),
			*renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, tex ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanPassConstantBufferToRendering )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyWithPerObjectDataVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
	};
	const uint32_t vbStride = 3 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	Tr2ConstantBufferAL cb;
	ASSERT_HRESULT_SUCCEEDED( cb.Create( sizeof( PerObjectData ), *renderContext ) );


	uint32_t g = 127;

	auto frame = [&] {
		PerObjectData* data;
		ASSERT_HRESULT_SUCCEEDED( cb.Lock( (void**)&data, *renderContext ) );
		data->x = float( g % 100 ) / 100.0f - 0.5f;
		data->y = 0;
		ASSERT_HRESULT_SUCCEEDED( cb.Unlock( *renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff00ff00 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, Tr2RenderContextEnum::VERTEX_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( Tr2ConstantBufferAL(), Tr2RenderContextEnum::VERTEX_SHADER, 0 ) );
}

TEST_F( Rendering, CanDoInstancedRendering )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateInstancedRenderingVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.25f,
		-0.25f,
		0.0f,
		-0.25f,
		0.25f,
		0.0f,
		0.25f,
		-0.25f,
		0.0f,
		0.25f,
		0.25f,
		0.0f,
	};
	const uint32_t vbStride = 3 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	uint16_t indices[] = { 0, 1, 2, 1, 2, 3 };
	Tr2BufferAL ib;
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( indices ) / sizeof( indices[0] ), Tr2GpuUsage::INDEX_BUFFER, Tr2CpuUsage::NONE, indices, *renderContext ) );

	float instances[] = {
		-0.5f,
		0.2f,
		0.5f,
		-0.2f,
	};
	const uint32_t instanceVbStride = 2 * sizeof( float );
	Tr2BufferAL instanceVb;
	ASSERT_HRESULT_SUCCEEDED( instanceVb.Create( instanceVbStride, sizeof( instances ) / instanceVbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, instances, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::POSITION, 8, 1, 1 );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff00ff00 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 1, instanceVb, 0, instanceVbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetIndices( ib ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawIndexedInstanced( 4, 0, 2, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 1, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanClearRenderTarget )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,

		0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
		0.5f,
		0.5f,
		0.0f,
		1.0f,
		1.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_POINT,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( 128, 64, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2GpuUsage::RENDER_TARGET | Tr2GpuUsage::SHADER_RESOURCE, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 8 ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( Tr2TextureAL() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 16 ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopRenderTarget() );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, rt ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanRenderToRenderTarget )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	Tr2ShaderAL psFill;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( psFill, *renderContext ) );

	Tr2ShaderAL shadersFill[] = { vs, psFill };
	Tr2ShaderProgramAL spFill;
	ASSERT_HRESULT_SUCCEEDED( spFill.Create( shadersFill, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,

		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_POINT,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( 128, 64, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2GpuUsage::RENDER_TARGET | Tr2GpuUsage::SHADER_RESOURCE, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 8 ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( Tr2TextureAL() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 0 ), 1.0f ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( spFill ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopRenderTarget() );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, rt ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanRenderToMsaaRenderTarget )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	Tr2ShaderAL psFill;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( psFill, *renderContext ) );

	Tr2ShaderAL shadersFill[] = { vs, psFill };
	Tr2ShaderProgramAL spFill;
	ASSERT_HRESULT_SUCCEEDED( spFill.Create( shadersFill, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,

		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_POINT,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( 128, 64, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2MsaaDesc( 4 ), Tr2GpuUsage::RENDER_TARGET, *renderContext ) );

	Tr2TextureAL readableRt;
	ASSERT_HRESULT_SUCCEEDED( readableRt.Create( Tr2BitmapDimensions( 128, 64, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2GpuUsage::RENDER_TARGET | Tr2GpuUsage::SHADER_RESOURCE, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 8 ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( Tr2TextureAL() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 0 ), 1.0f ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( spFill ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopRenderTarget() );

		ASSERT_HRESULT_SUCCEEDED( rt.Resolve( readableRt, *renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, readableRt ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}


TEST_F( Rendering, CanClearDepthBuffer )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		1.0f,
	};
	const uint32_t vbStride = 3 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	auto backBuffer = renderContext->GetDefaultBackBuffer();

	Tr2TextureAL depthBuffer;
	ASSERT_HRESULT_SUCCEEDED( depthBuffer.Create( Tr2BitmapDimensions( backBuffer.GetWidth(), backBuffer.GetHeight(), 1, Tr2RenderContextEnum::PIXEL_FORMAT_D24_UNORM_S8_UINT ), Tr2GpuUsage::DEPTH_STENCIL, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( depthBuffer ) );
		float depth = float( g & 0xff ) / 255.f;
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET | Tr2RenderContextEnum::CLEARFLAGS_ZBUFFER, 0xff000000 | ( g & 0xff ), depth ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZFUNC, Tr2RenderContextEnum::CMP_LESSEQUAL ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanRenderIntoDepthBuffer )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateOutputTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		1.0f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		0.0f,

		0.5f,
		-0.5f,
		0.5f,
		1.0f,
		1.0f,
		0.5f,
		0.5f,
		0.5f,
		1.0f,
		1.0f,
		-0.5f,
		-0.5f,
		0.5f,
		1.0f,
		1.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	auto backBuffer = renderContext->GetDefaultBackBuffer();

	Tr2TextureAL depthBuffer;
	ASSERT_HRESULT_SUCCEEDED( depthBuffer.Create( Tr2BitmapDimensions( backBuffer.GetWidth(), backBuffer.GetHeight(), 1, Tr2RenderContextEnum::PIXEL_FORMAT_D24_UNORM_S8_UINT ), Tr2GpuUsage::DEPTH_STENCIL, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( depthBuffer ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET | Tr2RenderContextEnum::CLEARFLAGS_ZBUFFER, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZWRITEENABLE, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZFUNC, Tr2RenderContextEnum::CMP_LESSEQUAL ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanSampleDepthBuffer )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateOutputTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL ps2;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps2, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	Tr2ShaderAL shaders2[] = { vs, ps2 };
	Tr2ShaderProgramAL sp2;
	ASSERT_HRESULT_SUCCEEDED( sp2.Create( shaders2, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		1.0f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		0.0f,

		0.5f,
		-0.5f,
		0.5f,
		1.0f,
		1.0f,
		0.5f,
		0.5f,
		0.5f,
		1.0f,
		1.0f,
		-0.5f,
		-0.5f,
		0.5f,
		1.0f,
		1.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	float quad[] = {
		0,
		0,
		0,
		0,
		1,
		0,
		1,
		0,
		0,
		0,
		1,
		0,
		0,
		1,
		1,

		1,
		0,
		0,
		1,
		1,
		0,
		1,
		0,
		0,
		0,
		1,
		1,
		0,
		1,
		0,
	};
	Tr2BufferAL quadVb;
	ASSERT_HRESULT_SUCCEEDED( quadVb.Create( vbStride, sizeof( quad ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, quad, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_POINT,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	auto backBuffer = renderContext->GetDefaultBackBuffer();

	Tr2TextureAL depthBuffer;
	ASSERT_HRESULT_SUCCEEDED( depthBuffer.Create(
		Tr2BitmapDimensions( backBuffer.GetWidth(), backBuffer.GetHeight(), 1, Tr2RenderContextEnum::PIXEL_FORMAT_D24_UNORM_S8_UINT ),
		Tr2GpuUsage::DEPTH_STENCIL | Tr2GpuUsage::SHADER_RESOURCE,
		*renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( depthBuffer ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET | Tr2RenderContextEnum::CLEARFLAGS_ZBUFFER, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZWRITEENABLE, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZFUNC, Tr2RenderContextEnum::CMP_LESSEQUAL ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );

		renderContext->SetReadOnlyDepth( true );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZWRITEENABLE, 0 ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, quadVb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, depthBuffer ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );

		renderContext->SetReadOnlyDepth( false );

		ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	renderContext->SetReadOnlyDepth( false );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanRenderASingleTriangleWithDrawPrimitiveUP )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
	};

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitiveUP( 1, vertices, sizeof( float ) * 3 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanRenderIndexedTrianglesWith16BitDrawIndexedPrimitiveUP )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		0.5f,
		0.5f,
		0.0f,
	};
	uint16_t indices[] = { 0, 1, 2, 1, 2, 3 };

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff550000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawIndexedPrimitiveUP( 4, 2, indices, vertices, sizeof( float ) * 3 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetIndices( Tr2BufferAL() ) );
}

TEST_F( Rendering, CanRenderIndexedTrianglesWith32BitDrawIndexedPrimitiveUP )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		0.5f,
		0.5f,
		0.0f,
	};
	uint32_t indices[] = { 0, 1, 2, 1, 2, 3 };

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff550000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawIndexedPrimitiveUP( 4, 2, indices, vertices, sizeof( float ) * 3 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetIndices( Tr2BufferAL() ) );
}

TEST_F( Rendering, CanUseOcclusionQueries )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyWithPerObjectDataVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
	};
	float verticesBg[] = {
		-0.5f,
		-0.5f,
		0.5f,
		-0.5f,
		0.5f,
		0.5f,
		0.5f,
		-0.5f,
		0.5f,
	};
	const uint32_t vbStride = 3 * sizeof( float );

	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2BufferAL vbBg;
	ASSERT_HRESULT_SUCCEEDED( vbBg.Create( vbStride, sizeof( verticesBg ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, verticesBg, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	Tr2ConstantBufferAL cb;
	ASSERT_HRESULT_SUCCEEDED( cb.Create( sizeof( PerObjectData ), *renderContext ) );

	Tr2OcclusionQueryAL queryOccluded;
	ASSERT_HRESULT_SUCCEEDED( queryOccluded.Create( *renderContext ) );
	Tr2OcclusionQueryAL queryTotal;
	ASSERT_HRESULT_SUCCEEDED( queryTotal.Create( *renderContext ) );

	uint32_t g = 127;
	uint32_t occludedPixelCount = 0;
	uint32_t totalPixelCount = 0;

	bool issueQueries = true;

	auto backBuffer = renderContext->GetDefaultBackBuffer();

	Tr2TextureAL depthBuffer;
	ASSERT_HRESULT_SUCCEEDED( depthBuffer.Create( Tr2BitmapDimensions( backBuffer.GetWidth(), backBuffer.GetHeight(), 1, Tr2RenderContextEnum::PIXEL_FORMAT_D24_UNORM_S8_UINT ), Tr2GpuUsage::DEPTH_STENCIL, *renderContext ) );

	auto frame = [&] {
		PerObjectData* data;
		ASSERT_HRESULT_SUCCEEDED( cb.Lock( (void**)&data, *renderContext ) );
		data->x = float( g % 100 ) / 100.0f - 0.5f;
		data->y = 0;
		ASSERT_HRESULT_SUCCEEDED( cb.Unlock( *renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( depthBuffer ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET | Tr2RenderContextEnum::CLEARFLAGS_ZBUFFER, 0xff00ff00 | ( g & 0xff ) << 16, 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, Tr2RenderContextEnum::VERTEX_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZWRITEENABLE, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZFUNC, Tr2RenderContextEnum::CMP_LESSEQUAL ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );

		ASSERT_HRESULT_SUCCEEDED( cb.Lock( (void**)&data, *renderContext ) );
		data->x = 0;
		data->y = 0;
		ASSERT_HRESULT_SUCCEEDED( cb.Unlock( *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, Tr2RenderContextEnum::VERTEX_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vbBg, 0, vbStride ) );

		if( issueQueries )
		{
			ASSERT_HRESULT_SUCCEEDED( queryOccluded.Begin( *renderContext ) );
			ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
			ASSERT_HRESULT_SUCCEEDED( queryOccluded.End( *renderContext ) );

			ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
			ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_COLORWRITEENABLE, 0 ) );
			ASSERT_HRESULT_SUCCEEDED( queryTotal.Begin( *renderContext ) );
			ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
			ASSERT_HRESULT_SUCCEEDED( queryTotal.End( *renderContext ) );
			ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 1 ) );
			ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_COLORWRITEENABLE, 0xf ) );
		}
		else
		{
			ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		}
		ALResult resultOccluded = queryOccluded.GetPixelCount( *renderContext, occludedPixelCount );
		ASSERT_HRESULT_SUCCEEDED( resultOccluded );
		ALResult resultTotal = queryTotal.GetPixelCount( *renderContext, totalPixelCount );
		ASSERT_HRESULT_SUCCEEDED( resultTotal );
		issueQueries = resultOccluded == S_OK && resultTotal == S_OK;

		ASSERT_HRESULT_SUCCEEDED( cb.Lock( (void**)&data, *renderContext ) );
		data->x = 0.5f;
		data->y = totalPixelCount ? float( occludedPixelCount ) / float( totalPixelCount ) : 0;
		ASSERT_HRESULT_SUCCEEDED( cb.Unlock( *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, Tr2RenderContextEnum::VERTEX_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );

		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( Tr2ConstantBufferAL(), Tr2RenderContextEnum::VERTEX_SHADER, 0 ) );
}

TEST_F( Rendering, CanUseViewport )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
	};

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t g = 127;

	Tr2Viewport viewport( 250, 250 );

	uint32_t renderStates[] = {
		Tr2RenderContextEnum::RS_ZENABLE,
		0,
		Tr2RenderContextEnum::RS_CULLMODE,
		Tr2RenderContextEnum::CULLMODE_NONE,
	};

	Tr2Viewport bkViewport;
	ASSERT_HRESULT_SUCCEEDED( renderContext->GetViewport( bkViewport ) );

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff00ff00 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderStates( renderStates, 2 ) );
		viewport.m_x = float( g );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetViewport( viewport ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitiveUP( 1, vertices, sizeof( float ) * 3 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetViewport( bkViewport ) );
}

TEST_F( Rendering, CanPerformAlphaBlend )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	const uint32_t textureSize = 128;
	uint32_t texturePixels0[textureSize * textureSize];

	auto toBytes = []( float x ) { return 0xff & uint32_t( x * 255.f ); };
	for( uint32_t j = 0; j < textureSize; ++j )
	{
		float y = float( j ) / textureSize;
		for( uint32_t i = 0; i < textureSize; ++i )
		{
			float x = float( i ) / textureSize;
			texturePixels0[i + j * textureSize] = ( toBytes( sqrt( 1 - x * x - y * y ) ) << 24 ) |
				( toBytes( 1 - x ) << 16 ) |
				( toBytes( 1 - y ) << 8 );
		}
	}
	Tr2SubresourceData textureData[1];
	textureData[0].m_sysMem = texturePixels0;
	textureData[0].m_sysMemPitch = textureSize * 4;
	textureData[0].m_sysMemSlicePitch = sizeof( texturePixels0 );

	Tr2TextureAL tex;
	ASSERT_HRESULT_SUCCEEDED( tex.Create( Tr2BitmapDimensions( textureSize, textureSize, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2GpuUsage::SHADER_RESOURCE, textureData, *renderContext ) );

	float border[4] = { 0 };
	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_LINEAR,
			Tr2RenderContextEnum::TF_LINEAR,
			Tr2RenderContextEnum::TF_POINT,
			false,
			Tr2RenderContextEnum::TA_CLAMP,
			Tr2RenderContextEnum::TA_CLAMP,
			Tr2RenderContextEnum::TA_WRAP,
			0.0f,
			1,
			Tr2RenderContextEnum::CMP_ALWAYS,
			border,
			0.0f,
			0.0f ),
		*renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLE_STRIP ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_SRCBLEND, Tr2RenderContextEnum::BM_SRCALPHA ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_DESTBLEND, Tr2RenderContextEnum::BM_INVSRCALPHA ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, tex ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
}

TEST_F( Rendering, CanGenerateRenderTargetMips )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureMipFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( 128, 64, 0, Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_FLOAT ), Tr2GpuUsage::RENDER_TARGET | Tr2GpuUsage::SHADER_RESOURCE, *renderContext ) );

	Tr2ShaderAL psFill;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( psFill, *renderContext ) );

	Tr2ShaderAL shadersFill[] = { vs, psFill };
	Tr2ShaderProgramAL spFill;
	ASSERT_HRESULT_SUCCEEDED( spFill.Create( shadersFill, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,

		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2BufferAL quads[8];
	float quadVertices[] = {
		-0.85f,
		-0.1f,
		0.0f,
		0.0f,
		1.0f,
		-0.85f,
		0.1f,
		0.0f,
		0.0f,
		0.0f,
		-0.65f,
		-0.1f,
		0.0f,
		1.0f,
		1.0f,
		-0.65f,
		0.1f,
		0.0f,
		1.0f,
		0.0f,
	};

	for( uint32_t i = 0; i < 8; ++i )
	{
		ASSERT_HRESULT_SUCCEEDED( quads[i].Create( vbStride, sizeof( quadVertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, quadVertices, *renderContext ) );
		for( uint32_t j = 0; j < 4; ++j )
		{
			quadVertices[j * 5] += 0.21f;
		}
	}

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2ConstantBufferAL cb;
	ASSERT_HRESULT_SUCCEEDED( cb.Create( sizeof( PerObjectData ), *renderContext ) );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	float border[4] = { 0 };
	Tr2SamplerStateAL sampler;
	Tr2SamplerDescription samplerDesc(
		Tr2RenderContextEnum::TF_POINT,
		Tr2RenderContextEnum::TF_POINT,
		Tr2RenderContextEnum::TF_POINT,
		false,
		Tr2RenderContextEnum::TA_CLAMP,
		Tr2RenderContextEnum::TA_CLAMP,
		Tr2RenderContextEnum::TA_WRAP,
		0.0f,
		1,
		Tr2RenderContextEnum::CMP_ALWAYS,
		border,
		0.0f,
		std::numeric_limits<float>::max() );
	ASSERT_HRESULT_SUCCEEDED( sampler.Create( samplerDesc, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 8 ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( Tr2TextureAL() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 0 ), 1.0f ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( spFill ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopRenderTarget() );

		ASSERT_HRESULT_SUCCEEDED( rt.GenerateMipMaps( *renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, rt ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampler ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLE_STRIP ) );
		for( uint32_t i = 0; i < 8; ++i )
		{
			void* data;
			ASSERT_HRESULT_SUCCEEDED( cb.Lock( &data, *renderContext ) );
			static_cast<PerObjectData*>( data )->x = float( i );
			ASSERT_HRESULT_SUCCEEDED( cb.Unlock( *renderContext ) );
			ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, Tr2RenderContextEnum::PIXEL_SHADER, 0 ) );
			ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, quads[i], 0, vbStride ) );
			ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		}
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanCopyRenderTargetRegion )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	Tr2ShaderAL psFill;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( psFill, *renderContext ) );

	Tr2ShaderAL shadersFill[] = { vs, psFill };
	Tr2ShaderProgramAL spFill;
	ASSERT_HRESULT_SUCCEEDED( spFill.Create( shadersFill, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,

		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_POINT,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( 128, 64, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2GpuUsage::RENDER_TARGET, *renderContext ) );

	Tr2TextureAL rt2;
	ASSERT_HRESULT_SUCCEEDED( rt2.Create( Tr2BitmapDimensions( 256, 256, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2GpuUsage::RENDER_TARGET | Tr2GpuUsage::SHADER_RESOURCE, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 16 ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( Tr2TextureAL() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 0 ), 1.0f ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( spFill ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 8 ), 1.0f ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopRenderTarget() );

		Tr2TextureSubresource src( 0 );
		src.SetRect( 20, 15, 64, 64 );
		Tr2TextureSubresource dst( 0 );
		dst.SetRect( 64, 32, 64 + src.m_box.right - src.m_box.left, 32 + src.m_box.bottom - src.m_box.top );
		ASSERT_HRESULT_SUCCEEDED( rt2.CopySubresourceRegion( dst, rt, src, *renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, rt2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}


TEST_F( Rendering, CanSampleBc1Texture )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	const uint32_t width = 128;
	const uint32_t height = 128;

	uint32_t texturePixels0[] = {
#include "Dxt1Image.h"
	};
	Tr2SubresourceData textureData[1];
	textureData[0].m_sysMem = texturePixels0;
	textureData[0].m_sysMemPitch = sizeof( texturePixels0 ) / height * 4; // *4 because it's a compressed format
	textureData[0].m_sysMemSlicePitch = sizeof( texturePixels0 );

	Tr2TextureAL tex;
	ASSERT_HRESULT_SUCCEEDED( tex.Create( Tr2BitmapDimensions( width, height, 1, Tr2RenderContextEnum::PIXEL_FORMAT_BC1_UNORM ), Tr2GpuUsage::SHADER_RESOURCE, textureData, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_POINT,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, tex ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLE_STRIP ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
}

TEST_F( Rendering, CanPassDynamicConstantBufferToRendering )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyWithPerObjectDataVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
	};
	const uint32_t vbStride = 3 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	Tr2ConstantBufferAL cb;
	ASSERT_HRESULT_SUCCEEDED( cb.Create( sizeof( PerObjectData ), Tr2ConstantUsageAL::ONE_SHOT, nullptr, *renderContext ) );


	uint32_t g = 127;

	auto frame = [&] {
		PerObjectData* data;
		ASSERT_HRESULT_SUCCEEDED( cb.Lock( (void**)&data, *renderContext ) );
		data->x = float( g % 100 ) / 100.0f - 0.5f;
		data->y = 0;
		ASSERT_HRESULT_SUCCEEDED( cb.Unlock( *renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff00ff00 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, Tr2RenderContextEnum::VERTEX_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( Tr2ConstantBufferAL(), Tr2RenderContextEnum::VERTEX_SHADER, 0 ) );
}

TEST_F( Rendering, CanSampleBc2Texture )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	const uint32_t width = 128;
	const uint32_t height = 128;

	uint32_t texturePixels0[] = {
#include "Dxt3Image.h"
	};
	Tr2SubresourceData textureData[1];
	textureData[0].m_sysMem = texturePixels0;
	textureData[0].m_sysMemPitch = sizeof( texturePixels0 ) / height * 4; // *4 because it's a compressed format
	textureData[0].m_sysMemSlicePitch = sizeof( texturePixels0 );

	Tr2TextureAL tex;
	ASSERT_HRESULT_SUCCEEDED( tex.Create( Tr2BitmapDimensions( width, height, 1, Tr2RenderContextEnum::PIXEL_FORMAT_BC2_UNORM ), Tr2GpuUsage::SHADER_RESOURCE, textureData, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_POINT,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, tex ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLE_STRIP ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
}


TEST_F( Rendering, CanSampleBc3Texture )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	const uint32_t width = 128;
	const uint32_t height = 128;

	uint32_t texturePixels0[] = {
#include "Dxt5Image.h"
	};
	Tr2SubresourceData textureData[1];
	textureData[0].m_sysMem = texturePixels0;
	textureData[0].m_sysMemPitch = sizeof( texturePixels0 ) / height * 4; // *4 because it's a compressed format
	textureData[0].m_sysMemSlicePitch = sizeof( texturePixels0 );

	Tr2TextureAL tex;
	ASSERT_HRESULT_SUCCEEDED( tex.Create( Tr2BitmapDimensions( width, height, 1, Tr2RenderContextEnum::PIXEL_FORMAT_BC3_UNORM ), Tr2GpuUsage::SHADER_RESOURCE, textureData, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_POINT,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, tex ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLE_STRIP ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
}


TEST_F( Rendering, CanSampleVolumeTexture )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleVolumeTexturePS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	const uint32_t width = 32;
	const uint32_t height = 32;
	const uint32_t depth = 32;

	static uint32_t texturePixels0[] = {
#include "XrgbVolume.h"
	};
	Tr2SubresourceData textureData[1];
	textureData[0].m_sysMem = texturePixels0;
	textureData[0].m_sysMemPitch = sizeof( texturePixels0 ) / depth / height;
	textureData[0].m_sysMemSlicePitch = sizeof( texturePixels0 ) / depth;

	Tr2TextureAL tex;
	ASSERT_HRESULT_SUCCEEDED( tex.Create( Tr2BitmapDimensions( Tr2RenderContextEnum::TEX_TYPE_3D, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8X8_UNORM, width, height, depth, 1 ), Tr2GpuUsage::SHADER_RESOURCE, textureData, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_LINEAR,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	uint32_t g = 127;


	Tr2ConstantBufferAL cb;
	ASSERT_HRESULT_SUCCEEDED( cb.Create( sizeof( PerObjectData ), *renderContext ) );

	auto frame = [&] {
		PerObjectData* data;
		ASSERT_HRESULT_SUCCEEDED( cb.Lock( (void**)&data, *renderContext ) );
		data->x = float( g % 100 ) / 100.0f - 0.5f;
		data->y = 0;
		ASSERT_HRESULT_SUCCEEDED( cb.Unlock( *renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 8 ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, tex ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, Tr2RenderContextEnum::PIXEL_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLE_STRIP ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
}


TEST_F( Rendering, CanSampleBc3VolumeTexture )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleVolumeTexturePS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	const uint32_t width = 32;
	const uint32_t height = 32;
	const uint32_t depth = 32;

	uint32_t texturePixels0[] = {
#include "Dxt5Volume.h"
	};
	Tr2SubresourceData textureData[1];
	textureData[0].m_sysMem = texturePixels0;
	textureData[0].m_sysMemPitch = sizeof( texturePixels0 ) / depth / height * 4; // *4 because it's a compressed format
	textureData[0].m_sysMemSlicePitch = sizeof( texturePixels0 ) / depth;

	Tr2TextureAL tex;
	ASSERT_HRESULT_SUCCEEDED( tex.Create( Tr2BitmapDimensions( Tr2RenderContextEnum::TEX_TYPE_3D, Tr2RenderContextEnum::PIXEL_FORMAT_BC3_UNORM, width, height, depth, 1 ), Tr2GpuUsage::SHADER_RESOURCE, textureData, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_LINEAR,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	uint32_t g = 127;


	Tr2ConstantBufferAL cb;
	ASSERT_HRESULT_SUCCEEDED( cb.Create( sizeof( PerObjectData ), *renderContext ) );

	auto frame = [&] {
		PerObjectData* data;
		ASSERT_HRESULT_SUCCEEDED( cb.Lock( (void**)&data, *renderContext ) );
		data->x = float( g % 100 ) / 100.0f - 0.5f;
		data->y = 0;
		ASSERT_HRESULT_SUCCEEDED( cb.Unlock( *renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, tex ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, Tr2RenderContextEnum::PIXEL_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLE_STRIP ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
}

TEST_F( Rendering, CanSampleUnassignedTexture )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLE_STRIP ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
}

// A device reset, after a resize or a return from the background, destroys every AL resource first
// (TriDevice::RefreshDeviceResources). What an unset texture reads from has to be there again.
TEST_F( Rendering, UnassignedTextureIsBlackAfterDeviceReset )
{
	ENSURE_GPU_OR_SKIP
	using namespace Tr2RenderContextEnum;

	DestroyDeviceResources( AL_MEMORY_VIDEO | AL_MEMORY_MANAGED );
	renderContext->ReleaseDeviceResources();
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetPresentParameters( 0, presentParameters ) );
#if TRINITY_PLATFORM == TRINITY_VULKAN
	// Drivers can read black where nothing was bound, so the picture alone does not tell.
	ASSERT_NE( VkImageView( VK_NULL_HANDLE ), renderContext->GetDummyImageViewVulkan() );
#endif

	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );
	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );
	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	// Position and texture coordinate, over the whole target
	const float vertices[] = {
		-1.0f, -1.0f, 0.0f, 0.0f, 1.0f,
		-1.0f, 1.0f, 0.0f, 0.0f, 0.0f,
		1.0f, -1.0f, 0.0f, 1.0f, 1.0f,
		1.0f, 1.0f, 0.0f, 1.0f, 0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );
	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );
	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	const uint32_t size = 8;
	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( size, size, 1, PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::READ, *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->PushRenderTarget() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( Tr2TextureAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetViewport( Tr2Viewport( size, size ) ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( CLEARFLAGS_TARGET, 0xffff0000, 1.0f ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ZENABLE, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ALPHABLENDENABLE, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_CULLMODE, CULLMODE_NONE ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( TOP_TRIANGLE_STRIP ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->PopRenderTarget() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );

	const void* mapped = nullptr;
	uint32_t pitch = 0;
	ASSERT_HRESULT_SUCCEEDED( rt.MapForReading( Tr2TextureSubresource( 0 ), mapped, pitch, *renderContext ) );
	ASSERT_NE( nullptr, mapped );
	const uint8_t* pixel = static_cast<const uint8_t*>( mapped ) + size / 2 * pitch + size / 2 * 4;
	EXPECT_EQ( 0, pixel[0] );
	EXPECT_EQ( 0, pixel[1] );
	EXPECT_EQ( 0, pixel[2] ) << "the target was cleared to red";
	rt.UnmapForReading( *renderContext );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( TOP_TRIANGLES ) );
}

TEST_F( Rendering, CanLockTextureTwice )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices1[] = {
		-0.75f,
		-0.25f,
		0.0f,
		1.0f,
		1.0f,
		-0.75f,
		0.25f,
		0.0f,
		1.0f,
		0.0f,
		-0.25f,
		-0.25f,
		0.0f,
		0.0f,
		1.0f,
		-0.25f,
		0.25f,
		0.0f,
		0.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb1;
	ASSERT_HRESULT_SUCCEEDED( vb1.Create( vbStride, sizeof( vertices1 ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices1, *renderContext ) );


	float vertices2[] = {
		0.25f,
		-0.25f,
		0.0f,
		1.0f,
		1.0f,
		0.25f,
		0.25f,
		0.0f,
		1.0f,
		0.0f,
		0.75f,
		-0.25f,
		0.0f,
		0.0f,
		1.0f,
		0.75f,
		0.25f,
		0.0f,
		0.0f,
		0.0f,
	};
	Tr2BufferAL vb2;
	ASSERT_HRESULT_SUCCEEDED( vb2.Create( vbStride, sizeof( vertices2 ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices2, *renderContext ) );



	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t texturePixels0[] = {
		0xff00ff00,
	};
	Tr2SubresourceData textureData[1];
	textureData[0].m_sysMem = texturePixels0;
	textureData[0].m_sysMemPitch = 4;
	textureData[0].m_sysMemSlicePitch = sizeof( texturePixels0 );

	Tr2TextureAL tex;
	ASSERT_HRESULT_SUCCEEDED( tex.Create( Tr2BitmapDimensions( 1, 1, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE, textureData, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_POINT,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLE_STRIP ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );

		void* data;
		uint32_t pitch;
		ASSERT_HRESULT_SUCCEEDED( tex.MapForWriting( Tr2TextureSubresource( 0 ), data, pitch, *renderContext ) );
		*reinterpret_cast<uint32_t*>( data ) = 0xffff0000;
		tex.UnmapForWriting( *renderContext );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, tex ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb1, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );

		ASSERT_HRESULT_SUCCEEDED( tex.MapForWriting( Tr2TextureSubresource( 0 ), data, pitch, *renderContext ) );
		*reinterpret_cast<uint32_t*>( data ) = 0xff00ff00;
		tex.UnmapForWriting( *renderContext );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb2, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );


		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanSampleSrgbTexture )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t texturePixels0[] = {
		0xffffffff,
		0xff7f7f7f,
		0xff7f7f7f,
		0xffffffff,
		0xff000000,
		0xff7f7f7f,
		0xff7f7f7f,
		0xff000000,
		0xffffffff,
		0xff7f7f7f,
		0xff7f7f7f,
		0xffffffff,
		0xff000000,
		0xff7f7f7f,
		0xff7f7f7f,
		0xff000000,
	};
	Tr2SubresourceData textureData[1];
	textureData[0].m_sysMem = texturePixels0;
	textureData[0].m_sysMemPitch = 16;
	textureData[0].m_sysMemSlicePitch = sizeof( texturePixels0 );

	Tr2TextureAL tex;
	ASSERT_HRESULT_SUCCEEDED( tex.Create( Tr2BitmapDimensions( 4, 4, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2GpuUsage::SHADER_RESOURCE, textureData, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_POINT,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLE_STRIP ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, tex, Tr2RenderContextEnum::COLOR_SPACE_SRGB ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanOutputToSrgbTarget )
{
	ENSURE_GPU_OR_SKIP
#if TRINITY_PLATFORM == TRINITY_VULKAN && defined( __ANDROID__ )
	// An sRGB view of the back buffer needs this extension, which comes from Android's
	// own Vulkan loader, not from the GPU driver. The device is asked here, not the
	// backend: an E_NOTIMPL on a device that has the extension is a failure.
	{
		uint32_t count = 0;
		ASSERT_EQ( VK_SUCCESS, vkEnumerateDeviceExtensionProperties( renderContext->m_physicalDevice, nullptr, &count, nullptr ) );
		std::vector<VkExtensionProperties> extensions( count );
		ASSERT_EQ( VK_SUCCESS, vkEnumerateDeviceExtensionProperties( renderContext->m_physicalDevice, nullptr, &count, extensions.data() ) );
		if( std::none_of( extensions.begin(), extensions.end(), []( const VkExtensionProperties& extension ) {
				return strcmp( extension.extensionName, VK_KHR_SWAPCHAIN_MUTABLE_FORMAT_EXTENSION_NAME ) == 0;
			} ) )
		{
			GTEST_SKIP() << "The device has no " << VK_KHR_SWAPCHAIN_MUTABLE_FORMAT_EXTENSION_NAME;
		}
	}
#endif
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t texturePixels0[] = {
		0xffffffff,
		0xff7f7f7f,
		0xff7f7f7f,
		0xffffffff,
		0xff000000,
		0xff7f7f7f,
		0xff7f7f7f,
		0xff000000,
		0xffffffff,
		0xff7f7f7f,
		0xff7f7f7f,
		0xffffffff,
		0xff000000,
		0xff7f7f7f,
		0xff7f7f7f,
		0xff000000,
	};
	Tr2SubresourceData textureData[1];
	textureData[0].m_sysMem = texturePixels0;
	textureData[0].m_sysMemPitch = 16;
	textureData[0].m_sysMemSlicePitch = sizeof( texturePixels0 );

	Tr2TextureAL tex;
	ASSERT_HRESULT_SUCCEEDED( tex.Create( Tr2BitmapDimensions( 4, 4, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2GpuUsage::SHADER_RESOURCE, textureData, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_POINT,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 8 ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLE_STRIP ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_SRGBWRITEENABLE, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, tex, Tr2RenderContextEnum::COLOR_SPACE_SRGB ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_SRGBWRITEENABLE, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

#if TRINITY_PLATFORM_SUPPORTS_UNORDERED_ACCESS

TEST_F( Rendering, CanUsePsUavs )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateWriteToUavPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );


	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	Tr2TextureAL rwTexture;
	// R8G8B8A8, not B8G8R8A8: the Vulkan spec's mandatory storage-image formats are the
	// RGBA orderings, and the Adreno 740 offers STORAGE_IMAGE on this one and not on the
	// BGRA sibling. The format is incidental to what this test is about -- a pixel shader
	// writing a UAV -- so it takes the one every device must support rather than skipping
	// the feature on devices that fully support it. Raytracing.cpp does the same for its
	// UAV result textures. Nothing here reads bytes: the clear colour is float RGBA and the
	// shader writes .rgba, both channel-semantic, not byte-order-dependent.
	ASSERT_HRESULT_SUCCEEDED( rwTexture.Create( Tr2BitmapDimensions( 64, 64, 1, PIXEL_FORMAT_R8G8B8A8_UNORM ), Tr2GpuUsage::SHADER_RESOURCE | Tr2GpuUsage::UNORDERED_ACCESS, *renderContext ) );

	float quad[] = {
		0,
		0,
		0,
		0,
		1,
		0,
		1,
		0,
		0,
		0,
		1,
		0,
		0,
		1,
		1,

		1,
		0,
		0,
		1,
		1,
		0,
		1,
		0,
		0,
		0,
		1,
		1,
		0,
		1,
		0,
	};
	Tr2BufferAL quadVb;
	ASSERT_HRESULT_SUCCEEDED( quadVb.Create( vbStride, sizeof( quad ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, quad, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_POINT,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );


	Tr2ShaderAL ps2;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps2, *renderContext ) );

	Tr2ShaderAL shaders2[] = { vs, ps2 };
	Tr2ShaderProgramAL sp2;
	ASSERT_HRESULT_SUCCEEDED( sp2.Create( shaders2, 2, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );

		float clearColor[] = { 0, float( g & 0xff ) / 255.f, 0, 0 };
		ASSERT_HRESULT_SUCCEEDED( renderContext->ClearUav( rwTexture, 0, clearColor ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( Tr2RenderContextEnum::PIXEL_SHADER, 1, rwTexture ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, quadVb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, rwTexture ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, sampl ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}


TEST_F( Rendering, CanDrawIndirect )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
	};
	const uint32_t vbStride = 3 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	struct
	{
		uint32_t vertexCountPerInstance;
		uint32_t instanceCount;
		uint32_t startVertexLocation;
		uint32_t startInstanceLocation;
	} indirectArgs = { 3, 1, 0, 0 };

	Tr2BufferAL indirectArgsBuffer;
	ASSERT_HRESULT_SUCCEEDED( indirectArgsBuffer.Create( Tr2BufferDescriptionAL( PIXEL_FORMAT_R32_UINT, sizeof( indirectArgs ) / 4, Tr2GpuUsage::UNORDERED_ACCESS | Tr2GpuUsage::DRAW_INDIRECT_ARGS, Tr2CpuUsage::NONE ), &indirectArgs, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawInstancedIndirect( indirectArgsBuffer, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

#endif


TEST_F( Rendering, CanWriteToVB )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
	};
	const uint32_t vbStride = 3 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::WRITE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );

		void* vbData;
		ASSERT_HRESULT_SUCCEEDED( vb.MapForWriting( vbData, *renderContext ) );
		vertices[3] = -0.5f + float( g & 0xff ) / 255;
		memcpy( vbData, vertices, sizeof( vertices ) );
		vb.UnmapForWriting( *renderContext );

		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanWriteToDynamicVB )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
	};
	const uint32_t vbStride = 3 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::WRITE_OFTEN, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );

		void* vbData;
		ASSERT_HRESULT_SUCCEEDED( vb.MapForWriting( vbData, *renderContext ) );
		vertices[3] = -0.5f + float( g & 0xff ) / 255;
		memcpy( vbData, vertices, sizeof( vertices ) );
		vb.UnmapForWriting( *renderContext );

		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 8 ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanWriteToDynamicVBWithoutSynchronization )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
	};

	const uint32_t vbStride = 3 * sizeof( float );
	Tr2BufferAL vb;

	uint32_t capacity = 30;

	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride * capacity, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::WRITE_OFTEN | Tr2CpuUsage::NON_SYNCRONIZED_WRITE, nullptr, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t g = 127;

	uint32_t offset = 0;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );

		offset += uint32_t( sizeof( vertices ) );
		if( offset >= vb.GetSize() )
		{
			offset = 0;
		}

		void* vbData;
		ASSERT_HRESULT_SUCCEEDED( vb.MapForWriting( vbData, *renderContext ) );

		vertices[3] = -0.5f + float( g & 0xff ) / 255;
		memcpy( static_cast<uint8_t*>( vbData ) + offset, vertices, sizeof( vertices ) );
		vb.UnmapForWriting( *renderContext );

		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 8 ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, offset, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

TEST_F( Rendering, CanHaveMissingIAElements )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateOutputTexCoordPS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
	};
	const uint32_t vbStride = 3 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( g & 0xff ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

#if TRINITY_PLATFORM_SUPPORTS_MSAA_SAMPLE

TEST_F( Rendering, CanLoadMsaaRenderTarget )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );

	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateLoadMsaaTexturePS( ps, *renderContext ) );

	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	Tr2ShaderAL psFill;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( psFill, *renderContext ) );

	Tr2ShaderAL shadersFill[] = { vs, psFill };
	Tr2ShaderProgramAL spFill;
	ASSERT_HRESULT_SUCCEEDED( spFill.Create( shadersFill, 2, *renderContext ) );

	float vertices[] = {
		-0.5f,
		-0.5f,
		0.0f,
		0.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,

		0.5f,
		-0.5f,
		0.0f,
		1.0f,
		1.0f,
		-0.5f,
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		0.5f,
		0.5f,
		0.0f,
		1.0f,
		0.0f,
	};
	const uint32_t vbStride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, sizeof( vertices ) / vbStride, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );

	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	Tr2SamplerStateAL sampl;
	ASSERT_HRESULT_SUCCEEDED( sampl.Create(
		Tr2SamplerDescription(
			Tr2RenderContextEnum::TF_POINT,
			Tr2RenderContextEnum::TA_WRAP,
			1,
			0.0f,
			0.0f ),
		*renderContext ) );

	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( 128, 64, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2MsaaDesc( 4 ), Tr2GpuUsage::RENDER_TARGET | Tr2GpuUsage::SHADER_RESOURCE, *renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 8 ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( Tr2TextureAL() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 0 ), 1.0f ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( spFill ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopRenderTarget() );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, rt ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		g++;
	};

	RunLoop( frame );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

// Draws the four vertices with `sampler` on the first `width` x `height` pixels of `rt` and reads the
// one in the middle, 0xAABBGGRR.
static void SampleInTheMiddle( Tr2PrimaryRenderContextAL& renderContext, Tr2ShaderProgramAL& sp, Tr2VertexLayoutAL& layout, Tr2BufferAL& vb, Tr2TextureAL& texture, Tr2SamplerStateAL& sampler, Tr2TextureAL& rt, uint32_t width, uint32_t height, uint32_t& pixel )
{
	ASSERT_HRESULT_SUCCEEDED( renderContext.BeginScene() );
	ASSERT_HRESULT_SUCCEEDED( renderContext.PushRenderTarget() );
	ASSERT_HRESULT_SUCCEEDED( renderContext.SetRenderTarget( rt ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.PushDepthStencil() );
	ASSERT_HRESULT_SUCCEEDED( renderContext.SetDepthStencil( Tr2TextureAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.Clear( CLEARFLAGS_TARGET, 0xff000000, 1.0f ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.SetViewport( Tr2Viewport( width, height ) ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.SetStreamSource( 0, vb, 0, 5 * sizeof( float ) ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.SetVertexLayout( layout ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.SetShaderProgram( sp ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.SetTopology( TOP_TRIANGLE_STRIP ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.SetRenderState( RS_ZENABLE, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.SetRenderState( RS_ALPHABLENDENABLE, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.SetRenderState( RS_CULLMODE, CULLMODE_NONE ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.SetSrv( PIXEL_SHADER, 0, texture ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.SetSampler( PIXEL_SHADER, 0, sampler ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.DrawPrimitive( 0, 2 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.PopDepthStencil() );
	ASSERT_HRESULT_SUCCEEDED( renderContext.PopRenderTarget() );
	ASSERT_HRESULT_SUCCEEDED( renderContext.EndScene() );

	const void* mapped = nullptr;
	uint32_t pitch = 0;
	ASSERT_HRESULT_SUCCEEDED( rt.MapForReading( Tr2TextureSubresource( 0 ), mapped, pitch, renderContext ) );
	memcpy( &pixel, static_cast<const uint8_t*>( mapped ) + height / 2 * pitch + width / 2 * 4, sizeof( pixel ) );
	rt.UnmapForReading( renderContext );
}

// Which mip levels a sampler reads, for each combination of filters the effects use. Every level of
// the texture holds one value, 20 apart, so the pixel says what was sampled. All backends follow
// Direct3D's rules: one anisotropic filter makes all three anisotropic, and a mip filter of NONE
// stays on the most detailed level. The anisotropic cases sample whole levels: how a driver blends
// two of them there is its own business, and NVIDIA's DX12 and Vulkan drivers differ in it.
TEST_F( Rendering, SamplesTheMipLevelsOfEveryFilter )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );
	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );
	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	const uint32_t LEVELS = 7;
	const uint32_t TEXELS = 64;
	std::vector<uint32_t> pixels[LEVELS];
	Tr2SubresourceData data[LEVELS];
	for( uint32_t level = 0; level < LEVELS; ++level )
	{
		const uint32_t size = TEXELS >> level;
		pixels[level].assign( size * size, 0xff000000 | ( ( level + 1 ) * 20 * 0x010101 ) );
		data[level] = { pixels[level].data(), size * 4, size * size * 4 };
	}
	Tr2TextureAL texture;
	ASSERT_HRESULT_SUCCEEDED( texture.Create( Tr2BitmapDimensions( TEXELS, TEXELS, LEVELS, PIXEL_FORMAT_R8G8B8A8_UNORM ), Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, data, *renderContext ) );

	const uint32_t RT_SIZE = 64;
	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( RT_SIZE, RT_SIZE, 1, PIXEL_FORMAT_R8G8B8A8_UNORM ), Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::READ, *renderContext ) );

	// The whole texture over the whole viewport, x y z u v.
	const float vertices[] = { -1, -1, 0, 0, 1, -1, 1, 0, 0, 0, 1, -1, 0, 1, 1, 1, 1, 0, 1, 0 };
	const uint32_t stride = 5 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( stride, 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );
	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );
	Tr2VertexLayoutAL layout;
	ASSERT_HRESULT_SUCCEEDED( layout.Create( definition, *renderContext ) );

	struct
	{
		TextureFilter min, mag, mip;
		uint32_t anisotropy;
		float bias;
		uint32_t width, height; // pixels the 64 x 64 texels are drawn on
		float level;            // the one Direct3D samples
	} const cases[] = {
		{ TF_LINEAR, TF_LINEAR, TF_LINEAR, 1, 0.f, 16, 16, 2.f },
		{ TF_LINEAR, TF_LINEAR, TF_LINEAR, 1, 0.5f, 16, 16, 2.5f },
		{ TF_LINEAR, TF_LINEAR, TF_LINEAR, 1, -0.5f, 16, 16, 1.5f },
		{ TF_LINEAR, TF_LINEAR, TF_POINT, 1, 0.25f, 16, 16, 2.f },
		{ TF_LINEAR, TF_LINEAR, TF_NONE, 1, 0.f, 16, 16, 0.f },
		{ TF_ANISOTROPIC, TF_ANISOTROPIC, TF_ANISOTROPIC, 16, 0.f, 16, 16, 2.f },
		{ TF_ANISOTROPIC, TF_ANISOTROPIC, TF_ANISOTROPIC, 16, 1.f, 16, 16, 3.f },
		{ TF_ANISOTROPIC, TF_LINEAR, TF_LINEAR, 16, 0.f, 64, 16, 0.f },
		{ TF_ANISOTROPIC, TF_LINEAR, TF_POINT, 16, 0.f, 64, 16, 0.f },
		{ TF_ANISOTROPIC, TF_LINEAR, TF_NONE, 16, 0.f, 16, 16, 0.f },
		// Squeezed in one direction: isotropic filters go by the coarse one, anisotropic by the fine one.
		{ TF_LINEAR, TF_LINEAR, TF_LINEAR, 1, 0.f, 64, 16, 2.f },
		{ TF_ANISOTROPIC, TF_ANISOTROPIC, TF_ANISOTROPIC, 16, 0.f, 64, 16, 0.f },
		{ TF_LINEAR, TF_ANISOTROPIC, TF_LINEAR, 16, 0.f, 64, 16, 0.f },
	};
	for( const auto& c : cases )
	{
		const float border[4] = { 0 };
		Tr2SamplerStateAL sampler;
		ASSERT_HRESULT_SUCCEEDED( sampler.Create( Tr2SamplerDescription( c.min, c.mag, c.mip, false, TA_CLAMP, TA_CLAMP, TA_CLAMP, c.bias, c.anisotropy, CMP_ALWAYS, border, 0.f, std::numeric_limits<float>::max() ), *renderContext ) );

		uint32_t pixel = 0;
		ASSERT_NO_FATAL_FAILURE( SampleInTheMiddle( *renderContext, sp, layout, vb, texture, sampler, rt, c.width, c.height, pixel ) );
		EXPECT_NEAR( c.level, ( pixel & 0xff ) / 20.f - 1.f, 0.1f )
			<< "min " << c.min << " mag " << c.mag << " mip " << c.mip << ", anisotropy " << c.anisotropy
			<< ", bias " << c.bias << ", on " << c.width << " x " << c.height;
	}

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

// For the tests of a render state: draws quads that fill a small target of their own, with the
// colour ( u, v, 0, 1 ) of their vertices, and counts the pixels.
struct QuadsOnATarget
{
	static const uint32_t SIZE_IN_PIXELS = 64;
	static const uint32_t PIXELS = SIZE_IN_PIXELS * SIZE_IN_PIXELS;
	static const uint32_t STRIDE = 5 * sizeof( float );

	Tr2ShaderProgramAL m_program;
	Tr2BufferAL m_vertices;
	Tr2VertexLayoutAL m_layout;
	Tr2TextureAL m_target;
	Tr2TextureAL m_depth;

	// `vertices` holds four per quad, a triangle strip: x y z u v.
	void Create( const float* vertices, uint32_t quads, Tr2PrimaryRenderContextAL& renderContext )
	{
		Tr2ShaderAL vs;
		ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, renderContext ) );
		Tr2ShaderAL ps;
		ASSERT_HRESULT_SUCCEEDED( CreateOutputTexCoordPS( ps, renderContext ) );
		Tr2ShaderAL shaders[] = { vs, ps };
		ASSERT_HRESULT_SUCCEEDED( m_program.Create( shaders, 2, renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( m_vertices.Create( STRIDE, quads * 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, renderContext ) );
		Tr2VertexDefinition definition;
		definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
		definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );
		ASSERT_HRESULT_SUCCEEDED( m_layout.Create( definition, renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( m_target.Create( Tr2BitmapDimensions( SIZE_IN_PIXELS, SIZE_IN_PIXELS, 1, PIXEL_FORMAT_R8G8B8A8_UNORM ), Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::READ, renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( m_depth.Create( Tr2BitmapDimensions( SIZE_IN_PIXELS, SIZE_IN_PIXELS, 1, PIXEL_FORMAT_D32_FLOAT ), Tr2GpuUsage::DEPTH_STENCIL, renderContext ) );
	}

	void Begin( uint32_t clearColor, Tr2PrimaryRenderContextAL& renderContext )
	{
		ASSERT_HRESULT_SUCCEEDED( renderContext.BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext.PushRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext.PushDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext.SetRenderTarget( m_target ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.SetDepthStencil( m_depth ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.Clear( CLEARFLAGS_TARGET | CLEARFLAGS_ZBUFFER, clearColor, 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.SetStreamSource( 0, m_vertices, 0, STRIDE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.SetVertexLayout( m_layout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.SetShaderProgram( m_program ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.SetTopology( TOP_TRIANGLE_STRIP ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.SetRenderState( RS_CULLMODE, CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.SetRenderState( RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.SetRenderState( RS_ZENABLE, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.SetRenderState( RS_ZWRITEENABLE, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.SetRenderState( RS_ZFUNC, CMP_ALWAYS ) );
	}

	// Ends the drawing and returns how many pixels hold `color` in the bits of `mask`.
	void End( uint32_t color, uint32_t mask, uint32_t& count, Tr2PrimaryRenderContextAL& renderContext )
	{
		ASSERT_HRESULT_SUCCEEDED( renderContext.PopDepthStencil() );
		ASSERT_HRESULT_SUCCEEDED( renderContext.PopRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext.SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.SetShaderProgram( Tr2ShaderProgramAL() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext.EndScene() );

		const void* mapped = nullptr;
		uint32_t pitch = 0;
		ASSERT_HRESULT_SUCCEEDED( m_target.MapForReading( Tr2TextureSubresource( 0 ), mapped, pitch, renderContext ) );
		count = 0;
		for( uint32_t y = 0; y < SIZE_IN_PIXELS; ++y )
		{
			const uint32_t* row = reinterpret_cast<const uint32_t*>( static_cast<const uint8_t*>( mapped ) + y * pitch );
			count += uint32_t( std::count_if( row, row + SIZE_IN_PIXELS, [=]( uint32_t pixel ) { return ( pixel & mask ) == color; } ) );
		}
		m_target.UnmapForReading( renderContext );
	}
};

// Depth bias, constant and by slope, on two copies of one sloping quad. The copies have the same
// depth everywhere, so whether the second is seen is up to the bias alone. Shadow maps are drawn with
// it, to keep a surface from shadowing itself in stripes. Vulkan ignored all of these states.
TEST_F( Rendering, DepthBiasMovesASurface )
{
	ENSURE_GPU_OR_SKIP
	// The first is black, the second red.
	const float vertices[] = {
		-1, -1, 0.3f, 0, 0, -1, 1, 0.3f, 0, 0, 1, -1, 0.7f, 0, 0, 1, 1, 0.7f, 0, 0,
		-1, -1, 0.3f, 1, 0, -1, 1, 0.3f, 1, 0, 1, -1, 0.7f, 1, 0, 1, 1, 0.7f, 1, 0
	};
	QuadsOnATarget quads;
	ASSERT_NO_FATAL_FAILURE( quads.Create( vertices, 2, *renderContext ) );

	auto bits = []( float f ) {
		uint32_t u;
		memcpy( &u, &f, sizeof( u ) );
		return u;
	};

	struct
	{
		CompareFunc compare;
		float constant, slope;
		bool seen;
	} const cases[] = {
		{ CMP_LESS, 0.f, 0.f, false },
		{ CMP_LESSEQUAL, 0.f, 0.f, true },
		{ CMP_LESS, -64.f, 0.f, true },
		{ CMP_LESSEQUAL, 64.f, 0.f, false },
		{ CMP_LESS, 0.f, -1.f, true },
		{ CMP_LESSEQUAL, 0.f, 1.f, false },
		{ CMP_LESS, 0.f, 0.f, false },
	};
	for( const auto& c : cases )
	{
		ASSERT_NO_FATAL_FAILURE( quads.Begin( 0xff00ff00, *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ZFUNC, c.compare ) );
		EXPECT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_DEPTHBIAS, bits( c.constant ) ) );
		EXPECT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_SLOPESCALEDEPTHBIAS, bits( c.slope ) ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 4, 2 ) );
		EXPECT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_DEPTHBIAS, 0 ) );
		EXPECT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_SLOPESCALEDEPTHBIAS, 0 ) );
		uint32_t count = 0;
		ASSERT_NO_FATAL_FAILURE( quads.End( c.seen ? 0x0000ff : 0, 0xffffff, count, *renderContext ) );
		EXPECT_EQ( QuadsOnATarget::PIXELS + 0, count ) << "compare " << c.compare << ", bias " << c.constant << ", slope " << c.slope;
	}
}

// With clipping off, what lies outside the depth range is drawn, at the range's edge. The sun's shadow
// map relies on it for casters in front of a split's near plane. Vulkan clipped them away.
TEST_F( Rendering, DepthClipOffDrawsWhatLiesOutsideTheDepthRange )
{
	ENSURE_GPU_OR_SKIP
	// Red in front of the near plane, green behind the far plane.
	const float vertices[] = {
		-1, -1, -0.5f, 1, 0, -1, 1, -0.5f, 1, 0, 1, -1, -0.5f, 1, 0, 1, 1, -0.5f, 1, 0,
		-1, -1, 1.5f, 0, 1, -1, 1, 1.5f, 0, 1, 1, -1, 1.5f, 0, 1, 1, 1, 1.5f, 0, 1
	};
	QuadsOnATarget quads;
	ASSERT_NO_FATAL_FAILURE( quads.Create( vertices, 2, *renderContext ) );

	struct
	{
		bool clip;
		uint32_t quad;
		CompareFunc compare; // against the cleared depth of 1
		bool seen;
	} const cases[] = {
		{ true, 0, CMP_ALWAYS, false },
		{ true, 1, CMP_ALWAYS, false },
		{ false, 0, CMP_LESS, true },
		{ false, 1, CMP_EQUAL, true },
		{ true, 0, CMP_ALWAYS, false },
	};
	for( const auto& c : cases )
	{
		ASSERT_NO_FATAL_FAILURE( quads.Begin( 0xff000000, *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ZFUNC, c.compare ) );
		EXPECT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_DEPTH_CLIP_ENABLE, c.clip ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( c.quad * 4, 2 ) );
		EXPECT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_DEPTH_CLIP_ENABLE, 1 ) );
		uint32_t count = 0;
		ASSERT_NO_FATAL_FAILURE( quads.End( !c.seen ? 0 : c.quad == 0 ? 0x0000ff : 0x00ff00, 0xffffff, count, *renderContext ) );
		EXPECT_EQ( QuadsOnATarget::PIXELS + 0, count ) << "clip " << c.clip << ", quad " << c.quad;
	}
}

// The alpha channel's own blend factors count only while RS_SEPARATEALPHABLENDENABLE is on; otherwise
// alpha blends as colour does. On Vulkan, naming one switched it on for good.
TEST_F( Rendering, SeparateAlphaBlendIsSwitchedOnAndOff )
{
	ENSURE_GPU_OR_SKIP
	const float vertices[] = { -1, -1, 0.5f, 1, 0, -1, 1, 0.5f, 1, 0, 1, -1, 0.5f, 1, 0, 1, 1, 0.5f, 1, 0 };
	QuadsOnATarget quads;
	ASSERT_NO_FATAL_FAILURE( quads.Create( vertices, 1, *renderContext ) );

	// Colour keeps the target's 0; alpha becomes the shader's 1 with its own factors, and keeps the
	// target's 0x40 with colour's.
	const bool separate[] = { false, true, false, true };
	for( bool on : separate )
	{
		ASSERT_NO_FATAL_FAILURE( quads.Begin( 0x40000000, *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ALPHABLENDENABLE, 1 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_BLENDOP, BO_ADD ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_SRCBLEND, BM_ZERO ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_DESTBLEND, BM_ONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_BLENDOPALPHA, BO_ADD ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_SRCBLENDALPHA, BM_ONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_DESTBLENDALPHA, BM_ZERO ) );
		EXPECT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_SEPARATEALPHABLENDENABLE, on ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
		EXPECT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_SEPARATEALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ALPHABLENDENABLE, 0 ) );
		uint32_t count = 0;
		ASSERT_NO_FATAL_FAILURE( quads.End( on ? 0xff000000 : 0x40000000, 0xffffffff, count, *renderContext ) );
		EXPECT_EQ( QuadsOnATarget::PIXELS + 0, count ) << "separate " << on;
	}
}

// The three border colours a static sampler can have. Vulkan gave every sampler the transparent one.
TEST_F( Rendering, SamplesTheBorderColor )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );
	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );
	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	const uint32_t texels[4] = { 0xff0000ff, 0xff0000ff, 0xff0000ff, 0xff0000ff };
	Tr2SubresourceData data = { texels, 8, 16 };
	Tr2TextureAL texture;
	ASSERT_HRESULT_SUCCEEDED( texture.Create( Tr2BitmapDimensions( 2, 2, 1, PIXEL_FORMAT_R8G8B8A8_UNORM ), Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, &data, *renderContext ) );
	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( 16, 16, 1, PIXEL_FORMAT_R8G8B8A8_UNORM ), Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::READ, *renderContext ) );

	// Coordinates from 2 to 3, all outside the texture.
	const float vertices[] = { -1, -1, 0, 2, 3, -1, 1, 0, 2, 2, 1, -1, 0, 3, 3, 1, 1, 0, 3, 2 };
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( 5 * sizeof( float ), 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );
	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );
	Tr2VertexLayoutAL layout;
	ASSERT_HRESULT_SUCCEEDED( layout.Create( definition, *renderContext ) );

	struct
	{
		float color[4];
		uint32_t pixel;
	} const cases[] = {
		{ { 0, 0, 0, 0 }, 0x00000000 },
		{ { 0, 0, 0, 1 }, 0xff000000 },
		{ { 1, 1, 1, 1 }, 0xffffffff },
	};
	for( const auto& c : cases )
	{
		Tr2SamplerStateAL sampler;
		ASSERT_HRESULT_SUCCEEDED( sampler.Create( Tr2SamplerDescription( TF_LINEAR, TF_LINEAR, TF_LINEAR, false, TA_BORDER, TA_BORDER, TA_BORDER, 0.f, 1, CMP_ALWAYS, c.color, 0.f, std::numeric_limits<float>::max() ), *renderContext ) );
		uint32_t pixel = 0x12345678;
		ASSERT_NO_FATAL_FAILURE( SampleInTheMiddle( *renderContext, sp, layout, vb, texture, sampler, rt, 16, 16, pixel ) );
		EXPECT_EQ( c.pixel, pixel ) << std::hex << "wanted 0x" << c.pixel << ", got 0x" << pixel;
	}

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

// A shader that reads a texture nobody set gets black, as Direct3D's null view gives. The engine
// counts on it: a lens flare asks the fog map how much of the sun is covered after the scene has
// let go of it. Alpha is left out, Vulkan's stand-in for a 2D texture is opaque.
TEST_F( Rendering, ReadsBlackWhereNoTextureIsSet )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreateTexCoordAndPositionVS( vs, *renderContext ) );
	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );
	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( 16, 16, 1, PIXEL_FORMAT_R8G8B8A8_UNORM ), Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::READ, *renderContext ) );
	const float vertices[] = { -1, -1, 0, 0, 1, -1, 1, 0, 0, 0, 1, -1, 0, 1, 1, 1, 1, 0, 1, 0 };
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( 5 * sizeof( float ), 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );
	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );
	Tr2VertexLayoutAL layout;
	ASSERT_HRESULT_SUCCEEDED( layout.Create( definition, *renderContext ) );
	Tr2SamplerStateAL sampler;
	const float border[4] = {};
	ASSERT_HRESULT_SUCCEEDED( sampler.Create( Tr2SamplerDescription( TF_POINT, TF_POINT, TF_POINT, false, TA_CLAMP, TA_CLAMP, TA_CLAMP, 0.f, 1, CMP_ALWAYS, border, 0.f, std::numeric_limits<float>::max() ), *renderContext ) );

	Tr2TextureAL notSet;
	uint32_t pixel = 0x12345678;
	ASSERT_NO_FATAL_FAILURE( SampleInTheMiddle( *renderContext, sp, layout, vb, notSet, sampler, rt, 16, 16, pixel ) );
	EXPECT_EQ( 0u, pixel & 0xffffff ) << std::hex << "got 0x" << pixel;

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

// The widest texture an adapter says it takes can be made. 8192 is the least any device these
// backends run on offers; Vulkan used to answer 4096 for all of them.
TEST_F( Rendering, CanCreateTheWidestTexture )
{
	ENSURE_GPU_OR_SKIP
	unsigned width = 0;
	ASSERT_HRESULT_SUCCEEDED( Tr2VideoAdapterInfo::GetAdapterMaxTextureWidth( 0, width ) );
	EXPECT_GE( width, 8192u );
	Tr2TextureAL texture;
	EXPECT_HRESULT_SUCCEEDED( texture.Create( Tr2BitmapDimensions( width, 4, 1, PIXEL_FORMAT_R8G8B8A8_UNORM ), Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::NONE, *renderContext ) );
}

// The reflection probe draws a cube a face at a time. Vulkan cleared and drew the first face
// whichever one was named, so the reflections showed the last view drawn and five empty sides.
TEST_F( Rendering, RendersToEveryCubeFace )
{
	ENSURE_GPU_OR_SKIP
	Tr2ShaderAL vs;
	ASSERT_HRESULT_SUCCEEDED( CreatePositionOnlyVS( vs, *renderContext ) );
	Tr2ShaderAL ps;
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPS( ps, *renderContext ) );
	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	// The left half.
	const float vertices[] = { -1, -1, 0, -1, 1, 0, 0, -1, 0, 0, 1, 0 };
	const uint32_t stride = 3 * sizeof( float );
	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( stride, 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *renderContext ) );
	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	Tr2VertexLayoutAL layout;
	ASSERT_HRESULT_SUCCEEDED( layout.Create( definition, *renderContext ) );

	const uint32_t SIZE_IN_PIXELS = 16;
	Tr2TextureAL cube;
	ASSERT_HRESULT_SUCCEEDED( cube.Create( Tr2BitmapDimensions( TEX_TYPE_CUBE, PIXEL_FORMAT_R8G8B8A8_UNORM, SIZE_IN_PIXELS, SIZE_IN_PIXELS, 1, 1 ), Tr2GpuUsage::SHADER_RESOURCE | Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::READ, *renderContext ) );
	Tr2TextureAL other;
	ASSERT_HRESULT_SUCCEEDED( other.Create( Tr2BitmapDimensions( SIZE_IN_PIXELS, SIZE_IN_PIXELS, 1, PIXEL_FORMAT_R8G8B8A8_UNORM ), Tr2GpuUsage::SHADER_RESOURCE | Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::READ, *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->PushRenderTarget() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( Tr2TextureAL() ) );
	for( uint32_t face = 0; face < 6; ++face )
	{
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( cube, 0, face ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( CLEARFLAGS_TARGET, 0xff000000 | ( ( face + 1 ) * 20 * 0x010101 ), 1.0f ) );
		// Another target in between: the face has to come back with the texture.
		ASSERT_HRESULT_SUCCEEDED( renderContext->PushRenderTarget() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( other ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( CLEARFLAGS_TARGET, 0xff000000, 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->PopRenderTarget() );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetViewport( Tr2Viewport( SIZE_IN_PIXELS, SIZE_IN_PIXELS ) ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, stride ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( layout ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( TOP_TRIANGLE_STRIP ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ZENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ALPHABLENDENABLE, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_CULLMODE, CULLMODE_NONE ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 2 ) );
	}
	ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->PopRenderTarget() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );

	uint32_t drawn = 0;
	for( uint32_t face = 0; face < 6; ++face )
	{
		const void* mapped = nullptr;
		uint32_t pitch = 0;
		ASSERT_HRESULT_SUCCEEDED( cube.MapForReading( Tr2TextureSubresource( face, 0 ), mapped, pitch, *renderContext ) );
		const uint32_t* row = reinterpret_cast<const uint32_t*>( static_cast<const uint8_t*>( mapped ) + SIZE_IN_PIXELS / 2 * pitch );
		const uint32_t left = row[SIZE_IN_PIXELS / 4], right = row[SIZE_IN_PIXELS * 3 / 4];
		cube.UnmapForReading( *renderContext );
		const uint32_t cleared = 0xff000000 | ( ( face + 1 ) * 20 * 0x010101 );
		EXPECT_EQ( cleared, right ) << "face " << face << " was cleared to 0x" << std::hex << cleared << " and holds 0x" << right;
		if( face == 0 )
		{
			drawn = left;
		}
		EXPECT_NE( cleared, left ) << "nothing was drawn on face " << face;
		EXPECT_EQ( drawn, left ) << "face " << face;
	}

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

#endif