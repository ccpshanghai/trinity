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
};
#endif
