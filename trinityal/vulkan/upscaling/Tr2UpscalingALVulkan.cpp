// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN
#include "Tr2UpscalingALVulkan.h"
#include "../../include/upscaling/Tr2Fsr1Upscaling.h"
#include "../../include/upscaling/Tr2SimpleUpscaling.h"
#include "Tr2ArmAsrUpscaling.h"
#include "Tr2Sgsr2Upscaling.h"

namespace TrinityALImpl
{
Tr2UpscalingTechniqueAL* CreateUpscalingTechnique( Tr2RenderContextAL& renderContext, Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, bool frameGeneration, uint32_t adapter )
{
	switch( technique )
	{
	case Tr2UpscalingAL::Technique::FSR1:
		return new Tr2Fsr1UpscalingTechnique( renderContext, technique, setting, frameGeneration, adapter );
	case Tr2UpscalingAL::Technique::BILINEAR:
	case Tr2UpscalingAL::Technique::GSR1:
		return new Tr2SimpleUpscalingTechnique( renderContext, technique, setting, frameGeneration, adapter );
	case Tr2UpscalingAL::Technique::SGSR2_FS:
	case Tr2UpscalingAL::Technique::SGSR2_CS:
		return new Tr2Sgsr2UpscalingTechnique( renderContext, technique, setting, frameGeneration, adapter );
	case Tr2UpscalingAL::Technique::ARM_ASR:
		return new Tr2ArmAsrUpscalingTechnique( renderContext, technique, setting, frameGeneration, adapter );
	default:
		return nullptr;
	}
}
}
#endif
