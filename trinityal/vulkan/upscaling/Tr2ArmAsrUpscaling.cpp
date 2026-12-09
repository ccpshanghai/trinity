// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "Tr2ArmAsrUpscaling.h"
#include "../Tr2PrimaryRenderContextVulkan.h"
#include "../../ALLog.h"

#if TRINITY_WITH_ARM_ASR

#include <host/ffxm_fsr2.h>
#include <host/backends/vk/ffxm_vk.h>

#include <cmath>

// The library's Vulkan backend: its scratch memory and interface, shared by every context on the
// device. vkDevice is kept here because the interface points at it.
struct ArmAsrBackend
{
	arm::VkDeviceContext vkDevice = {};
	std::vector<uint8_t> scratch;
	arm::FfxmInterface backendInterface = {};
};

struct ArmAsrFsr2Context
{
	arm::FfxmFsr2Context context = {};
	bool withExposure = false;
};

namespace
{
// Upscaling contexts on one device (one per view that upscales).
const size_t MAX_CONTEXTS = 4;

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
	case Tr2UpscalingAL::Setting::ULTRA_PERFORMANCE:
		return 3.0f;
	default:
		CCP_LOGERR( "Arm ASR: invalid upscaling setting %d; upscaling by 1.0", int( setting ) );
		return 1.0f;
	}
}

arm::FfxmFsr2ShaderQualityMode ShaderQualityMode( Tr2UpscalingAL::Setting setting )
{
	switch( setting )
	{
	case Tr2UpscalingAL::Setting::BALANCED:
		return arm::FFXM_FSR2_SHADER_QUALITY_MODE_BALANCED;
	case Tr2UpscalingAL::Setting::PERFORMANCE:
		return arm::FFXM_FSR2_SHADER_QUALITY_MODE_PERFORMANCE;
	case Tr2UpscalingAL::Setting::ULTRA_PERFORMANCE:
		return arm::FFXM_FSR2_SHADER_QUALITY_MODE_ULTRA_PERFORMANCE;
	default:
		return arm::FFXM_FSR2_SHADER_QUALITY_MODE_QUALITY;
	}
}

// The formats the library can view; anything else is not a valid input or output.
arm::FfxmSurfaceFormat SurfaceFormat( Tr2RenderContextEnum::PixelFormat format )
{
	switch( format )
	{
	case Tr2RenderContextEnum::PIXEL_FORMAT_R32G32B32A32_FLOAT:
		return arm::FFXM_SURFACE_FORMAT_R32G32B32A32_FLOAT;
	case Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_FLOAT:
		return arm::FFXM_SURFACE_FORMAT_R16G16B16A16_FLOAT;
	case Tr2RenderContextEnum::PIXEL_FORMAT_R11G11B10_FLOAT:
		return arm::FFXM_SURFACE_FORMAT_R11G11B10_FLOAT;
	case Tr2RenderContextEnum::PIXEL_FORMAT_R8G8B8A8_UNORM:
		return arm::FFXM_SURFACE_FORMAT_R8G8B8A8_UNORM;
	case Tr2RenderContextEnum::PIXEL_FORMAT_R8G8B8A8_UNORM_SRGB:
		return arm::FFXM_SURFACE_FORMAT_R8G8B8A8_SRGB;
	case Tr2RenderContextEnum::PIXEL_FORMAT_R16G16_FLOAT:
		return arm::FFXM_SURFACE_FORMAT_R16G16_FLOAT;
	case Tr2RenderContextEnum::PIXEL_FORMAT_R16_FLOAT:
		return arm::FFXM_SURFACE_FORMAT_R16_FLOAT;
	case Tr2RenderContextEnum::PIXEL_FORMAT_R8_UNORM:
		return arm::FFXM_SURFACE_FORMAT_R8_UNORM;
	case Tr2RenderContextEnum::PIXEL_FORMAT_R32_FLOAT:
	case Tr2RenderContextEnum::PIXEL_FORMAT_D32_FLOAT:
		return arm::FFXM_SURFACE_FORMAT_R32_FLOAT;
	default:
		return arm::FFXM_SURFACE_FORMAT_UNKNOWN;
	}
}

// Hands the texture to the library in `layout`, which is the layout the library returns it in.
// A null texture is the library's "no resource".
arm::FfxmResource HandOver( Tr2RenderContextAL& renderContext, const Tr2TextureAL* texture, VkImageLayout layout, arm::FfxmResourceUsage usage, arm::FfxmResourceStates state )
{
	if( !texture || !texture->IsValid() )
	{
		return arm::FfxmResource{};
	}
	arm::FfxmResourceDescription description = {};
	description.type = arm::FFXM_RESOURCE_TYPE_TEXTURE2D;
	description.format = SurfaceFormat( texture->GetFormat() );
	description.width = texture->GetWidth();
	description.height = texture->GetHeight();
	description.depth = 1;
	description.mipCount = 1;
	description.flags = arm::FFXM_RESOURCE_FLAGS_NONE;
	description.usage = usage;
	VkImage image = renderContext.TransitionForExternalVulkan( *texture, layout );
	return arm::ffxmGetResourceVK( reinterpret_cast<void*>( image ), description, nullptr, state );
}
}

Tr2ArmAsrUpscalingTechnique::Tr2ArmAsrUpscalingTechnique( Tr2RenderContextAL& renderContext, Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, bool frameGeneration, uint32_t adapter ) :
	Tr2UpscalingTechniqueAL( renderContext, technique, setting, frameGeneration, adapter )
{
	SanitizeState();
}

Tr2ArmAsrUpscalingTechnique::~Tr2ArmAsrUpscalingTechnique()
{
	// The contexts use the backend, which is destroyed before the base class's members.
	m_contexts.clear();
}

std::vector<Tr2UpscalingAL::Setting> Tr2ArmAsrUpscalingTechnique::GetAvailableSettings() const
{
	return {
		Tr2UpscalingAL::Setting::QUALITY,
		Tr2UpscalingAL::Setting::BALANCED,
		Tr2UpscalingAL::Setting::PERFORMANCE,
		Tr2UpscalingAL::Setting::ULTRA_PERFORMANCE,
	};
}

bool Tr2ArmAsrUpscalingTechnique::IsTemporal() const
{
	return true;
}

bool Tr2ArmAsrUpscalingTechnique::IsAvailable() const
{
	const Tr2PrimaryRenderContextAL& primary = m_renderContext.GetPrimaryRenderContext();
	if( !primary.IsValid() )
	{
		return false;
	}
	// The library ships its shaders as 16-bit permutations only.
	return primary.GetCaps().SupportsFloat16() && primary.m_enabledFeatures.shaderStorageImageExtendedFormats == VK_TRUE;
}

Tr2UpscalingContextAL* Tr2ArmAsrUpscalingTechnique::CreateContextInstance( Tr2UpscalingAL::UpscalingContextParams params )
{
	if( !m_backend )
	{
		Tr2PrimaryRenderContextAL& primary = m_renderContext.GetPrimaryRenderContext();
		auto backend = std::make_unique<ArmAsrBackend>();
		backend->vkDevice = { primary.m_device, primary.m_physicalDevice, vkGetDeviceProcAddr };
		const size_t contexts = FFXM_FSR2_CONTEXT_COUNT * MAX_CONTEXTS;
		backend->scratch.resize( arm::ffxmGetScratchMemorySizeVK( primary.m_physicalDevice, contexts ) );
		const auto error = arm::ffxmGetInterfaceVK( &backend->backendInterface, arm::ffxmGetDeviceVK( &backend->vkDevice ), backend->scratch.data(), backend->scratch.size(), contexts );
		if( error != arm::FFXM_OK )
		{
			CCP_LOGERR( "Arm ASR: ffxmGetInterfaceVK failed (%d)", int( error ) );
			return nullptr;
		}
		m_backend = std::move( backend );
	}
	return new Tr2ArmAsrUpscalingContext( *m_backend, m_setting, params );
}

Tr2ArmAsrUpscalingContext::Tr2ArmAsrUpscalingContext( ArmAsrBackend& backend, Tr2UpscalingAL::Setting setting, Tr2UpscalingAL::UpscalingContextParams params ) :
	Tr2UpscalingContextAL( setting, false, params ),
	m_backend( backend ),
	m_jitterPhaseCount( 1 ),
	m_needsReset( true ),
	m_creationFailed( false )
{
	m_upscaling = UpscalingRatio( setting );
	m_renderWidth = Tr2UpscalingAL::ConvertDisplaySizeToRenderSize( m_displayWidth, m_upscaling );
	m_renderHeight = Tr2UpscalingAL::ConvertDisplaySizeToRenderSize( m_displayHeight, m_upscaling );
	m_jitterPhaseCount = std::max( 1, arm::ffxmFsr2GetJitterPhaseCount( int32_t( m_renderWidth ), int32_t( m_displayWidth ) ) );
}

Tr2ArmAsrUpscalingContext::~Tr2ArmAsrUpscalingContext()
{
	DestroyFsr2Context();
}

void Tr2ArmAsrUpscalingContext::DestroyFsr2Context()
{
	if( !m_fsr2 )
	{
		return;
	}
	vkDeviceWaitIdle( m_backend.vkDevice.vkDevice );
	arm::ffxmFsr2ContextDestroy( &m_fsr2->context );
	m_fsr2.reset();
}

bool Tr2ArmAsrUpscalingContext::EnsureFsr2Context( bool withExposure )
{
	if( m_fsr2 && m_fsr2->withExposure == withExposure )
	{
		return true;
	}
	// A failed creation can keep the backend's slot for this context, so it is not retried.
	if( m_creationFailed )
	{
		return false;
	}
	DestroyFsr2Context();

	arm::FfxmFsr2ContextDescription description = {};
	description.qualityMode = ShaderQualityMode( m_setting );
	// trinity's depth is reversed (1 at the near plane) and its scene colour is HDR.
	description.flags = arm::FFXM_FSR2_ENABLE_DEPTH_INVERTED | arm::FFXM_FSR2_ENABLE_HIGH_DYNAMIC_RANGE;
	if( !withExposure )
	{
		description.flags |= arm::FFXM_FSR2_ENABLE_AUTO_EXPOSURE;
	}
	description.maxRenderSize = { m_renderWidth, m_renderHeight };
	description.displaySize = { m_displayWidth, m_displayHeight };
	description.backendInterface = m_backend.backendInterface;
	description.fpMessage = nullptr;

	auto fsr2 = std::make_unique<ArmAsrFsr2Context>();
	fsr2->withExposure = withExposure;
	const auto error = arm::ffxmFsr2ContextCreate( &fsr2->context, &description );
	if( error != arm::FFXM_OK )
	{
		m_creationFailed = true;
		CCP_LOGERR( "Arm ASR: ffxmFsr2ContextCreate failed (%d) for %ux%u to %ux%u", int( error ), m_renderWidth, m_renderHeight, m_displayWidth, m_displayHeight );
		return false;
	}
	m_fsr2 = std::move( fsr2 );
	m_needsReset = true;
	return true;
}

bool Tr2ArmAsrUpscalingContext::HasSharpening() const
{
	return false;
}

void Tr2ArmAsrUpscalingContext::UpdateJitter()
{
	m_jitterIndex = ( m_jitterIndex + 1 ) % uint32_t( m_jitterPhaseCount );
	// In render pixels; the projection is offset by (2x/w, -2y/h), as the library expects.
	arm::ffxmFsr2GetJitterOffset( &m_jitterX, &m_jitterY, int32_t( m_jitterIndex ), m_jitterPhaseCount );
}

uint32_t Tr2ArmAsrUpscalingContext::GetDispatchRequirements() const
{
	return Tr2UpscalingAL::DispatchRequirements::VELOCITY | Tr2UpscalingAL::DispatchRequirements::DEPTH |
		Tr2UpscalingAL::DispatchRequirements::REACTIVE | Tr2UpscalingAL::DispatchRequirements::OPTIONAL_EXPOSURE;
}

Tr2UpscalingAL::Result Tr2ArmAsrUpscalingContext::Dispatch( Tr2UpscalingAL::DispatchParameters& p )
{
	if( !AreDispatchParametersValid( p ) )
	{
		return Tr2UpscalingAL::Result::INCORRECT_INPUT;
	}
	// The library views depth as D32_SFLOAT, whatever the image's format.
	if( p.depth->GetFormat() != Tr2RenderContextEnum::PIXEL_FORMAT_D32_FLOAT )
	{
		CCP_AL_LOGWARN_LIMITED( "Arm ASR: depth must be D32_FLOAT, not format %d", int( p.depth->GetFormat() ) );
		return Tr2UpscalingAL::Result::INCORRECT_INPUT;
	}
	if( SurfaceFormat( p.input->GetFormat() ) == arm::FFXM_SURFACE_FORMAT_UNKNOWN || SurfaceFormat( p.output->GetFormat() ) == arm::FFXM_SURFACE_FORMAT_UNKNOWN )
	{
		CCP_AL_LOGWARN_LIMITED( "Arm ASR: unsupported colour format (input %d, output %d)", int( p.input->GetFormat() ), int( p.output->GetFormat() ) );
		return Tr2UpscalingAL::Result::INCORRECT_INPUT;
	}
	if( !EnsureFsr2Context( p.exposure != nullptr ) )
	{
		return Tr2UpscalingAL::Result::CONTEXT_SETUP_FAILED;
	}

	auto& renderContext = m_params.renderContext;
	if( renderContext.IsPrepareOnlyVulkan() )
	{
		// Not run at all: the library records into the command buffer itself and keeps a history
		// of its own, and neither may see a frame that is not rendered.
		return Tr2UpscalingAL::Result::OK;
	}
	GPU_REGION_AL( renderContext, "Arm ASR" );
	renderContext.EndRenderPassVulkan();

	// Each image goes in, and comes back, in the layout of the state it is described with: the
	// library returns every image it was handed to that state.
	const auto read = arm::FFXM_RESOURCE_STATE_COMPUTE_READ;
	const VkImageLayout readLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	// Depth is read through a D32_SFLOAT view with the depth aspect, in the depth read-only layout.
	const VkImageLayout depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
	// The final pass draws into the output as a colour attachment.
	const VkImageLayout outputLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

	arm::FfxmFsr2DispatchDescription description = {};
	description.commandList = arm::ffxmGetCommandListVK( renderContext.m_commandBuffer );
	description.color = HandOver( renderContext, p.input, readLayout, arm::FFXM_RESOURCE_USAGE_READ_ONLY, read );
	description.depth = HandOver( renderContext, p.depth, depthLayout, arm::FFXM_RESOURCE_USAGE_DEPTHTARGET, read );
	description.motionVectors = HandOver( renderContext, p.velocity, readLayout, arm::FFXM_RESOURCE_USAGE_READ_ONLY, read );
	description.exposure = HandOver( renderContext, p.exposure, readLayout, arm::FFXM_RESOURCE_USAGE_READ_ONLY, read );
	description.reactive = HandOver( renderContext, p.reactive, readLayout, arm::FFXM_RESOURCE_USAGE_READ_ONLY, read );
	description.output = HandOver( renderContext, p.output, outputLayout, arm::FFXM_RESOURCE_USAGE_RENDERTARGET, arm::FFXM_RESOURCE_STATE_PIXEL_WRITE );
	description.jitterOffset = { m_jitterX, m_jitterY };
	// trinity's velocity is uvPrevious - uvCurrent in texture space; the library wants pixels.
	description.motionVectorScale = { float( m_renderWidth ), float( m_renderHeight ) };
	description.renderSize = { m_renderWidth, m_renderHeight };
	description.enableSharpening = false;
	description.sharpness = 0.0f;
	description.frameTimeDelta = p.frameTimeDelta;
	description.preExposure = p.preExposure;
	description.reset = p.reset || m_needsReset;
	// Reversed depth: the near plane is the far value.
	description.cameraNear = p.backClip;
	description.cameraFar = p.frontClip;
	description.cameraFovAngleVertical = p.fieldOfView;
	description.viewSpaceToMetersFactor = 1.0f;

	const auto error = arm::ffxmFsr2ContextDispatch( &m_fsr2->context, &description );

	renderContext.AdoptExternalLayoutVulkan( *p.input, readLayout );
	renderContext.AdoptExternalLayoutVulkan( *p.depth, depthLayout );
	renderContext.AdoptExternalLayoutVulkan( *p.velocity, readLayout );
	if( p.exposure )
	{
		renderContext.AdoptExternalLayoutVulkan( *p.exposure, readLayout );
	}
	renderContext.AdoptExternalLayoutVulkan( *p.reactive, readLayout );
	renderContext.AdoptExternalLayoutVulkan( *p.output, outputLayout );
	renderContext.InvalidateAfterExternalCommandsVulkan();

	if( error != arm::FFXM_OK )
	{
		CCP_AL_LOGWARN_LIMITED( "Arm ASR: ffxmFsr2ContextDispatch failed (%d)", int( error ) );
		return Tr2UpscalingAL::Result::CONTEXT_SETUP_FAILED;
	}
	m_needsReset = false;
	return Tr2UpscalingAL::Result::OK;
}

#else

struct ArmAsrBackend
{
};

Tr2ArmAsrUpscalingTechnique::Tr2ArmAsrUpscalingTechnique( Tr2RenderContextAL& renderContext, Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, bool frameGeneration, uint32_t adapter ) :
	Tr2UpscalingTechniqueAL( renderContext, technique, setting, frameGeneration, adapter )
{
	SanitizeState();
}

Tr2ArmAsrUpscalingTechnique::~Tr2ArmAsrUpscalingTechnique() = default;

std::vector<Tr2UpscalingAL::Setting> Tr2ArmAsrUpscalingTechnique::GetAvailableSettings() const
{
	return {};
}

bool Tr2ArmAsrUpscalingTechnique::IsTemporal() const
{
	return true;
}

bool Tr2ArmAsrUpscalingTechnique::IsAvailable() const
{
	return false;
}

Tr2UpscalingContextAL* Tr2ArmAsrUpscalingTechnique::CreateContextInstance( Tr2UpscalingAL::UpscalingContextParams )
{
	return nullptr;
}

#endif

#endif
