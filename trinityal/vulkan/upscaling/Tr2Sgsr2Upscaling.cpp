// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "Tr2Sgsr2Upscaling.h"
#include "../Tr2PrimaryRenderContextVulkan.h"
#include "../../include/Tr2ShaderAL.h"

#include <cmath>

namespace
{
// SPIR-V compiled by `cb sgsr2-shaders` from the HLSL in sgsr2/.
const uint8_t FULLSCREEN_VS[] = {
#include "sgsr2/sgsr2_fullscreen_vs.spv.h"
};
const uint8_t FS_CONVERT_PS[] = {
#include "sgsr2/sgsr2_fs_convert_ps.spv.h"
};
const uint8_t FS_UPSCALE_PS[] = {
#include "sgsr2/sgsr2_fs_upscale_ps.spv.h"
};
const uint8_t CS_CONVERT[] = {
#include "sgsr2/sgsr2_cs_convert.spv.h"
};
const uint8_t CS_ACTIVATE[] = {
#include "sgsr2/sgsr2_cs_activate.spv.h"
};
const uint8_t CS_UPSCALE[] = {
#include "sgsr2/sgsr2_cs_upscale.spv.h"
};

// sgsr2_common.hlsli's Sgsr2Constants.
struct Sgsr2Constants
{
	float clipToPrevClip[16];
	float renderSizeAndRcp[4];
	float displaySizeAndRcp[4];
	float jitterAndScale[4];
	float frameParams[4];
};

const uint32_t COMPUTE_GROUP_SIZE = 8;

// One triangle that covers the whole target.
const float FULLSCREEN_TRIANGLE[] = {
	-1.0f, -1.0f, 0.0f,
	-1.0f, 3.0f, 0.0f,
	3.0f, -1.0f, 0.0f,
};

// The 2-pass history keeps its lerp floor once the camera has been still this many frames, as the
// upstream sample does.
const uint32_t STILL_FRAMES_FOR_LERP_FLOOR = 5;
const float STILL_LERP_FLOOR = 0.3f;
const float STILL_CAMERA_THRESHOLD = 1e-5f;

Tr2ShaderSignatureAL ResourceSignature( uint32_t textures, uint32_t storageImages, const Tr2ShaderThreadGroupSizeAL* threadGroup = nullptr )
{
	Tr2ShaderSignatureAL signature;
	signature.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 );
	signature.Add( Tr2ShaderRegisterAL::SAMPLER, 0, 1 );
	signature.Add( Tr2ShaderRegisterAL::SAMPLER, 1, 1 );
	for( uint32_t i = 0; i < textures; ++i )
	{
		signature.Add( Tr2ShaderRegisterAL::SRV_TEXTURE2D, i, 1 );
	}
	for( uint32_t i = 0; i < storageImages; ++i )
	{
		signature.Add( Tr2ShaderRegisterAL::UAV_TEXTURE2D, i, 1 );
	}
	if( threadGroup )
	{
		signature.Add( *threadGroup );
	}
	return signature;
}

template <size_t N>
ALResult CreateComputeProgram( Tr2ShaderProgramAL& program, const uint8_t ( &bytecode )[N], uint32_t textures, uint32_t storageImages, const char* name, Tr2PrimaryRenderContextAL& renderContext )
{
	const Tr2ShaderThreadGroupSizeAL threadGroup( COMPUTE_GROUP_SIZE, COMPUTE_GROUP_SIZE, 1 );
	Tr2ShaderAL shader;
	FORWARD_HR( shader.Create( Tr2RenderContextEnum::COMPUTE_SHADER, bytecode, ResourceSignature( textures, storageImages, &threadGroup ), name, renderContext ) );
	return program.Create( &shader, 1, renderContext );
}

template <size_t V, size_t P>
ALResult CreateFragmentProgram( Tr2ShaderProgramAL& program, const uint8_t ( &vs )[V], const uint8_t ( &ps )[P], uint32_t textures, const char* name, Tr2PrimaryRenderContextAL& renderContext )
{
	Tr2ShaderAL shaders[2];
	const auto vertexInput = Tr2ShaderSignatureAL().Add( Tr2VertexDefinition::POSITION, 0, 0, Tr2ShaderPipelineInputAL::FLOAT, 3 );
	FORWARD_HR( shaders[0].Create( Tr2RenderContextEnum::VERTEX_SHADER, vs, vertexInput, name, renderContext ) );
	FORWARD_HR( shaders[1].Create( Tr2RenderContextEnum::PIXEL_SHADER, ps, ResourceSignature( textures, 0 ), name, renderContext ) );
	return program.Create( shaders, 2, renderContext );
}

float UpscalingRatio( Tr2UpscalingAL::Setting setting )
{
	switch( setting )
	{
	case Tr2UpscalingAL::Setting::QUALITY:
		return 1.5f;
	case Tr2UpscalingAL::Setting::BALANCED:
		return 1.7f;
	case Tr2UpscalingAL::Setting::PERFORMANCE:
		return 2.0f;
	default:
		CCP_LOGERR( "SGSR2: invalid upscaling setting %d; upscaling by 1.0", int( setting ) );
		return 1.0f;
	}
}

uint32_t GroupCount( uint32_t size )
{
	return ( size + COMPUTE_GROUP_SIZE - 1 ) / COMPUTE_GROUP_SIZE;
}
}

Tr2Sgsr2UpscalingTechnique::Tr2Sgsr2UpscalingTechnique( Tr2RenderContextAL& renderContext, Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, bool frameGeneration, uint32_t adapter ) :
	Tr2UpscalingTechniqueAL( renderContext, technique, setting, frameGeneration, adapter )
{
	SanitizeState();
}

std::vector<Tr2UpscalingAL::Setting> Tr2Sgsr2UpscalingTechnique::GetAvailableSettings() const
{
	return {
		Tr2UpscalingAL::Setting::QUALITY,
		Tr2UpscalingAL::Setting::BALANCED,
		Tr2UpscalingAL::Setting::PERFORMANCE,
	};
}

bool Tr2Sgsr2UpscalingTechnique::IsTemporal() const
{
	return true;
}

bool Tr2Sgsr2UpscalingTechnique::IsAvailable() const
{
	const Tr2PrimaryRenderContextAL& primary = m_renderContext.GetPrimaryRenderContext();
	if( !primary.IsValid() )
	{
		return false;
	}
	if( m_technique == Tr2UpscalingAL::Technique::SGSR2_CS )
	{
		return primary.m_enabledFeatures.shaderStorageImageWriteWithoutFormat == VK_TRUE;
	}
	return true;
}

Tr2UpscalingContextAL* Tr2Sgsr2UpscalingTechnique::CreateContextInstance( Tr2UpscalingAL::UpscalingContextParams params )
{
	return new Tr2Sgsr2UpscalingContext( m_technique == Tr2UpscalingAL::Technique::SGSR2_CS, m_setting, params );
}

Tr2Sgsr2UpscalingContext::Tr2Sgsr2UpscalingContext( bool compute, Tr2UpscalingAL::Setting setting, Tr2UpscalingAL::UpscalingContextParams params ) :
	Tr2UpscalingContextAL( setting, false, params ),
	m_compute( compute ),
	m_historyIndex( 0 ),
	m_hasHistory( false ),
	m_cameraStillFrames( 0 ),
	m_previousPreExposure( 0.0f ),
	m_previousCamera{}
{
	m_upscaling = UpscalingRatio( setting );
	m_renderWidth = Tr2UpscalingAL::ConvertDisplaySizeToRenderSize( m_displayWidth, m_upscaling );
	m_renderHeight = Tr2UpscalingAL::ConvertDisplaySizeToRenderSize( m_displayHeight, m_upscaling );
	m_jitterSequence = Tr2UpscalingAL::GenerateHaltonSequence( uint32_t( std::ceil( 8.0f * m_upscaling * m_upscaling ) ), 2, 3 );

	auto& renderContext = params.renderContext.GetPrimaryRenderContext();
	m_constants.Create( sizeof( Sgsr2Constants ), Tr2ConstantUsageAL::REUSABLE, nullptr, renderContext );
	m_pointClamp.Create( Tr2SamplerDescription( Tr2RenderContextEnum::TextureFilter::TF_POINT, Tr2RenderContextEnum::TextureAddressMode::TA_CLAMP ), renderContext );
	m_linearClamp.Create( Tr2SamplerDescription( Tr2RenderContextEnum::TextureFilter::TF_LINEAR, Tr2RenderContextEnum::TextureAddressMode::TA_CLAMP ), renderContext );

	const auto renderSize = [&]( Tr2RenderContextEnum::PixelFormat format ) { return Tr2BitmapDimensions( m_renderWidth, m_renderHeight, 1, format ); };
	const auto displaySize = [&]( Tr2RenderContextEnum::PixelFormat format ) { return Tr2BitmapDimensions( m_displayWidth, m_displayHeight, 1, format ); };
	const auto storage = Tr2GpuUsage::Type( Tr2GpuUsage::SHADER_RESOURCE | Tr2GpuUsage::UNORDERED_ACCESS );
	// The fragment variant's history is drawn into, and cleared as a storage image before its first use.
	const auto target = Tr2GpuUsage::Type( Tr2GpuUsage::RENDER_TARGET | Tr2GpuUsage::SHADER_RESOURCE | Tr2GpuUsage::UNORDERED_ACCESS );

	if( m_compute )
	{
		CreateComputeProgram( m_csConvert, CS_CONVERT, 4, 2, "SGSR2 convert", renderContext );
		CreateComputeProgram( m_csActivate, CS_ACTIVATE, 3, 2, "SGSR2 activate", renderContext );
		CreateComputeProgram( m_csUpscale, CS_UPSCALE, 3, 2, "SGSR2 upscale", renderContext );
		m_yCoCg.Create( renderSize( Tr2RenderContextEnum::PIXEL_FORMAT_R32_UINT ), storage, renderContext );
		m_motionDepthAlpha.Create( renderSize( Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_FLOAT ), storage, renderContext );
		m_motionDepthClip.Create( renderSize( Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_FLOAT ), storage, renderContext );
		for( auto& luma : m_lumaHistory )
		{
			luma.Create( renderSize( Tr2RenderContextEnum::PIXEL_FORMAT_R32_UINT ), storage, renderContext );
		}
		for( auto& history : m_history )
		{
			history.Create( displaySize( Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_FLOAT ), storage, renderContext );
		}
	}
	else
	{
		CreateFragmentProgram( m_fsConvert, FULLSCREEN_VS, FS_CONVERT_PS, 2, "SGSR2 convert", renderContext );
		CreateFragmentProgram( m_fsUpscale, FULLSCREEN_VS, FS_UPSCALE_PS, 3, "SGSR2 upscale", renderContext );
		Tr2VertexDefinition definition;
		definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
		m_triangleLayout.Create( definition, renderContext );
		m_motionDepthClip.Create( renderSize( Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_FLOAT ), Tr2GpuUsage::Type( Tr2GpuUsage::RENDER_TARGET | Tr2GpuUsage::SHADER_RESOURCE ), renderContext );
		for( auto& history : m_history )
		{
			history.Create( displaySize( Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_FLOAT ), target, renderContext );
		}
	}
}

bool Tr2Sgsr2UpscalingContext::HasSharpening() const
{
	return false;
}

void Tr2Sgsr2UpscalingContext::UpdateJitter()
{
	m_jitterIndex = ( m_jitterIndex + 1 ) % uint32_t( m_jitterSequence.size() );
	m_jitterX = m_jitterSequence[m_jitterIndex].first;
	m_jitterY = m_jitterSequence[m_jitterIndex].second;
}

uint32_t Tr2Sgsr2UpscalingContext::GetDispatchRequirements() const
{
	uint32_t requirements = Tr2UpscalingAL::DispatchRequirements::VELOCITY | Tr2UpscalingAL::DispatchRequirements::DEPTH;
	if( m_compute )
	{
		requirements |= Tr2UpscalingAL::DispatchRequirements::OPAQUE_ONLY;
	}
	return requirements;
}

bool Tr2Sgsr2UpscalingContext::IsCameraStill( const Tr2UpscalingAL::DispatchParameters& p ) const
{
	// The camera's frame and lens. The projection itself carries the jitter, which moves every frame.
	const float camera[13] = {
		p.cameraPos[0], p.cameraPos[1], p.cameraPos[2],
		p.cameraForward[0], p.cameraForward[1], p.cameraForward[2],
		p.cameraUp[0], p.cameraUp[1], p.cameraUp[2],
		p.fieldOfView, p.aspectRatio, p.frontClip, p.backClip
	};
	float difference = 0.0f;
	for( size_t i = 0; i < 13; ++i )
	{
		difference += std::fabs( camera[i] - m_previousCamera[i] );
	}
	return difference < STILL_CAMERA_THRESHOLD;
}

void Tr2Sgsr2UpscalingContext::UpdateConstants( const Tr2UpscalingAL::DispatchParameters& p, bool reset )
{
	m_cameraStillFrames = !reset && IsCameraStill( p ) ? m_cameraStillFrames + 1 : 0;
	const float camera[13] = {
		p.cameraPos[0], p.cameraPos[1], p.cameraPos[2],
		p.cameraForward[0], p.cameraForward[1], p.cameraForward[2],
		p.cameraUp[0], p.cameraUp[1], p.cameraUp[2],
		p.fieldOfView, p.aspectRatio, p.frontClip, p.backClip
	};
	memcpy( m_previousCamera, camera, sizeof( camera ) );

	// SGSR2's pre-exposure is the previous frame's over this one's.
	const float preExposureRatio = !reset && p.preExposure > 0.0f && m_previousPreExposure > 0.0f ? m_previousPreExposure / p.preExposure : 1.0f;
	m_previousPreExposure = p.preExposure;

	const float renderWidth = float( m_renderWidth );
	const float renderHeight = float( m_renderHeight );
	const float displayWidth = float( m_displayWidth );
	const float displayHeight = float( m_displayHeight );

	Sgsr2Constants constants;
	// trinity's row-vector matrix: its rows are the images of clip x, y, z and w, which is what
	// the shaders sum.
	memcpy( constants.clipToPrevClip, p.clipToPrevClip, sizeof( constants.clipToPrevClip ) );
	constants.renderSizeAndRcp[0] = renderWidth;
	constants.renderSizeAndRcp[1] = renderHeight;
	constants.renderSizeAndRcp[2] = 1.0f / renderWidth;
	constants.renderSizeAndRcp[3] = 1.0f / renderHeight;
	constants.displaySizeAndRcp[0] = displayWidth;
	constants.displaySizeAndRcp[1] = displayHeight;
	constants.displaySizeAndRcp[2] = 1.0f / displayWidth;
	constants.displaySizeAndRcp[3] = 1.0f / displayHeight;
	// The jitter in render pixels, in texture space. The projection was offset by
	// (2x/w, -2y/h) in clip space (GetJitter), which moves the image by (x, y) pixels.
	constants.jitterAndScale[0] = m_jitterX;
	constants.jitterAndScale[1] = m_jitterY;
	constants.jitterAndScale[2] = displayWidth / renderWidth;
	constants.jitterAndScale[3] = std::min( 20.0f, std::pow( ( displayWidth * displayHeight ) / ( renderWidth * renderHeight ), 3.0f ) );
	constants.frameParams[0] = std::tan( 0.5f * p.fieldOfView ) * renderWidth / renderHeight;
	constants.frameParams[1] = m_cameraStillFrames > STILL_FRAMES_FOR_LERP_FLOOR ? STILL_LERP_FLOOR : 0.0f;
	constants.frameParams[2] = reset ? 1.0f : 0.0f;
	constants.frameParams[3] = preExposureRatio;

	auto& renderContext = m_params.renderContext;
	void* data = nullptr;
	if( SUCCEEDED( m_constants.Lock( &data, renderContext ) ) )
	{
		memcpy( data, &constants, sizeof( constants ) );
		m_constants.Unlock( renderContext );
	}
}

Tr2UpscalingAL::Result Tr2Sgsr2UpscalingContext::Dispatch( Tr2UpscalingAL::DispatchParameters& dispatchParameters )
{
	if( !AreDispatchParametersValid( dispatchParameters ) )
	{
		return Tr2UpscalingAL::Result::INCORRECT_INPUT;
	}

	auto& renderContext = m_params.renderContext;
	GPU_REGION_AL( renderContext, m_compute ? "SGSR2 3-pass compute" : "SGSR2 2-pass fragment" );

	if( renderContext.IsPrepareOnlyVulkan() )
	{
		// The passes only create their pipelines here. The history, the camera and the exposure
		// stay as the last real frame left them, because the next real frame is compared with it.
		if( m_compute )
		{
			DispatchCompute( dispatchParameters );
		}
		else
		{
			DispatchFragment( dispatchParameters );
		}
		return Tr2UpscalingAL::Result::OK;
	}

	const bool reset = dispatchParameters.reset || !m_hasHistory;
	if( !m_hasHistory )
	{
		// Created with undefined contents, and a NaN there survives even a full reset's blend.
		const float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		const uint32_t zeroUint[4] = { 0, 0, 0, 0 };
		for( auto& history : m_history )
		{
			renderContext.ClearUav( history, 0, zero );
		}
		if( m_compute )
		{
			for( auto& luma : m_lumaHistory )
			{
				renderContext.ClearUav( luma, 0, zeroUint );
			}
		}
		m_hasHistory = true;
	}

	UpdateConstants( dispatchParameters, reset );
	if( m_compute )
	{
		DispatchCompute( dispatchParameters );
	}
	else
	{
		DispatchFragment( dispatchParameters );
	}
	m_historyIndex ^= 1;
	return Tr2UpscalingAL::Result::OK;
}

void Tr2Sgsr2UpscalingContext::DispatchFragment( const Tr2UpscalingAL::DispatchParameters& p )
{
	using namespace Tr2RenderContextEnum;
	auto& renderContext = m_params.renderContext;

	Tr2Viewport savedViewport;
	renderContext.GetViewport( savedViewport );
	renderContext.PushRenderTarget( 0 );
	renderContext.PushRenderTarget( 1 );
	renderContext.PushDepthStencil();
	renderContext.SetDepthStencil( Tr2TextureAL() );

	// The engine reapplies its full state set with the next effect, so these need no restoring.
	const uint32_t states[] = {
		RS_ZENABLE, 0,
		RS_ZWRITEENABLE, 0,
		RS_ALPHABLENDENABLE, 0,
		RS_CULLMODE, CULLMODE_NONE,
	};
	renderContext.SetRenderStates( states, uint32_t( std::size( states ) / 2 ) );
	renderContext.SetVertexLayout( m_triangleLayout );
	renderContext.SetTopology( TOP_TRIANGLES );

	{
		GPU_REGION_AL( renderContext, "SGSR2 convert" );
		renderContext.SetRenderTarget( m_motionDepthClip, 0 );
		renderContext.SetRenderTarget( Tr2TextureAL(), 1 );
		renderContext.SetViewport( Tr2Viewport( m_renderWidth, m_renderHeight ) );
		renderContext.SetShaderProgram( m_fsConvert );
		renderContext.SetConstants( m_constants, PIXEL_SHADER, 0 );
		renderContext.SetSampler( PIXEL_SHADER, 0, m_pointClamp );
		renderContext.SetSampler( PIXEL_SHADER, 1, m_linearClamp );
		renderContext.SetSrv( PIXEL_SHADER, 0, *p.depth );
		renderContext.SetSrv( PIXEL_SHADER, 1, *p.velocity );
		renderContext.DrawPrimitiveUP( 1, FULLSCREEN_TRIANGLE, sizeof( float ) * 3 );
	}
	{
		GPU_REGION_AL( renderContext, "SGSR2 upscale" );
		renderContext.SetRenderTarget( m_history[m_historyIndex], 0 );
		renderContext.SetRenderTarget( *p.output, 1 );
		renderContext.SetViewport( Tr2Viewport( m_displayWidth, m_displayHeight ) );
		renderContext.SetShaderProgram( m_fsUpscale );
		renderContext.SetConstants( m_constants, PIXEL_SHADER, 0 );
		renderContext.SetSampler( PIXEL_SHADER, 0, m_pointClamp );
		renderContext.SetSampler( PIXEL_SHADER, 1, m_linearClamp );
		renderContext.SetSrv( PIXEL_SHADER, 0, m_history[m_historyIndex ^ 1] );
		renderContext.SetSrv( PIXEL_SHADER, 1, m_motionDepthClip );
		renderContext.SetSrv( PIXEL_SHADER, 2, *p.input );
		renderContext.DrawPrimitiveUP( 1, FULLSCREEN_TRIANGLE, sizeof( float ) * 3 );
	}

	renderContext.PopDepthStencil();
	renderContext.PopRenderTarget( 1 );
	renderContext.PopRenderTarget( 0 );
	renderContext.SetViewport( savedViewport );
}

void Tr2Sgsr2UpscalingContext::DispatchCompute( const Tr2UpscalingAL::DispatchParameters& p )
{
	using namespace Tr2RenderContextEnum;
	auto& renderContext = m_params.renderContext;
	Tr2TextureAL& lumaHistory = m_lumaHistory[m_historyIndex];
	Tr2TextureAL& prevLumaHistory = m_lumaHistory[m_historyIndex ^ 1];
	Tr2TextureAL& history = m_history[m_historyIndex];
	Tr2TextureAL& prevHistory = m_history[m_historyIndex ^ 1];

	{
		GPU_REGION_AL( renderContext, "SGSR2 convert" );
		renderContext.SetShaderProgram( m_csConvert );
		renderContext.SetConstants( m_constants, COMPUTE_SHADER, 0 );
		renderContext.SetSampler( COMPUTE_SHADER, 0, m_pointClamp );
		renderContext.SetSampler( COMPUTE_SHADER, 1, m_linearClamp );
		renderContext.SetSrv( COMPUTE_SHADER, 0, *p.opaqueOnly );
		renderContext.SetSrv( COMPUTE_SHADER, 1, *p.input );
		renderContext.SetSrv( COMPUTE_SHADER, 2, *p.depth );
		renderContext.SetSrv( COMPUTE_SHADER, 3, *p.velocity );
		renderContext.SetUav( COMPUTE_SHADER, 0, m_yCoCg );
		renderContext.SetUav( COMPUTE_SHADER, 1, m_motionDepthAlpha );
		renderContext.RunComputeShader( GroupCount( m_renderWidth ), GroupCount( m_renderHeight ), 1 );
	}
	{
		GPU_REGION_AL( renderContext, "SGSR2 activate" );
		renderContext.SetShaderProgram( m_csActivate );
		renderContext.SetConstants( m_constants, COMPUTE_SHADER, 0 );
		renderContext.SetSampler( COMPUTE_SHADER, 0, m_pointClamp );
		renderContext.SetSampler( COMPUTE_SHADER, 1, m_linearClamp );
		renderContext.SetSrv( COMPUTE_SHADER, 0, prevLumaHistory );
		renderContext.SetSrv( COMPUTE_SHADER, 1, m_motionDepthAlpha );
		renderContext.SetSrv( COMPUTE_SHADER, 2, m_yCoCg );
		renderContext.SetUav( COMPUTE_SHADER, 0, m_motionDepthClip );
		renderContext.SetUav( COMPUTE_SHADER, 1, lumaHistory );
		renderContext.RunComputeShader( GroupCount( m_renderWidth ), GroupCount( m_renderHeight ), 1 );
	}
	{
		GPU_REGION_AL( renderContext, "SGSR2 upscale" );
		renderContext.SetShaderProgram( m_csUpscale );
		renderContext.SetConstants( m_constants, COMPUTE_SHADER, 0 );
		renderContext.SetSampler( COMPUTE_SHADER, 0, m_pointClamp );
		renderContext.SetSampler( COMPUTE_SHADER, 1, m_linearClamp );
		renderContext.SetSrv( COMPUTE_SHADER, 0, prevHistory );
		renderContext.SetSrv( COMPUTE_SHADER, 1, m_motionDepthClip );
		renderContext.SetSrv( COMPUTE_SHADER, 2, m_yCoCg );
		renderContext.SetUav( COMPUTE_SHADER, 0, history );
		renderContext.SetUav( COMPUTE_SHADER, 1, *p.output );
		renderContext.RunComputeShader( GroupCount( m_displayWidth ), GroupCount( m_displayHeight ), 1 );
	}
}

#endif
