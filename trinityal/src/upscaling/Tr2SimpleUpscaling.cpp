// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN || TRINITY_PLATFORM == TRINITY_METAL

#include "include/upscaling/Tr2SimpleUpscaling.h"
#include "Tr2TextureAL.h"

#if TRINITY_PLATFORM == TRINITY_METAL
#include <TargetConditionals.h>
#endif

namespace
{
#if TRINITY_PLATFORM == TRINITY_VULKAN
const uint8_t BILINEAR_BYTECODE[] = {
#include "include/upscaling/BilinearVulkan.h"
};
const uint8_t GSR1_BYTECODE[] = {
#include "include/upscaling/Sgsr1Vulkan.h"
};
// Vulkan: the binding ABI separates the classes, so t0 and u0 do not collide.
const uint32_t SRV_REGISTER_INDEX = 0;
const uint32_t UAV_REGISTER_INDEX = 0;
#else
const uint8_t GSR1_BYTECODE[] = {
#if TARGET_OS_SIMULATOR
#include "include/upscaling/Sgsr1MetalSimulator.h"
#else
#include "include/upscaling/Sgsr1Metal.h"
#endif
};
// Metal: SRV and UAV textures share the texture slots; the same indices as Fsr1Metal.h.
const uint32_t SRV_REGISTER_INDEX = 1;
const uint32_t UAV_REGISTER_INDEX = 24;
#endif

const uint32_t GROUP_SIZE = 8;

// The shaders' UpscaleConstants.
struct Constants
{
	float viewportInfo[4];   // 1/render w, 1/render h, render w, render h
	float outputInfo[4];     // the same for the display size
};

// The setting's ratio, the same table as Tr2Fsr1UpscalingContext, before the render scale.
float SettingAmount( Tr2UpscalingAL::Setting setting )
{
	switch( setting )
	{
	case Tr2UpscalingAL::Setting::ULTRA_QUALITY:
		return 1.3f;
	case Tr2UpscalingAL::Setting::QUALITY:
		return 1.5f;
	case Tr2UpscalingAL::Setting::BALANCED:
		return 1.7f;
	case Tr2UpscalingAL::Setting::PERFORMANCE:
		return 2.0f;
	default:
		return 1.0f;
	}
}
}

Tr2SimpleUpscalingTechnique::Tr2SimpleUpscalingTechnique( Tr2RenderContextAL& renderContext, Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, bool frameGeneration, uint32_t adapter ) :
	Tr2UpscalingTechniqueAL( renderContext, technique, setting, frameGeneration, adapter )
{
	SanitizeState();
}

std::vector<Tr2UpscalingAL::Setting> Tr2SimpleUpscalingTechnique::GetAvailableSettings() const
{
	return {
		Tr2UpscalingAL::Setting::ULTRA_QUALITY,
		Tr2UpscalingAL::Setting::QUALITY,
		Tr2UpscalingAL::Setting::BALANCED,
		Tr2UpscalingAL::Setting::PERFORMANCE,
	};
}

bool Tr2SimpleUpscalingTechnique::IsTemporal() const
{
	return false;
}

bool Tr2SimpleUpscalingTechnique::IsAvailable() const
{
#if TRINITY_PLATFORM == TRINITY_VULKAN
	return m_technique == Tr2UpscalingAL::Technique::BILINEAR || m_technique == Tr2UpscalingAL::Technique::GSR1;
#else
	return m_technique == Tr2UpscalingAL::Technique::GSR1;
#endif
}

Tr2UpscalingContextAL* Tr2SimpleUpscalingTechnique::CreateContextInstance( Tr2UpscalingAL::UpscalingContextParams params )
{
	return new Tr2SimpleUpscalingContext( m_technique, m_setting, params );
}

Tr2SimpleUpscalingContext::Tr2SimpleUpscalingContext( Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, Tr2UpscalingAL::UpscalingContextParams params ) :
	Tr2UpscalingContextAL( setting, false, params ),
	m_technique( technique )
{
	m_upscaling = Tr2UpscalingAL::ApplyRenderScale( SettingAmount( setting ) );
	m_renderWidth = Tr2UpscalingAL::ConvertDisplaySizeToRenderSize( m_displayWidth, m_upscaling );
	m_renderHeight = Tr2UpscalingAL::ConvertDisplaySizeToRenderSize( m_displayHeight, m_upscaling );
	CCP_LOGNOTICE( "Tr2Upscaling: %s render %ux%u display %ux%u (amount %.3f, scale %.3f)",
		Tr2UpscalingAL::GetTechniqueName( technique ), m_renderWidth, m_renderHeight, m_displayWidth, m_displayHeight,
		m_upscaling, 1.0f / m_upscaling );

	auto signature = Tr2ShaderSignatureAL()
						 .Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 )
						 .Add( Tr2ShaderRegisterAL::SRV_TEXTURE2D, SRV_REGISTER_INDEX )
						 .Add( Tr2ShaderRegisterAL::SAMPLER, 0 )
						 .Add( Tr2ShaderRegisterAL::UAV_TEXTURE2D, UAV_REGISTER_INDEX )
						 .Add( Tr2ShaderThreadGroupSizeAL( GROUP_SIZE, GROUP_SIZE, 1 ) );

	auto& renderContext = params.renderContext;
	Tr2ShaderAL shader;
#if TRINITY_PLATFORM == TRINITY_VULKAN
	if( technique == Tr2UpscalingAL::Technique::BILINEAR )
	{
		shader.Create( Tr2RenderContextEnum::COMPUTE_SHADER, BILINEAR_BYTECODE, signature, "Upscale_Bilinear", renderContext.GetPrimaryRenderContext() );
	}
	else
#endif
	{
		shader.Create( Tr2RenderContextEnum::COMPUTE_SHADER, GSR1_BYTECODE, signature, "Upscale_GSR1", renderContext.GetPrimaryRenderContext() );
	}
	m_program.Create( &shader, 1, renderContext.GetPrimaryRenderContext() );

	// GSR1 gathers and bilinear filters: linear, clamped.
	Tr2SamplerDescription desc( Tr2RenderContextEnum::TextureFilter::TF_LINEAR, Tr2RenderContextEnum::TextureAddressMode::TA_CLAMP );
	m_sampler.Create( desc, renderContext.GetPrimaryRenderContext() );

	Constants constants;
	constants.viewportInfo[0] = 1.0f / float( m_renderWidth );
	constants.viewportInfo[1] = 1.0f / float( m_renderHeight );
	constants.viewportInfo[2] = float( m_renderWidth );
	constants.viewportInfo[3] = float( m_renderHeight );
	constants.outputInfo[0] = 1.0f / float( m_displayWidth );
	constants.outputInfo[1] = 1.0f / float( m_displayHeight );
	constants.outputInfo[2] = float( m_displayWidth );
	constants.outputInfo[3] = float( m_displayHeight );
	m_constantBuffer.Create( sizeof( Constants ), Tr2ConstantUsageAL::IMMUTABLE, &constants, renderContext.GetPrimaryRenderContext() );
}

bool Tr2SimpleUpscalingContext::HasSharpening() const
{
	return false;
}

void Tr2SimpleUpscalingContext::UpdateJitter()
{
}

uint32_t Tr2SimpleUpscalingContext::GetDispatchRequirements() const
{
	return 0;
}

Tr2UpscalingAL::Result Tr2SimpleUpscalingContext::Dispatch( Tr2UpscalingAL::DispatchParameters& dispatchParameters )
{
	if( !AreDispatchParametersValid( dispatchParameters ) )
	{
		return Tr2UpscalingAL::Result::INCORRECT_INPUT;
	}

	auto& renderContext = m_params.renderContext;
	GPU_REGION_AL( renderContext, m_technique == Tr2UpscalingAL::Technique::BILINEAR ? "Bilinear Upscaling" : "GSR1 Upscaling" );

	UpscaleGpuTiming timing( m_gpuTimer, m_gpuTimerIssued, renderContext );
	renderContext.SetShaderProgram( m_program );
	renderContext.SetSrv( Tr2RenderContextEnum::COMPUTE_SHADER, SRV_REGISTER_INDEX, *dispatchParameters.input );
	renderContext.SetUav( Tr2RenderContextEnum::COMPUTE_SHADER, UAV_REGISTER_INDEX, *dispatchParameters.output );
	renderContext.SetSampler( Tr2RenderContextEnum::COMPUTE_SHADER, 0, m_sampler );
	renderContext.SetConstants( m_constantBuffer, Tr2RenderContextEnum::COMPUTE_SHADER, 0 );
	renderContext.RunComputeShader( ( m_displayWidth + GROUP_SIZE - 1 ) / GROUP_SIZE, ( m_displayHeight + GROUP_SIZE - 1 ) / GROUP_SIZE, 1 );
	return Tr2UpscalingAL::Result::OK;
}

#endif
