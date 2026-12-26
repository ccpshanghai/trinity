// Copyright © 2024 CCP ehf.

#include "StdAfx.h"

// TARGET_OS_SIMULATOR is needed by the guard below, so the include cannot go inside it --
// but it is an Apple header and every other platform compiles this file too, so it is
// wrapped rather than left bare. Off Metal the undefined TARGET_OS_SIMULATOR evaluates to
// 0 and the first conjunct is already false.
#if ( TRINITY_PLATFORM == TRINITY_METAL )
#include <TargetConditionals.h>
#endif

// See Tr2MetalFxUpscaling.h: no MetalFX framework on the iOS Simulator SDK.
#if ( TRINITY_PLATFORM == TRINITY_METAL ) && !TARGET_OS_SIMULATOR
#include <MetalFx/MetalFX.h>

#include "Tr2MetalFxUpscaling.h"
#include "include/upscaling/Tr2UpscalingAL.h"
#include "../Tr2RenderContextMetal.h"
#include "../MetalContext.h"
#include "../Tr2TextureALMetal.h"

namespace MetalUpscalingUtils
{
id<MTLTexture> GetMetalTexture( const Tr2TextureAL* texture )
{
	if( texture && texture->TrinityALImpl_GetObject() )
	{
		return texture->TrinityALImpl_GetObject()->GetMetalTexture();
	}
	return nil;
}

// The format of the post-process renderer's "Upscaled Output" for this source format
// (Tr2PostProcessRenderer.cpp, GetUavCompatibleFormat): BGRA formats cannot be written by a
// compute shader, so the output is RGBA8. Metal reports every format as storage-image capable, so
// the renderer's RGBA16F fallback applies only with its upscalingForceRgba16Output setting, which
// Dispatch handles by rebuilding the scalers.
Tr2RenderContextEnum::PixelFormat GetOutputFormat( Tr2RenderContextEnum::PixelFormat sourceFormat )
{
	if( sourceFormat == Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8X8_UNORM || sourceFormat == Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM )
	{
		return Tr2RenderContextEnum::PIXEL_FORMAT_R8G8B8A8_UNORM;
	}
	return sourceFormat;
}
}

namespace
{

template <typename Item, typename Processor> class WorkQueue
{
public:
	WorkQueue( Processor processor ) : m_processor( processor )
	{
		std::thread( [this]() { Worker(); } ).detach();
	}

	void Add( const std::shared_ptr<Item>& item )
	{
		std::unique_lock lock( m_mutex );
		m_queue.push_back( item );
		m_added.notify_one();
	}

	void Process( const std::shared_ptr<Item>& item )
	{
		m_processor( item );
	}

private:
	void Worker()
	{
		for( ;; )
		{
			m_processor( GetItem() );
		}
	}

	std::shared_ptr<Item> GetItem()
	{
		for( ;; )
		{
			std::unique_lock scope( m_mutex );
			if( !m_queue.empty() )
			{
				auto item = m_queue.front();
				m_queue.erase( m_queue.begin() );
				return item;
			}
			m_added.wait( scope, [this] { return !m_queue.empty(); } );
		}
	}

	std::mutex m_mutex;
	std::condition_variable m_added;
	std::vector<std::shared_ptr<Item>> m_queue;
	Processor m_processor;
};


}

Tr2MetalFxUpscalingTechnique::Tr2MetalFxUpscalingTechnique( Tr2RenderContextAL& renderContext,
															Tr2UpscalingAL::Technique technique,
															Tr2UpscalingAL::Setting setting,
															bool frameGeneration,
															uint32_t adapter ) :
	Tr2UpscalingTechniqueAL( renderContext, technique, setting, frameGeneration, adapter ), m_temporal( false )
{
	if( @available( macOS 13.0, * ) )
	{
		TrinityALImpl::MetalContext* metalContext = m_renderContext.GetPrimaryRenderContext().GetMetalContext();
		auto device = metalContext->GetDevice();

		// need to check if system supports temporal upscalers
		m_temporal = [MTLFXTemporalScalerDescriptor supportsDevice:device];
	}
	this->SanitizeState();
}

Tr2MetalFxUpscalingTechnique::~Tr2MetalFxUpscalingTechnique()
{
}

bool Tr2MetalFxUpscalingTechnique::IsTemporal() const
{
	return m_temporal;
}

bool Tr2MetalFxUpscalingTechnique::IsAvailable() const
{
	if( @available( macOS 13.0, * ) )
	{
		// The spatial scaler is the fallback the technique always builds; a GPU without it (older
		// than Apple's MetalFX families) cannot run MetalFX at all.
		auto device = m_renderContext.GetPrimaryRenderContext().GetMetalContext()->GetDevice();
		return [MTLFXSpatialScalerDescriptor supportsDevice:device];
	}
	CCP_LOGNOTICE( "MetalFX upscaling is not supported for MacOS < 13.0" );
	return false;
}

Tr2UpscalingContextAL*
	Tr2MetalFxUpscalingTechnique::CreateContextInstance( Tr2UpscalingAL::UpscalingContextParams params )
{
	return new Tr2MetalFxUpscalingContext( m_setting, m_temporal, params );
}

std::vector<Tr2UpscalingAL::Setting> Tr2MetalFxUpscalingTechnique::GetAvailableSettings() const
{
	if( m_temporal )
	{
		return { Tr2UpscalingAL::Setting::ULTRA_QUALITY,
				 Tr2UpscalingAL::Setting::QUALITY,
				 Tr2UpscalingAL::Setting::BALANCED,
				 Tr2UpscalingAL::Setting::PERFORMANCE,
				 Tr2UpscalingAL::Setting::ULTRA_PERFORMANCE };
	}
	return { Tr2UpscalingAL::Setting::QUALITY,
			 Tr2UpscalingAL::Setting::BALANCED,
			 Tr2UpscalingAL::Setting::PERFORMANCE,
			 Tr2UpscalingAL::Setting::ULTRA_PERFORMANCE };
}

Tr2MetalFxUpscalingContext::Tr2MetalFxUpscalingContext( Tr2UpscalingAL::Setting setting,
														bool temporal,
														Tr2UpscalingAL::UpscalingContextParams params ) :
	Tr2UpscalingContextAL( setting, false, params ),
	m_setup( false ),
	m_renderContext( params.renderContext ),
	m_outputPixelFormat( MTLPixelFormatInvalid )
{
	if( @available( macOS 13.0, * ) )
	{
		m_mfxSpatialScaler = nil;
		m_outputPixelFormat = m_renderContext.GetPrimaryRenderContext().GetMetalContext()->m_utils->GetMTLPixelFormat(
			MetalUpscalingUtils::GetOutputFormat( params.sourceFormat ) );

		// The jitter scales stay the base class's 2 and -2: GetJitter is an NDC translation, two
		// units per render width, so the projection moves by exactly the m_jitterX/Y pixels Dispatch
		// tells the scaler (jitterOffsetX/Y are in pixels, y down). The signs are FSR2's convention,
		// whose dispatch takes the same pixel jitter as the projection offset.
		m_temporal = temporal;
		auto queue = m_renderContext.GetPrimaryRenderContext().GetMetalWorkQueue();
		if( queue->IsSilicon() )
		{
			SetSiliconUpscalingAmount();
		}
		else
		{
			SetIntelUpscalingAmount();
		}

		m_renderWidth = Tr2UpscalingAL::ConvertDisplaySizeToRenderSize( m_displayWidth, m_upscaling );
		m_renderHeight = Tr2UpscalingAL::ConvertDisplaySizeToRenderSize( m_displayHeight, m_upscaling );

		if( m_temporal )
		{
			CreateTemporalScaler();
			m_jitterSequence = Tr2UpscalingAL::GenerateHaltonSequence( 8 * m_upscaling * m_upscaling, 2, 3 );
		}
		CreateSpatialScaler();

		if( m_mfxSpatialScaler == nil )
		{
			return;
		}
		m_setup = true;
	}
}

Tr2MetalFxUpscalingContext::~Tr2MetalFxUpscalingContext()
{
	DropScalers();
}

void Tr2MetalFxUpscalingContext::DropScalers()
{
	if( @available( macos 13.0, * ) )
	{
		if( m_temporalScaler )
		{
			m_temporalScaler->canceled = true;
			if( m_temporalScaler->created )
			{
				m_renderContext.ReleaseLater( m_temporalScaler->temporalScaler );
			}
			m_temporalScaler.reset();
		}
		m_mfxSpatialScaler = nil;
	}
}

void Tr2MetalFxUpscalingContext::RebuildScalers( MTLPixelFormat outputPixelFormat )
{
	if( @available( macOS 13.0, * ) )
	{
		CCP_LOGNOTICE( "MetalFX: the output texture's format differs from the scalers'; rebuilding them" );
		DropScalers();
		m_outputPixelFormat = outputPixelFormat;
		if( m_temporal )
		{
			CreateTemporalScaler();
		}
		CreateSpatialScaler();
		m_setup = m_mfxSpatialScaler != nil;
	}
}

void Tr2MetalFxUpscalingContext::SetSiliconUpscalingAmount()
{
	switch( m_setting )
	{
	case Tr2UpscalingAL::Setting::ULTRA_QUALITY:
		m_upscaling = 1.1; // ultra quality is only available on temporal upscaler
		break;
	case Tr2UpscalingAL::Setting::QUALITY:
		m_upscaling = 1.4;
		break;
	case Tr2UpscalingAL::Setting::BALANCED:
		m_upscaling = 1.7;
		break;
	case Tr2UpscalingAL::Setting::PERFORMANCE:
		m_upscaling = 2.0;
		break;
	case Tr2UpscalingAL::Setting::ULTRA_PERFORMANCE:
		m_upscaling = 2.3;
		break;
	default:
		m_upscaling = 1.0;
		break;
	}
}

void Tr2MetalFxUpscalingContext::SetIntelUpscalingAmount()
{
	if( m_temporal )
	{
		switch( m_setting )
		{
		case Tr2UpscalingAL::Setting::ULTRA_QUALITY:
			m_upscaling = 1.1; // ultra quality is only available on temporal upscaler
			break;
		case Tr2UpscalingAL::Setting::QUALITY:
			m_upscaling = 1.4;
			break;
		case Tr2UpscalingAL::Setting::BALANCED:
			m_upscaling = 1.6;
			break;
		case Tr2UpscalingAL::Setting::PERFORMANCE:
			m_upscaling = 1.8;
			break;
		case Tr2UpscalingAL::Setting::ULTRA_PERFORMANCE:
			m_upscaling = 2.0;
			break;
		default:
			m_upscaling = 1.0;
			break;
		}
	}
	else
	{
		switch( m_setting )
		{
		case Tr2UpscalingAL::Setting::QUALITY:
			m_upscaling = 1.25;
			break;
		case Tr2UpscalingAL::Setting::BALANCED:
			m_upscaling = 1.5;
			break;
		case Tr2UpscalingAL::Setting::PERFORMANCE:
			m_upscaling = 1.75;
			break;
		case Tr2UpscalingAL::Setting::ULTRA_PERFORMANCE:
			m_upscaling = 2.0;
			break;
		default:
			m_upscaling = 1.0;
			break;
		}
	}
}

void Tr2MetalFxUpscalingContext::CreateTemporalScaler()
{
	if( @available( macOS 13.0, * ) )
	{
		static WorkQueue<TemporalScaler, void ( * )( const std::shared_ptr<TemporalScaler>& )> s_queue(
			[]( auto scaler ) {
				if( !scaler->canceled )
				{
					scaler->temporalScaler = [scaler->desc newTemporalScalerWithDevice:scaler->device];
					if( scaler->temporalScaler == nil )
					{
						CCP_LOGERR( "Could not create a MetalFX Temporal Scaler" );
						return;
					}
					// trinity's velocity buffer holds uvPrevious - uvCurrent in texture space (y down),
					// and MetalFX wants the offset from the current pixel to the previous one in input
					// pixels, y down: the same direction, scaled by the render size with no sign flip.
					scaler->temporalScaler.motionVectorScaleX = scaler->desc.inputWidth;
					scaler->temporalScaler.motionVectorScaleY = scaler->desc.inputHeight;
					scaler->created = true;
				}
			} );

		auto& renderContext = m_params.renderContext;

		TrinityALImpl::MetalContext* metalContext = renderContext.GetPrimaryRenderContext().GetMetalContext();
		auto pixelFormat = metalContext->m_utils->GetMTLPixelFormat( m_params.sourceFormat );
		auto depthPixelFormat = metalContext->m_utils->GetMTLPixelFormat(
			Tr2RenderContextEnum::ConvertDepthStencilFormat( m_params.depthFormat ) );
		// motion pixel format is always the same, true as of April 2024
		auto motionPixelFormat =
			metalContext->m_utils->GetMTLPixelFormat( Tr2RenderContextEnum::PIXEL_FORMAT_R16G16_FLOAT );

		auto device = metalContext->GetDevice();

		MTLFXTemporalScalerDescriptor* desc = [MTLFXTemporalScalerDescriptor new];
		desc.inputWidth = m_renderWidth;
		desc.inputHeight = m_renderHeight;
		desc.outputWidth = m_displayWidth;
		desc.outputHeight = m_displayHeight;
		desc.colorTextureFormat = pixelFormat;
		desc.depthTextureFormat = depthPixelFormat;
		desc.motionTextureFormat = motionPixelFormat;
		desc.outputTextureFormat = m_outputPixelFormat;

		m_temporalScaler = std::make_shared<TemporalScaler>();
		m_temporalScaler->desc = desc;
		m_temporalScaler->device = device;

		s_queue.Add( m_temporalScaler );
	}
}

void Tr2MetalFxUpscalingContext::CreateSpatialScaler()
{
	if( @available( macOS 13.0, * ) )
	{
		auto& renderContext = m_params.renderContext;

		TrinityALImpl::MetalContext* metalContext = renderContext.GetPrimaryRenderContext().GetMetalContext();
		auto pixelFormat = metalContext->m_utils->GetMTLPixelFormat( m_params.sourceFormat );
		auto device = metalContext->GetDevice();

		MTLFXSpatialScalerDescriptor* desc = [MTLFXSpatialScalerDescriptor new];

		desc.inputWidth = m_renderWidth;
		desc.inputHeight = m_renderHeight;
		desc.outputWidth = m_displayWidth;
		desc.outputHeight = m_displayHeight;

		desc.colorTextureFormat = pixelFormat;
		desc.outputTextureFormat = m_outputPixelFormat;
		desc.colorProcessingMode = MTLFXSpatialScalerColorProcessingMode::MTLFXSpatialScalerColorProcessingModeLinear;

		m_mfxSpatialScaler = [desc newSpatialScalerWithDevice:device];

		if( m_mfxSpatialScaler == nil )
		{
			CCP_LOGERR( "Could not create a MetalFX Spatial Scaler" );
		}
	}
}

bool Tr2MetalFxUpscalingContext::HasSharpening() const
{
	return false;
}

void Tr2MetalFxUpscalingContext::UpdateJitter()
{
	if( m_temporal && m_temporalScaler && m_temporalScaler->created )
	{
		m_jitterX = m_jitterSequence[m_jitterIndex].first;
		m_jitterY = m_jitterSequence[m_jitterIndex].second;

		m_jitterIndex = ++m_jitterIndex % m_jitterSequence.size();
	}
}

uint32_t Tr2MetalFxUpscalingContext::GetDispatchRequirements() const
{
	if( m_temporal )
	{
		return Tr2UpscalingAL::DispatchRequirements::VELOCITY | Tr2UpscalingAL::DispatchRequirements::DEPTH;
	}
	return 0;
}

Tr2UpscalingAL::Result Tr2MetalFxUpscalingContext::Dispatch( Tr2UpscalingAL::DispatchParameters& dispatchParameters )
{
	if( @available( macOS 13.0, * ) )
	{
		if( !AreDispatchParametersValid( dispatchParameters ) )
		{
			return Tr2UpscalingAL::Result::INCORRECT_INPUT;
		}

		bool reset = dispatchParameters.reset;

		// A scaler encodes only into an output of its descriptor's format.
		id<MTLTexture> output = MetalUpscalingUtils::GetMetalTexture( dispatchParameters.output );
		if( output != nil && output.pixelFormat != m_outputPixelFormat )
		{
			RebuildScalers( output.pixelFormat );
			reset = true;
		}

		if( !m_setup )
		{
			return Tr2UpscalingAL::Result::CONTEXT_SETUP_FAILED;
		}

		auto& renderContext = m_params.renderContext;

		if( m_temporalScaler && m_temporalScaler->created )
		{
			if( m_mfxSpatialScaler )
			{
				reset = true;
				m_mfxSpatialScaler = nil;
			}

			auto scaler = m_temporalScaler->temporalScaler;
			auto queue = renderContext.GetPrimaryRenderContext().GetMetalWorkQueue();
			queue->EndEncoder();

			scaler.reset = reset;
			scaler.colorTexture = MetalUpscalingUtils::GetMetalTexture( dispatchParameters.input );
			scaler.depthTexture = MetalUpscalingUtils::GetMetalTexture( dispatchParameters.depth );
			scaler.motionTexture = MetalUpscalingUtils::GetMetalTexture( dispatchParameters.velocity );
			scaler.outputTexture = output;
			scaler.depthReversed = true;
			scaler.jitterOffsetX = m_jitterX;
			scaler.jitterOffsetY = m_jitterY;

			[scaler encodeToCommandBuffer:queue->GetCommandBuffer()];

			return Tr2UpscalingAL::Result::OK;
		}

		if( m_mfxSpatialScaler != nil )
		{
			auto queue = renderContext.GetPrimaryRenderContext().GetMetalWorkQueue();
			queue->EndEncoder();

			m_mfxSpatialScaler.colorTexture = MetalUpscalingUtils::GetMetalTexture( dispatchParameters.input );
			m_mfxSpatialScaler.outputTexture = output;

			[m_mfxSpatialScaler encodeToCommandBuffer:queue->GetCommandBuffer()];
		}
		else
		{
			CCP_LOGERR( "Trying to dispatch upscaling without temporal or spatial scaler..." );
			return Tr2UpscalingAL::Result::CONTEXT_SETUP_FAILED;
		}
	}
	return Tr2UpscalingAL::Result::OK;
}

#endif
