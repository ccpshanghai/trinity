// Copyright © 2026 CCP ehf.
#pragma once
// Single-pass spatial upscalers for mobile (prototype-frame-pacing): BILINEAR and GSR1
// (Snapdragon Game Super Resolution 1). One compute dispatch from the tonemapped render-size
// image to the display-size image, after the scene and before the HUD, like FSR1. Neither is
// temporal, neither sharpens, and both take the render scale (Tr2UpscalingAL::g_renderScale).
//
// Shaders: shaders/Bilinear.csh and shaders/Sgsr1.csh as SPIR-V for Vulkan, shaders/Sgsr1.metal
// for Metal (shaders/build-shaders.sh). Bilinear has no Metal kernel; on Metal the technique
// is not available.
#if TRINITY_PLATFORM == TRINITY_VULKAN || TRINITY_PLATFORM == TRINITY_METAL
#include "Tr2UpscalingAL.h"
#include "Tr2RenderContextAL.h"
#include "Tr2ShaderAL.h"
#include "Tr2SamplerStateAL.h"
#include "Tr2ShaderProgramAL.h"
#include "Tr2GpuTimerAL.h"
#include "Tr2FramePacingAL.h"

// prototype-frame-pacing: the upscale pass's GPU time (Tr2FramePacingAL::g_upscaleGpuMs). The AL
// timer holds one query pair, so it samples: a new pair starts only once the last has been read.
struct UpscaleGpuTiming
{
	explicit UpscaleGpuTiming( Tr2GpuTimerAL& timer, bool& issued, Tr2RenderContextAL& renderContext ) :
		m_timer( timer ), m_renderContext( renderContext )
	{
		if( !m_timer.IsValid() )
		{
			m_timer.Create( renderContext.GetPrimaryRenderContext() );
		}
		const float seconds = m_timer.GetTime( renderContext );
		m_began = m_timer.Begin( renderContext );
		if( m_began && issued && seconds >= 0.0f )
		{
			Tr2FramePacingAL::g_upscaleGpuMs = seconds * 1000.0f;
			++Tr2FramePacingAL::g_upscaleGpuSerial;
		}
		issued = issued || m_began;
	}
	~UpscaleGpuTiming()
	{
		if( m_began )
		{
			m_timer.End( m_renderContext );
		}
	}
	Tr2GpuTimerAL& m_timer;
	Tr2RenderContextAL& m_renderContext;
	bool m_began = false;
};

class Tr2SimpleUpscalingTechnique : public Tr2UpscalingTechniqueAL
{
public:
	Tr2SimpleUpscalingTechnique( Tr2RenderContextAL& renderContext, Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, bool frameGeneration, uint32_t adapter );
	std::vector<Tr2UpscalingAL::Setting> GetAvailableSettings() const override;
	bool IsTemporal() const override;
	bool IsAvailable() const override;

private:
	Tr2UpscalingContextAL* CreateContextInstance( Tr2UpscalingAL::UpscalingContextParams params ) override;
};

class Tr2SimpleUpscalingContext : public Tr2UpscalingContextAL
{
public:
	Tr2SimpleUpscalingContext( Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, Tr2UpscalingAL::UpscalingContextParams params );
	bool HasSharpening() const override;
	void UpdateJitter() override;
	uint32_t GetDispatchRequirements() const override;
	Tr2UpscalingAL::Result Dispatch( Tr2UpscalingAL::DispatchParameters& dispatchParameters ) override;

private:
	Tr2UpscalingAL::Technique m_technique;
	Tr2SamplerStateAL m_sampler;
	Tr2ShaderProgramAL m_program;
	Tr2ConstantBufferAL m_constantBuffer;
	Tr2GpuTimerAL m_gpuTimer;
	bool m_gpuTimerIssued = false;
};
#endif
