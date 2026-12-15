// Copyright © 2026 CCP ehf.

#pragma once
#include "../include/upscaling/Tr2UpscalingAL.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN
namespace TrinityALImpl
{
// prototype-frame-pacing: FSR1 (upstream Tr2Fsr1UpscalingTechnique with SPIR-V), and the
// single-pass mobile upscalers (Tr2SimpleUpscaling.h).
static const std::vector<Tr2UpscalingAL::Technique> AVAILABLE_UPSCALING_TECHNIQUES = {
	Tr2UpscalingAL::Technique::FSR1,
	Tr2UpscalingAL::Technique::BILINEAR,
	Tr2UpscalingAL::Technique::GSR1
};
// The Metal backend's signature (it needs the render context the technique's shaders are made on).
Tr2UpscalingTechniqueAL* CreateUpscalingTechnique( Tr2RenderContextAL& renderContext, Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, bool frameGeneration, uint32_t adapter );

}
#endif
