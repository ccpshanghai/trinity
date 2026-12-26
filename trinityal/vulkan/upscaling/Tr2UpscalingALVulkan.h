// Copyright © 2026 CCP ehf.

#pragma once
#include "../include/upscaling/Tr2UpscalingAL.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN
namespace TrinityALImpl
{
static const std::vector<Tr2UpscalingAL::Technique> AVAILABLE_UPSCALING_TECHNIQUES = {
	Tr2UpscalingAL::Technique::FSR1,
	Tr2UpscalingAL::Technique::SGSR2_FS,
	Tr2UpscalingAL::Technique::SGSR2_CS,
	Tr2UpscalingAL::Technique::ARM_ASR,
	Tr2UpscalingAL::Technique::BILINEAR,
	Tr2UpscalingAL::Technique::GSR1,
};

// A new technique object, or nullptr when this backend has no such technique. The caller owns
// it and asks IsAvailable() whether the device can run it.
Tr2UpscalingTechniqueAL* CreateUpscalingTechnique( Tr2RenderContextAL& renderContext, Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, bool frameGeneration, uint32_t adapter );

}
#endif
