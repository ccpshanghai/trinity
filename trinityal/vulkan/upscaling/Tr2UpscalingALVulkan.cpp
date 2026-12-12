// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN
#include "Tr2UpscalingALVulkan.h"
#include "../../include/upscaling/Tr2Fsr1Upscaling.h"
#include "../../include/upscaling/Tr2SimpleUpscaling.h"

#include <algorithm>

namespace TrinityALImpl
{
Tr2UpscalingTechniqueAL* CreateUpscalingTechnique( Tr2RenderContextAL& renderContext, Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, bool frameGeneration, uint32_t adapter )
{
	Tr2UpscalingTechniqueAL* tech = nullptr;
	switch( technique )
	{
	case Tr2UpscalingAL::Technique::FSR1:
		tech = new Tr2Fsr1UpscalingTechnique( renderContext, technique, setting, frameGeneration, adapter );
		break;
	case Tr2UpscalingAL::Technique::BILINEAR:
	case Tr2UpscalingAL::Technique::GSR1:
		tech = new Tr2SimpleUpscalingTechnique( renderContext, technique, setting, frameGeneration, adapter );
		break;
	default:
		break;
	}
	if( tech && !tech->IsAvailable() )
	{
		delete tech;
		tech = nullptr;
	}
	return tech;
}
}

// The render context's upscaling, as the Metal backend has it (Tr2RenderContextMetal.mm).

Tr2UpscalingAL::Result Tr2RenderContextAL::EnableUpscaling( Tr2UpscalingAL::Technique tech, Tr2UpscalingAL::Setting setting, bool frameGeneration, uint32_t adapter )
{
	ReleaseUpscaling();
	if( tech == Tr2UpscalingAL::Technique::NONE )
	{
		return Tr2UpscalingAL::Result::OK;
	}
	const auto& available = TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES;
	if( std::find( available.begin(), available.end(), tech ) == available.end() )
	{
		return Tr2UpscalingAL::Result::TECHNIQUE_NOT_SUPPORTED;
	}
	m_upscalingTechnique = TrinityALImpl::CreateUpscalingTechnique( *this, tech, setting, frameGeneration, adapter );
	if( m_upscalingTechnique == nullptr )
	{
		return Tr2UpscalingAL::Result::TECHNIQUE_NOT_SUPPORTED;
	}
	CCP_LOGNOTICE( "Tr2Upscaling: %s enabled on Vulkan", Tr2UpscalingAL::GetTechniqueName( tech ) );
	return Tr2UpscalingAL::Result::OK;
}

void Tr2RenderContextAL::ReleaseUpscaling()
{
	if( m_upscalingTechnique )
	{
		m_upscalingTechnique->ReleaseResources();
		delete m_upscalingTechnique;
		m_upscalingTechnique = nullptr;
	}
}

Tr2UpscalingContextAL* Tr2RenderContextAL::GetUpscalingContext( uint32_t upscalingContextID ) const
{
	return m_upscalingTechnique ? m_upscalingTechnique->GetContext( upscalingContextID ) : nullptr;
}

Tr2UpscalingContextAL* Tr2RenderContextAL::CreateUpscalingContext( Tr2UpscalingAL::UpscalingContextParams params, uint32_t existingContext )
{
	return m_upscalingTechnique ? m_upscalingTechnique->CreateContext( params, existingContext ) : nullptr;
}

void Tr2RenderContextAL::DeleteUpscalingContext( uint32_t contextID )
{
	if( m_upscalingTechnique )
	{
		m_upscalingTechnique->DeleteContext( contextID );
	}
}

std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>> Tr2RenderContextAL::GetSupportedUpscalingTechniques( uint32_t adapter )
{
	std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>> supported;
	for( auto technique : TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES )
	{
		std::unique_ptr<Tr2UpscalingTechniqueAL> tech( TrinityALImpl::CreateUpscalingTechnique( *this, technique, Tr2UpscalingAL::Setting::NATIVE, false, adapter ) );
		if( !tech )
		{
			continue;
		}
		uint32_t allSettings = 0;
		for( auto setting : tech->GetAvailableSettings() )
		{
			allSettings |= setting;
		}
		supported.push_back( { technique, allSettings, tech->SupportsFrameGeneration() } );
	}
	return supported;
}

void Tr2RenderContextAL::GetUpscalingSetup( Tr2UpscalingAL::Technique& technique, Tr2UpscalingAL::Setting& setting, bool& framegeneration, bool& temporal ) const
{
	if( m_upscalingTechnique )
	{
		m_upscalingTechnique->GetState( technique, setting, framegeneration );
		temporal = m_upscalingTechnique->IsTemporal();
		return;
	}
	technique = Tr2UpscalingAL::Technique::NONE;
	setting = Tr2UpscalingAL::Setting::NATIVE;
	framegeneration = false;
	temporal = false;
}

Tr2UpscalingAL::UpscalingInfo Tr2RenderContextAL::GetUpscalingInfo( uint32_t upscalingContextID ) const
{
	Tr2UpscalingAL::UpscalingInfo info = Tr2UpscalingAL::UpscalingInfo();
	auto context = GetUpscalingContext( upscalingContextID );
	if( context != nullptr )
	{
		info.temporal = m_upscalingTechnique->IsTemporal();
		info.upscalingAmount = context->GetUpscalingAmount();
		info.mipLevelBias = context->GetMipLevelBias( info.temporal );
		info.hasSharpening = context->HasSharpening();
		context->GetJitter( info.jitterX, info.jitterY );
		context->GetRenderDimensions( info.renderWidth, info.renderHeight );
		context->GetDisplayDimensions( info.displayWidth, info.displayHeight );
		m_upscalingTechnique->GetState( info.technique, info.setting, info.frameGeneration );
	}
	return info;
}

void Tr2RenderContextAL::MarkFrameEvent( Tr2RenderContextEnum::FrameEvent frameEvent )
{
	if( m_upscalingTechnique )
	{
		m_upscalingTechnique->MarkFrameEvent( frameEvent );
	}
}
#endif
