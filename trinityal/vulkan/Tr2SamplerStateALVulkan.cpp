// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "Tr2SamplerStateALVulkan.h"
#include "Tr2PrimaryRenderContextVulkan.h"
#include "UtilitiesVulkan.h"

extern uint32_t g_forceAnisotropy;

namespace TrinityALImpl
{
	Tr2SamplerStateAL::Tr2SamplerStateAL()
		:m_sampler( VK_NULL_HANDLE ),
		m_owner( nullptr )
	{
	}

	Tr2SamplerStateAL::~Tr2SamplerStateAL()
	{
		Destroy();
	}

	ALResult Tr2SamplerStateAL::Create( const Tr2SamplerDescription& description, Tr2PrimaryRenderContextAL &renderContext )
	{
		Destroy();
		if( !renderContext.IsValid() )
		{
			return E_INVALIDARG;
		}

		// Direct3D's rules, as on the other backends: one anisotropic filter makes the whole
		// sampler anisotropic, and that includes going between mip levels linearly.
		const uint32_t maxAnisotropy = g_forceAnisotropy ? g_forceAnisotropy : description.m_maxAnisotropy;
		const bool isAnisotropic = g_forceAnisotropy != 1 && maxAnisotropy > 0 && (
			description.m_minFilter == Tr2RenderContextEnum::TF_ANISOTROPIC ||
			description.m_magFilter == Tr2RenderContextEnum::TF_ANISOTROPIC ||
			description.m_mipFilter == Tr2RenderContextEnum::TF_ANISOTROPIC );
		// Without the extension for custom colours Vulkan has these three, the ones a static
		// sampler has on DX12.
		const VkBorderColor borderColor =
			description.m_borderColor[0] > 0 ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE :
			description.m_borderColor[3] > 0 ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK :
			VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
		VkSamplerCreateInfo createInfo = {
			VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
			nullptr,
			0,
			description.m_magFilter == Tr2RenderContextEnum::TF_POINT && !isAnisotropic ? VK_FILTER_NEAREST : VK_FILTER_LINEAR,
			description.m_minFilter == Tr2RenderContextEnum::TF_POINT && !isAnisotropic ? VK_FILTER_NEAREST : VK_FILTER_LINEAR,
			description.m_mipFilter <= Tr2RenderContextEnum::TF_POINT && !isAnisotropic ? VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR,
			VkSamplerAddressMode( description.m_addressU - 1 ),
			VkSamplerAddressMode( description.m_addressV - 1 ),
			VkSamplerAddressMode( description.m_addressW - 1 ),
			description.m_mipLODBias,
			isAnisotropic,
			std::min( float( maxAnisotropy ), renderContext.m_physicalDeviceProperties.limits.maxSamplerAnisotropy ),
			description.m_isComparisonFilter,
			VkCompareOp( description.m_comparisonFunc - 1),
			description.m_minLOD,
			description.m_mipFilter == Tr2RenderContextEnum::TF_NONE ? description.m_minLOD : description.m_maxLOD,
			borderColor,
			VK_FALSE
		};

		CR_RETURN_HR( Vk2Al( vkCreateSampler( renderContext.m_device, &createInfo, nullptr, &m_sampler ) ) );
		m_owner = &renderContext;

		return S_OK;
	}

	void Tr2SamplerStateAL::Destroy()
	{
		if( m_owner )
		{
			m_owner->DestroyLaterVulkan( m_sampler, vkDestroySampler );
			m_sampler = VK_NULL_HANDLE;
			m_owner = nullptr;
		}
	}

	bool Tr2SamplerStateAL::IsValid() const
	{
		return m_sampler != VK_NULL_HANDLE;
	}

	Tr2ALMemoryType Tr2SamplerStateAL::GetMemoryClass() const
	{
		return AL_MEMORY_VIDEO;
	}

	void Tr2SamplerStateAL::Describe( Tr2DeviceResourceDescriptionAL& description ) const
	{
		description["type"] = "Tr2SamplerStateAL";
	}

	ALResult Tr2SamplerStateAL::SetName( const char* )
	{
		return E_NOTIMPL;
	}

	uint32_t Tr2SamplerStateAL::GetIndexInHeap() const
	{
		return 0xffffffff;
	}
}


#endif