// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "Tr2ShaderProgramALVulkan.h"
#include "Tr2PrimaryRenderContextVulkan.h"
#include "Tr2ShaderALVulkan.h"
#include "Tr2ShaderBindingABIVulkan.h"
#include "UtilitiesVulkan.h"
#include "ALLog.h"


using namespace Tr2RenderContextEnum;


namespace
{
	VkDescriptorType GetDescriptorType( Tr2ShaderRegisterAL::RegisterType registerType )
	{
		switch( registerType )
		{
		case Tr2ShaderRegisterAL::CONSTANT_BUFFER:
			return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
		case Tr2ShaderRegisterAL::SAMPLER:
			return VK_DESCRIPTOR_TYPE_SAMPLER;
		default:
			// HLSL Buffer<T> compiles to a uniform texel buffer and RWBuffer<T> to a
			// storage texel buffer (verified from dxc SPIR-V: OpTypeImage ... Buffer,
			// Sampled=1 and Sampled=2), so the typed UAV register takes a texel
			// descriptor + VkBufferView, while UAV_STRUCTURED_BUFFER takes a
			// STORAGE_BUFFER + VkDescriptorBufferInfo. Textures take STORAGE_IMAGE.
			if( registerType & Tr2ShaderRegisterAL::UAV_REGISTER_FLAG )
			{
				if( registerType == Tr2ShaderRegisterAL::UAV_BUFFER )
				{
					return VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
				}
				if( registerType == Tr2ShaderRegisterAL::UAV_STRUCTURED_BUFFER )
				{
					return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
				}
				return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			}
			// The SRV mirror of the above: typed SRV_BUFFER is a uniform texel buffer,
			// SRV_STRUCTURED_BUFFER is a storage buffer, textures are sampled images.
			if( registerType & Tr2ShaderRegisterAL::SRV_REGISTER_FLAG )
			{
				if( registerType == Tr2ShaderRegisterAL::SRV_BUFFER )
				{
					return VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
				}
				if( registerType == Tr2ShaderRegisterAL::SRV_STRUCTURED_BUFFER )
				{
					return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
				}
				return VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
			}
			return VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
		}
	}

	// The binding-number block a register lives in -- RegisterClassOffset, and the
	// whole binding formula with it -- now lives in Tr2ShaderBindingABIVulkan.h, so
	// that trinityal/tests/ShaderBindingABI.cpp can derive its expected SPIR-V
	// decorations by calling the same code this file calls, instead of tabulating
	// sixteen expected numbers that would keep passing while the formula drifted.
	// That header carries the full rationale (four HLSL classes vs. six descriptor
	// kinds; why b and u can share block 0; what Tasks 4e and 4f got wrong).
}

namespace TrinityALImpl
{
	Tr2ShaderProgramAL::Tr2ShaderProgramAL()
		:m_owner( nullptr ),
		m_resourceLayout( VK_NULL_HANDLE ),
		m_constantLayout( VK_NULL_HANDLE ),
		m_emptyLayout( VK_NULL_HANDLE ),
		m_computePipeline( VK_NULL_HANDLE ),
		m_pipelineLayout( VK_NULL_HANDLE )
	{
	}

	Tr2ShaderProgramAL::~Tr2ShaderProgramAL()
	{
		Destroy();
	}

	ALResult Tr2ShaderProgramAL::Create( ::Tr2ShaderAL* shaders, size_t count, Tr2PrimaryRenderContextAL& renderContext )
	{
		Destroy();

		if( !renderContext.IsValid() )
		{
			return E_INVALIDCALL;
		}

		if( count == 0 )
		{
			return E_INVALIDARG;
		}

		uint32_t bitmask = 0;

		for( size_t i = 0; i < count; ++i )
		{
			if( !shaders[i].IsValid() )
			{
				return E_INVALIDARG;
			}
			auto mask = 1 << shaders[i].GetType();
			if( ( mask & bitmask ) != 0 )
			{
				return E_INVALIDARG;
			}
			bitmask |= mask;
		}
		auto csBit = 1 << COMPUTE_SHADER;
		if( ( bitmask & csBit ) != 0 && ( bitmask & ~csBit ) != 0 )
		{
			return E_INVALIDARG;
		}

		m_shaderInfo.reserve( count );
		m_shaders.reserve( count );

		std::map<VkDescriptorType, uint32_t> poolCounts;

		std::vector<VkDescriptorSetLayoutBinding> resourceSetBindings, constantBindings;

		for( size_t i = 0; i < count; ++i )
		{
			VkPipelineShaderStageCreateInfo info = {
				VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
				nullptr,
			};
			switch( shaders[i].GetType() )
			{
			case VERTEX_SHADER:
				info.stage = VK_SHADER_STAGE_VERTEX_BIT;
				m_shaderInputs = shaders[i].m_shader->m_signature.pipelineInputs;
				break;
			case PIXEL_SHADER:
				info.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
				break;
			case COMPUTE_SHADER:
				info.stage = VK_SHADER_STAGE_COMPUTE_BIT;
				break;
			case GEOMETRY_SHADER:
				info.stage = VK_SHADER_STAGE_GEOMETRY_BIT;
				break;
			case HULL_SHADER:
				info.stage = VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT;
				break;
			case DOMAIN_SHADER:
				info.stage = VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
				break;
			}
			info.module = shaders[i].m_shader->m_shader;
			// The module's own entry point name, read out of the SPIR-V at Tr2ShaderAL::Create.
			// It is not "main" -- dxc names it after the HLSL entry function, so a hardcoded
			// "main" fails vkCreateGraphicsPipelines under
			// VUID-VkPipelineShaderStageCreateInfo-pName-00707 and every draw becomes a no-op.
			// The pointer's lifetime is the shader's, which m_shaders below holds -- the same
			// assumption info.module already makes.
			info.pName = shaders[i].m_shader->m_entryPoint.c_str();
			m_shaderInfo.push_back( info );
			m_shaders.push_back( shaders[i] );

			auto& inputs = shaders[i].m_shader->m_signature.registers;
			for( auto it = begin( inputs ); it != end( inputs ); ++it )
			{
				// descriptorCount is the array size: `Texture2D maps[4] : register( t0 )` is ONE
				// binding with four descriptors, in the SPIR-V dxc emits and therefore here. A
				// layout that said 1 made vkUpdateDescriptorSets write element 0 alone and left
				// three descriptors undefined -- legal to record, wrong to sample (item 12).
				const uint32_t arrayCount = it->arrayCount ? it->arrayCount : 1;
				VkDescriptorSetLayoutBinding binding = {
					Tr2VulkanBindingABI::BindingNumber( it->registerType, it->registerIndex, shaders[i].GetType() ),
					GetDescriptorType( it->registerType ),
					arrayCount,
					static_cast<VkShaderStageFlags>( info.stage ),
					nullptr
				};

				if( it->registerType == Tr2ShaderRegisterAL::CONSTANT_BUFFER )
				{
					constantBindings.push_back( binding );
				}
				else
				{
					// The pool has to hold every descriptor the layout declares, not every binding.
					poolCounts[binding.descriptorType] += arrayCount;
					resourceSetBindings.push_back( binding );
				}

				RegisterInput ri = { binding.binding, static_cast<uint32_t>( shaders[i].GetType() ), it->registerIndex, arrayCount, it->registerType, binding.descriptorType, false };
				m_registerInput.push_back( ri );
			}
		}

		FORWARD_HR( CreateLayoutsVulkan( resourceSetBindings, constantBindings, poolCounts, renderContext ) );
		m_owner = &renderContext;

		m_registerMap = Tr2RegisterMapAL( shaders, count );

		return S_OK;
	}


	ALResult Tr2ShaderProgramAL::CreateLayoutsVulkan( const std::vector<VkDescriptorSetLayoutBinding>& resourceSetBindings,
													  const std::vector<VkDescriptorSetLayoutBinding>& constantBindings,
													  const std::map<VkDescriptorType, uint32_t>& poolCounts,
													  Tr2PrimaryRenderContextAL& renderContext )
	{
		if( !resourceSetBindings.empty() )
		{
			VkDescriptorSetLayoutCreateInfo layoutInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0 };
			layoutInfo.bindingCount = uint32_t( resourceSetBindings.size() );
			layoutInfo.pBindings = resourceSetBindings.data();

			VkDescriptorSetLayout layout;
			CR_RETURN_HR( Vk2Al( vkCreateDescriptorSetLayout( renderContext.m_device, &layoutInfo, nullptr, &layout ) ) );

			m_resourceLayout = layout;
		}

		if( !constantBindings.empty() )
		{
			for( auto it = begin( constantBindings ); it != end( constantBindings ); ++it )
			{
				m_constantBindings.insert( it->binding );
			}

			VkDescriptorSetLayoutCreateInfo layoutInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0 };
			layoutInfo.bindingCount = uint32_t( constantBindings.size() );
			layoutInfo.pBindings = constantBindings.data();

			VkDescriptorSetLayout layout;
			CR_RETURN_HR( Vk2Al( vkCreateDescriptorSetLayout( renderContext.m_device, &layoutInfo, nullptr, &layout ) ) );

			m_constantLayout = layout;
		}

		// The descriptor pool carries one size entry per distinct VkDescriptorType.
		// poolCounts was tallied from each register's real descriptor type, so typed
		// and structured buffers land in distinct entries rather than being collapsed
		// (the pre-Phase-2b code both collapsed SRV/UAV buffer types and then emitted
		// duplicate entries from the resource array twice). Constants are excluded
		// here -- their write path (descriptor set 0) is separate and comes later.
		for( auto it = begin( poolCounts ); it != end( poolCounts ); ++it )
		{
			VkDescriptorPoolSize poolSize = { it->first, it->second };
			m_poolSizes.push_back( poolSize );
		}

		uint32_t size = 0;
		VkDescriptorSetLayout layouts[2];
		if( m_resourceLayout || m_constantLayout )
		{
			if( m_constantLayout )
			{
				layouts[size++] = m_constantLayout;
			}
			else
			{
				VkDescriptorSetLayoutCreateInfo emptyLayoutInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 0, nullptr };
				CR_RETURN_HR( Vk2Al( vkCreateDescriptorSetLayout( renderContext.m_device, &emptyLayoutInfo, nullptr, &m_emptyLayout ) ) );

				layouts[size++] = m_emptyLayout;
			}
			if( m_resourceLayout )
			{
				layouts[size++] = m_resourceLayout;
			}
		}
		VkPipelineLayoutCreateInfo layoutInfo = {
			VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
			nullptr,
			0,
			size,
			layouts,
			0,
			nullptr
		};

		CR_RETURN_HR( Vk2Al( vkCreatePipelineLayout( renderContext.m_device, &layoutInfo, nullptr, &m_pipelineLayout ) ) );
		return S_OK;
	}


	ALResult Tr2ShaderProgramAL::CreateRtGlobalVulkan( const Tr2ShaderSignatureAL& signature,
													   const Tr2BindingSetVulkan& accelerationStructures,
													   const Tr2BindingSetVulkan& usedBindings,
													   Tr2PrimaryRenderContextAL& renderContext )
	{
		Destroy();

		if( !renderContext.IsValid() )
		{
			return E_INVALIDCALL;
		}
		// First, so that Destroy releases whatever a failure below leaves created.
		m_owner = &renderContext;

		const VkShaderStageFlags rayTracingStages = VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_ANY_HIT_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR | VK_SHADER_STAGE_INTERSECTION_BIT_KHR | VK_SHADER_STAGE_CALLABLE_BIT_KHR;
		const ShaderType bindingStage = COMPUTE_SHADER;

		std::map<VkDescriptorType, uint32_t> poolCounts;
		std::vector<VkDescriptorSetLayoutBinding> resourceSetBindings, constantBindings;
		Tr2BindingSetVulkan declared;

		for( auto it = begin( signature.registers ); it != end( signature.registers ); ++it )
		{
			const uint32_t set = Tr2VulkanBindingABI::DescriptorSetIndex( it->registerType );
			const uint32_t bindingNumber = Tr2VulkanBindingABI::BindingNumber( it->registerType, it->registerIndex, bindingStage );
			const auto key = std::make_pair( set, bindingNumber );
			const VkDescriptorType type = accelerationStructures.count( key ) ? VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR : GetDescriptorType( it->registerType );
			const bool constant = set == Tr2VulkanBindingABI::DESCRIPTOR_SET_CONSTANTS;
			auto& bindings = constant ? constantBindings : resourceSetBindings;

			if( !declared.insert( key ).second )
			{
				for( auto& existing : bindings )
				{
					if( existing.binding == bindingNumber && existing.descriptorType != type )
					{
						CCP_AL_LOGERR( "Tr2RtPipelineStateAL: global set %u binding %u is declared as two descriptor types", set, bindingNumber );
						return E_INVALIDARG;
					}
				}
				continue;
			}

			const uint32_t arrayCount = it->arrayCount ? it->arrayCount : 1;
			VkDescriptorSetLayoutBinding binding = { bindingNumber, type, arrayCount, rayTracingStages, nullptr };
			bindings.push_back( binding );
			if( !constant )
			{
				poolCounts[type] += arrayCount;
			}
			RegisterInput ri = { bindingNumber, static_cast<uint32_t>( bindingStage ), it->registerIndex, arrayCount, it->registerType, type, usedBindings.count( key ) == 0 };
			m_registerInput.push_back( ri );
		}

		// A binding a module reads that the signature does not declare would fail pipeline
		// creation with a VUID; name it instead.
		for( auto& used : usedBindings )
		{
			if( !declared.count( used ) )
			{
				CCP_AL_LOGERR( "Tr2RtPipelineStateAL: a library reads set %u binding %u, which the global input does not declare", used.first, used.second );
				return E_INVALIDARG;
			}
		}

		FORWARD_HR( CreateLayoutsVulkan( resourceSetBindings, constantBindings, poolCounts, renderContext ) );

		m_registerMap = Tr2RegisterMapAL( &bindingStage, &signature, 1 );
		return S_OK;
	}


	void Tr2ShaderProgramAL::Destroy()
	{
		if( m_owner )
		{
			m_owner->DestroyLaterVulkan( m_resourceLayout, vkDestroyDescriptorSetLayout );
			m_owner->DestroyLaterVulkan( m_constantLayout, vkDestroyDescriptorSetLayout );
			m_owner->DestroyLaterVulkan( m_emptyLayout, vkDestroyDescriptorSetLayout );
			if( m_computePipeline )
			{
				m_owner->DestroyLaterVulkan( m_computePipeline, vkDestroyPipeline );
				m_computePipeline = VK_NULL_HANDLE;
			}
			m_owner->DestroyLaterVulkan( m_pipelineLayout, vkDestroyPipelineLayout );
			m_resourceLayout = VK_NULL_HANDLE;
			m_constantLayout = VK_NULL_HANDLE;
			m_constantBindings.clear();
			m_emptyLayout = VK_NULL_HANDLE;
			m_pipelineLayout = VK_NULL_HANDLE;
			m_owner = nullptr;
		}
		m_shaders.clear();
		m_shaderInfo.clear();
		m_shaderInputs.clear();

		m_poolSizes.clear();
		m_registerInput.clear();
		m_registerMap = Tr2RegisterMapAL();
	}

	ALResult Tr2ShaderProgramAL::GetComputePipelineVulkan( VkPipeline& pipeline, bool* created )
	{
		if( created )
		{
			*created = false;
		}
		if( !m_computePipeline )
		{
			if( !m_owner || !m_pipelineLayout || m_shaderInfo.size() != 1 || m_shaderInfo[0].stage != VK_SHADER_STAGE_COMPUTE_BIT )
			{
				return E_INVALIDCALL;
			}
			VkComputePipelineCreateInfo pipelineInfo = {
				VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
				nullptr,
				0,
				m_shaderInfo[0],
				m_pipelineLayout,
				VK_NULL_HANDLE,
				0
			};
			CR_RETURN_HR( Vk2Al( vkCreateComputePipelines( m_owner->m_device, m_owner->m_pipelineCache, 1, &pipelineInfo, nullptr, &m_computePipeline ) ) );
			if( created )
			{
				*created = true;
			}
		}
		pipeline = m_computePipeline;
		return S_OK;
	}

	bool Tr2ShaderProgramAL::IsValid() const
	{
		return !m_shaderInfo.empty();
	}

	Tr2ALMemoryType Tr2ShaderProgramAL::GetMemoryClass() const
	{
		return AL_MEMORY_MANAGED;
	}

	void Tr2ShaderProgramAL::Describe( Tr2DeviceResourceDescriptionAL& description ) const
	{
		description["type"] = "Tr2ShaderProgramAL";
	}

	const Tr2RegisterMapAL& Tr2ShaderProgramAL::GetRegisterMap() const
	{
		return m_registerMap;
	}

	ALResult Tr2ShaderProgramAL::SetName( const char* )
	{
		return E_NOTIMPL;
	}
}

#endif