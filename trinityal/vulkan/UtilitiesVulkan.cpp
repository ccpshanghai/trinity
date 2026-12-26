// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "UtilitiesVulkan.h"
#include <string>
#include <string_view>
#include <functional>
#include <algorithm>
#include <atomic>
#include "ALResult.h"
#include "Tr2PrimaryRenderContextVulkan.h"

namespace TrinityALImpl
{
	VkFormat GetVulkanFormat( Tr2RenderContextEnum::PixelFormat format )
	{
		switch( format )
		{
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32G32B32A32_TYPELESS: return VK_FORMAT_R32G32B32A32_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32G32B32A32_FLOAT: return VK_FORMAT_R32G32B32A32_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32G32B32A32_UINT: return VK_FORMAT_R32G32B32A32_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32G32B32A32_SINT: return VK_FORMAT_R32G32B32A32_SINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32G32B32_TYPELESS: return VK_FORMAT_R32G32B32_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32G32B32_FLOAT: return VK_FORMAT_R32G32B32_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32G32B32_UINT: return VK_FORMAT_R32G32B32_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32G32B32_SINT: return VK_FORMAT_R32G32B32_SINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_TYPELESS: return VK_FORMAT_R16G16B16A16_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_FLOAT: return VK_FORMAT_R16G16B16A16_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_UNORM: return VK_FORMAT_R16G16B16A16_UNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_UINT: return VK_FORMAT_R16G16B16A16_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_SNORM: return VK_FORMAT_R16G16B16A16_SNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_SINT: return VK_FORMAT_R16G16B16A16_SINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32G32_TYPELESS: return VK_FORMAT_R32G32_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32G32_FLOAT: return VK_FORMAT_R32G32_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32G32_UINT: return VK_FORMAT_R32G32_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32G32_SINT: return VK_FORMAT_R32G32_SINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32G8X24_TYPELESS: return VK_FORMAT_D32_SFLOAT_S8_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_D32_FLOAT_S8X24_UINT: return VK_FORMAT_D32_SFLOAT_S8_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32_FLOAT_X8X24_TYPELESS: return VK_FORMAT_D32_SFLOAT_S8_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_X32_TYPELESS_G8X24_UINT: return VK_FORMAT_D32_SFLOAT_S8_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R10G10B10A2_TYPELESS: return VK_FORMAT_A2B10G10R10_UNORM_PACK32;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R10G10B10A2_UNORM: return VK_FORMAT_A2B10G10R10_UNORM_PACK32;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R10G10B10A2_UINT: return VK_FORMAT_A2B10G10R10_UINT_PACK32;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R11G11B10_FLOAT: return VK_FORMAT_B10G11R11_UFLOAT_PACK32;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8G8B8A8_TYPELESS: return VK_FORMAT_R8G8B8A8_UNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8G8B8A8_UNORM: return VK_FORMAT_R8G8B8A8_UNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8G8B8A8_UNORM_SRGB: return VK_FORMAT_R8G8B8A8_SRGB;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8G8B8A8_UINT: return VK_FORMAT_R8G8B8A8_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8G8B8A8_SNORM: return VK_FORMAT_R8G8B8A8_SNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8G8B8A8_SINT: return VK_FORMAT_R8G8B8A8_SINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16G16_TYPELESS: return VK_FORMAT_R16G16_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16G16_FLOAT: return VK_FORMAT_R16G16_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16G16_UNORM: return VK_FORMAT_R16G16_UNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16G16_UINT: return VK_FORMAT_R16G16_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16G16_SNORM: return VK_FORMAT_R16G16_SNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16G16_SINT: return VK_FORMAT_R16G16_SINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32_TYPELESS: return VK_FORMAT_R32_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_D32_FLOAT: return VK_FORMAT_D32_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32_FLOAT: return VK_FORMAT_R32_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32_UINT: return VK_FORMAT_R32_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R32_SINT: return VK_FORMAT_R32_SINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R24G8_TYPELESS: return VK_FORMAT_D24_UNORM_S8_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_D24_UNORM_S8_UINT: return VK_FORMAT_D24_UNORM_S8_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R24_UNORM_X8_TYPELESS: return VK_FORMAT_D24_UNORM_S8_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_X24_TYPELESS_G8_UINT: return VK_FORMAT_D24_UNORM_S8_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8G8_TYPELESS: return VK_FORMAT_R8G8_UNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8G8_UNORM: return VK_FORMAT_R8G8_UNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8G8_UINT: return VK_FORMAT_R8G8_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8G8_SNORM: return VK_FORMAT_R8G8_SNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8G8_SINT: return VK_FORMAT_R8G8_SINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16_TYPELESS: return VK_FORMAT_R16_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16_FLOAT: return VK_FORMAT_R16_SFLOAT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_D16_UNORM: return VK_FORMAT_D16_UNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16_UNORM: return VK_FORMAT_R16_UNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT: return VK_FORMAT_R16_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16_SNORM: return VK_FORMAT_R16_SNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R16_SINT: return VK_FORMAT_R16_SINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8_TYPELESS: return VK_FORMAT_R8_UNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8_UNORM: return VK_FORMAT_R8_UNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8_UINT: return VK_FORMAT_R8_UINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8_SNORM: return VK_FORMAT_R8_SNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8_SINT: return VK_FORMAT_R8_SINT;
		case Tr2RenderContextEnum::PIXEL_FORMAT_A8_UNORM: return VK_FORMAT_UNDEFINED;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R1_UNORM: return VK_FORMAT_UNDEFINED;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R9G9B9E5_SHAREDEXP: return VK_FORMAT_E5B9G9R9_UFLOAT_PACK32;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R8G8_B8G8_UNORM: return VK_FORMAT_UNDEFINED;
		case Tr2RenderContextEnum::PIXEL_FORMAT_G8R8_G8B8_UNORM: return VK_FORMAT_UNDEFINED;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC1_TYPELESS: return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC1_UNORM: return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC1_UNORM_SRGB: return VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC2_TYPELESS: return VK_FORMAT_BC2_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC2_UNORM: return VK_FORMAT_BC2_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC2_UNORM_SRGB: return VK_FORMAT_BC2_SRGB_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC3_TYPELESS: return VK_FORMAT_BC3_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC3_UNORM: return VK_FORMAT_BC3_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC3_UNORM_SRGB: return VK_FORMAT_BC3_SRGB_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC4_TYPELESS: return VK_FORMAT_BC4_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC4_UNORM: return VK_FORMAT_BC4_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC4_SNORM: return VK_FORMAT_BC4_SNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC5_TYPELESS: return VK_FORMAT_BC5_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC5_UNORM: return VK_FORMAT_BC5_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC5_SNORM: return VK_FORMAT_BC5_SNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_B5G6R5_UNORM: return VK_FORMAT_B5G6R5_UNORM_PACK16;
		case Tr2RenderContextEnum::PIXEL_FORMAT_B5G5R5A1_UNORM: return VK_FORMAT_B5G5R5A1_UNORM_PACK16;
		case Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM: return VK_FORMAT_B8G8R8A8_UNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8X8_UNORM: return VK_FORMAT_B8G8R8A8_UNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_R10G10B10_XR_BIAS_A2_UNORM: return VK_FORMAT_UNDEFINED;
		case Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_TYPELESS: return VK_FORMAT_B8G8R8A8_UNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM_SRGB: return VK_FORMAT_B8G8R8A8_SRGB;
		case Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8X8_TYPELESS: return VK_FORMAT_B8G8R8_UNORM;
		case Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8X8_UNORM_SRGB: return VK_FORMAT_B8G8R8A8_SRGB;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC6H_TYPELESS: return VK_FORMAT_BC6H_SFLOAT_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC6H_UF16: return VK_FORMAT_BC6H_UFLOAT_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC6H_SF16: return VK_FORMAT_BC6H_SFLOAT_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC7_TYPELESS: return VK_FORMAT_BC7_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC7_UNORM: return VK_FORMAT_BC7_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_BC7_UNORM_SRGB: return VK_FORMAT_BC7_SRGB_BLOCK;
		// ASTC LDR. Only usable when the device reports and the device was created with
		// textureCompressionASTC_LDR; Tr2CapsAL::SupportsAstcTextures says which, and nothing
		// produces these formats unless it says yes (TriDevice gates the .ktx2 substitution on it).
		case Tr2RenderContextEnum::PIXEL_FORMAT_ASTC_4x4_UNORM: return VK_FORMAT_ASTC_4x4_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_ASTC_4x4_UNORM_SRGB: return VK_FORMAT_ASTC_4x4_SRGB_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_ASTC_6x6_UNORM: return VK_FORMAT_ASTC_6x6_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_ASTC_6x6_UNORM_SRGB: return VK_FORMAT_ASTC_6x6_SRGB_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_ASTC_8x8_UNORM: return VK_FORMAT_ASTC_8x8_UNORM_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_ASTC_8x8_UNORM_SRGB: return VK_FORMAT_ASTC_8x8_SRGB_BLOCK;
		// ASTC HDR: the same blocks decoded to half float. Only usable when the device was created
		// with textureCompressionASTC_HDR (logged at device creation); an HDR .ktx2 on a device
		// without it fails to create. No sRGB sibling.
		case Tr2RenderContextEnum::PIXEL_FORMAT_ASTC_4x4_SFLOAT: return VK_FORMAT_ASTC_4x4_SFLOAT_BLOCK;
		case Tr2RenderContextEnum::PIXEL_FORMAT_ASTC_6x6_SFLOAT: return VK_FORMAT_ASTC_6x6_SFLOAT_BLOCK;
		default:
			return VK_FORMAT_UNDEFINED;
		}
	}

	Tr2RenderContextEnum::PixelFormat GetAlPixelFormat( VkFormat format )
	{
		switch( format )
		{
		case VK_FORMAT_B8G8R8A8_UNORM: return Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM;
		case VK_FORMAT_B8G8R8A8_SRGB: return Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM_SRGB;
		case VK_FORMAT_R8G8B8A8_UNORM: return Tr2RenderContextEnum::PIXEL_FORMAT_R8G8B8A8_UNORM;
		case VK_FORMAT_R8G8B8A8_SRGB: return Tr2RenderContextEnum::PIXEL_FORMAT_R8G8B8A8_UNORM_SRGB;
		case VK_FORMAT_R16G16B16A16_SFLOAT: return Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_FLOAT;
		case VK_FORMAT_R16G16B16A16_UNORM: return Tr2RenderContextEnum::PIXEL_FORMAT_R16G16B16A16_UNORM;
		case VK_FORMAT_A2B10G10R10_UNORM_PACK32: return Tr2RenderContextEnum::PIXEL_FORMAT_R10G10B10A2_UNORM;
		// The two a mobile surface is most likely to offer instead of an 8-bit ordering.
		case VK_FORMAT_B5G6R5_UNORM_PACK16: return Tr2RenderContextEnum::PIXEL_FORMAT_B5G6R5_UNORM;
		case VK_FORMAT_B5G5R5A1_UNORM_PACK16: return Tr2RenderContextEnum::PIXEL_FORMAT_B5G5R5A1_UNORM;
		default:
			return Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN;
		}
	}

	VkFormat GetSrgbCounterpartVulkan( VkFormat format )
	{
		switch( format )
		{
		case VK_FORMAT_R8G8B8A8_UNORM: return VK_FORMAT_R8G8B8A8_SRGB;
		case VK_FORMAT_B8G8R8A8_UNORM: return VK_FORMAT_B8G8R8A8_SRGB;
		case VK_FORMAT_BC1_RGBA_UNORM_BLOCK: return VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
		case VK_FORMAT_BC2_UNORM_BLOCK: return VK_FORMAT_BC2_SRGB_BLOCK;
		case VK_FORMAT_BC3_UNORM_BLOCK: return VK_FORMAT_BC3_SRGB_BLOCK;
		case VK_FORMAT_BC7_UNORM_BLOCK: return VK_FORMAT_BC7_SRGB_BLOCK;
		case VK_FORMAT_ASTC_4x4_UNORM_BLOCK: return VK_FORMAT_ASTC_4x4_SRGB_BLOCK;
		case VK_FORMAT_ASTC_6x6_UNORM_BLOCK: return VK_FORMAT_ASTC_6x6_SRGB_BLOCK;
		case VK_FORMAT_ASTC_8x8_UNORM_BLOCK: return VK_FORMAT_ASTC_8x8_SRGB_BLOCK;
		default:
			// Exactly the UNORM formats GetVulkanFormat can produce that have a reachable
			// sRGB sibling. ETC2 has the same pairing and belongs here as soon as the AL can
			// name it.
			return VK_FORMAT_UNDEFINED;
		}
	}

	ALResult AllocateMemory( VkDeviceMemory& memory, const VkMemoryRequirements& memoryRequirements, VkMemoryPropertyFlagBits memoryProperty, Tr2PrimaryRenderContextAL& renderContext, VkMemoryAllocateFlags allocateFlags )
	{
		VkPhysicalDeviceMemoryProperties memoryProperties;
		vkGetPhysicalDeviceMemoryProperties( renderContext.m_physicalDevice, &memoryProperties );

		// Chained only when a flag is asked for, so every allocation that asks for none is
		// the same call it always was.
		VkMemoryAllocateFlagsInfo flagsInfo = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO };
		flagsInfo.flags = allocateFlags;

		for( uint32_t i = 0; i < memoryProperties.memoryTypeCount; ++i )
		{
			if( ( memoryRequirements.memoryTypeBits & ( 1 << i ) ) && ( ( memoryProperties.memoryTypes[i].propertyFlags & memoryProperty ) == memoryProperty ) )
			{

				VkMemoryAllocateInfo memory_allocate_info = {
					VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
					allocateFlags ? &flagsInfo : nullptr,
					memoryRequirements.size,
					i
				};

				if( vkAllocateMemory( renderContext.m_device, &memory_allocate_info, nullptr, &memory ) == VK_SUCCESS )
				{
					return S_OK;
				}
			}
		}
		return E_FAIL;
	}

	ALResult CreateBuffer( VkBuffer& buffer, VkDeviceMemory& memory, size_t size, VkBufferUsageFlags usage, VkMemoryPropertyFlagBits memoryProperty, Tr2PrimaryRenderContextAL& renderContext )
	{
		buffer = VK_NULL_HANDLE;
		memory = VK_NULL_HANDLE;

		VkBufferCreateInfo createInfo = {
			VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			nullptr,
			0,
			size,
			usage,
			VK_SHARING_MODE_EXCLUSIVE,
			0,
			nullptr
		};

		CR_RETURN_HR( Vk2Al( vkCreateBuffer( renderContext.m_device, &createInfo, nullptr, &buffer ) ) );

		VkMemoryRequirements memoryRequirements;
		vkGetBufferMemoryRequirements( renderContext.m_device, buffer, &memoryRequirements );

		// A buffer whose address will be taken must live in memory allocated with
		// DEVICE_ADDRESS (VUID-vkBindBufferMemory-bufferDeviceAddress-03339). Only buffers on
		// a device that supports ray tracing ask for that usage (Tr2BufferAL::Create under the
		// cap, and the Tr2Rt*ALVulkan classes), so this is the one place the flag is decided.
		const VkMemoryAllocateFlags allocateFlags = ( usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT ) ? VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT : 0;
		ALResult hr = S_OK;
		CR( hr = AllocateMemory( memory, memoryRequirements, memoryProperty, renderContext, allocateFlags ) );
		if( SUCCEEDED( hr ) )
		{
			hr = Vk2Al( vkBindBufferMemory( renderContext.m_device, buffer, memory, 0 ) );
		}
		if( FAILED( hr ) )
		{
			// Never used by the GPU, so released at once; the caller gets null handles back
			// rather than a buffer it would have to know to destroy.
			vkDestroyBuffer( renderContext.m_device, buffer, nullptr );
			vkFreeMemory( renderContext.m_device, memory, nullptr );
			buffer = VK_NULL_HANDLE;
			memory = VK_NULL_HANDLE;
		}
		return hr;
	}

	ALResult CreatePooledBufferVulkan( VkBuffer& buffer, MemoryRangeVulkan& range, VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags memoryProperty, MemoryUsageVulkan memoryUsage, Tr2PrimaryRenderContextAL& renderContext )
	{
		buffer = VK_NULL_HANDLE;
		range = MemoryRangeVulkan();

		VkBufferCreateInfo createInfo = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
		createInfo.size = size;
		createInfo.usage = usage;
		createInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		CR_RETURN_HR( Vk2Al( vkCreateBuffer( renderContext.m_device, &createInfo, nullptr, &buffer ) ) );

		VkMemoryRequirements memoryRequirements;
		vkGetBufferMemoryRequirements( renderContext.m_device, buffer, &memoryRequirements );

		// The same DEVICE_ADDRESS rule as CreateBuffer; the pools keep such memory apart.
		const VkMemoryAllocateFlags allocateFlags = ( usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT ) ? VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT : 0;
		TrinityALImpl::Tr2MemoryBlocksVulkan& blocks = renderContext.GetMemoryBlocksVulkan();
		ALResult hr = blocks.Allocate( renderContext, memoryRequirements, memoryProperty, allocateFlags, memoryUsage, range );
		if( SUCCEEDED( hr ) )
		{
			hr = Vk2Al( vkBindBufferMemory( renderContext.m_device, buffer, range.memory, range.offset ) );
		}
		if( FAILED( hr ) )
		{
			// Never used by the GPU, so released at once.
			vkDestroyBuffer( renderContext.m_device, buffer, nullptr );
			blocks.Free( renderContext.m_device, range );
			buffer = VK_NULL_HANDLE;
			range = MemoryRangeVulkan();
		}
		return hr;
	}

	bool DrawLogEnabledVulkan()
	{
		static const bool enabled = []{
			const char* value = getenv( "TRINITY_DRAW_LOG" );
			return value && value[0] == '1';
		}();
		return enabled;
	}

	uint32_t BindingStatsWindowVulkan()
	{
		static const uint32_t frames = []{
			const char* value = getenv( "TRINITY_BINDING_STATS" );
			const long parsed = value ? strtol( value, nullptr, 10 ) : 0;
			return parsed > 0 ? uint32_t( parsed ) : uint32_t( 0 );
		}();
		return frames;
	}

	uint64_t HashBytesVulkan( const void* data, size_t size )
	{
		return uint64_t( std::hash<std::string_view>()( std::string_view( static_cast<const char*>( data ), size ) ) );
	}

	uint64_t NewObjectIdVulkan()
	{
		static std::atomic<uint64_t> s_lastId( 0 );
		return ++s_lastId;
	}

	namespace
	{
		struct PendingProbe
		{
			VkBuffer buffer = VK_NULL_HANDLE;
			VkDeviceMemory memory = VK_NULL_HANDLE;
			uint64_t frame = 0;
			std::string name;
		};
		PendingProbe g_probe;
		uint32_t g_dispatches = 0;
	}

	void RecordProbeVulkan( Tr2PrimaryRenderContextAL& owner, VkCommandBuffer commandBuffer, VkImage image, VkImageAspectFlags aspect, uint32_t width, uint32_t height, const char* name )
	{
		if( g_probe.buffer != VK_NULL_HANDLE || width < 32 || height < 32 )
		{
			return;
		}
		const VkDeviceSize probeBytes = 32 * 32 * 4;
		VkBuffer buffer = VK_NULL_HANDLE;
		VkDeviceMemory memory = VK_NULL_HANDLE;
		if( FAILED( CreateBuffer( buffer, memory, probeBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
				VkMemoryPropertyFlagBits( VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT ), owner ) ) )
		{
			return;
		}
		VkBufferImageCopy region = {};
		region.imageSubresource = { aspect, 0, 0, 1 };
		region.imageOffset = { int32_t( width / 2 - 16 ), int32_t( height / 2 - 16 ), 0 };
		region.imageExtent = { 32, 32, 1 };
		vkCmdCopyImageToBuffer( commandBuffer, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region );
		g_probe.buffer = buffer;
		g_probe.memory = memory;
		g_probe.frame = owner.GetRecordingFrameNumber();
		g_probe.name = name ? name : "";
	}

	void ReadPendingProbeVulkan( Tr2PrimaryRenderContextAL& owner )
	{
		if( g_probe.buffer == VK_NULL_HANDLE || owner.GetRenderedFrameNumber() < g_probe.frame )
		{
			return;
		}
		void* mapped = nullptr;
		if( vkMapMemory( owner.m_device, g_probe.memory, 0, VK_WHOLE_SIZE, 0, &mapped ) == VK_SUCCESS )
		{
			const uint32_t* words = static_cast<const uint32_t*>( mapped );
			// Opaque black in an 8-bit target is 0xff000000, which is not zero; count it apart,
			// or a black 8-bit image reads as "1024/1024 non-zero" and proves nothing.
			uint32_t nonzero = 0, opaqueBlack = 0, minWord = 0xffffffffu, maxWord = 0;
			for( uint32_t i = 0; i < 1024; ++i )
			{
				if( words[i] ) ++nonzero;
				if( words[i] == 0xff000000u ) ++opaqueBlack;
				minWord = std::min( minWord, words[i] );
				maxWord = std::max( maxWord, words[i] );
			}
			CCP_LOG( "probe: %s centre 32x32 (frame %llu) -> %u/1024 words non-zero, %u opaque-black (min %08x max %08x, first %08x)",
					 g_probe.name.c_str(), (unsigned long long)g_probe.frame, nonzero, opaqueBlack, minWord, maxWord, words[0] );
			vkUnmapMemory( owner.m_device, g_probe.memory );
		}
		owner.DestroyLaterVulkan( g_probe.buffer, &vkDestroyBuffer );
		owner.DestroyLaterVulkan( g_probe.memory, &vkFreeMemory );
		g_probe = PendingProbe();
	}

	void CountDispatchVulkan() { ++g_dispatches; }
	uint32_t TakeDispatchCountVulkan() { const uint32_t n = g_dispatches; g_dispatches = 0; return n; }

	static uint32_t g_syncMaps = 0;
	static uint64_t g_syncMapBytes = 0;
	static uint32_t g_syncMapPassBreaks = 0;
	void NoteSyncMapVulkan( uint64_t bytes, bool brokePass )
	{
		++g_syncMaps;
		g_syncMapBytes += bytes;
		if( brokePass ) ++g_syncMapPassBreaks;
	}
	void TakeSyncMapStatsVulkan( uint32_t& maps, uint64_t& bytes, uint32_t& passBreaks )
	{
		maps = g_syncMaps; bytes = g_syncMapBytes; passBreaks = g_syncMapPassBreaks;
		g_syncMaps = 0; g_syncMapBytes = 0; g_syncMapPassBreaks = 0;
	}

	const char* LayoutNameVulkan( VkImageLayout layout )
	{
		switch( layout )
		{
		case VK_IMAGE_LAYOUT_UNDEFINED:                        return "UNDEFINED";
		case VK_IMAGE_LAYOUT_GENERAL:                          return "GENERAL";
		case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:         return "COLOR_ATTACHMENT";
		case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL: return "DEPTH_ATTACHMENT";
		case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:  return "DEPTH_READ_ONLY";
		case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:         return "SHADER_READ_ONLY";
		case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:             return "TRANSFER_SRC";
		case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:             return "TRANSFER_DST";
		case VK_IMAGE_LAYOUT_PREINITIALIZED:                   return "PREINITIALIZED";
		case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:                  return "PRESENT_SRC";
		default:                                               return "other";
		}
	}

	void GetLayoutStageAccessVulkan( VkImageLayout layout, VkPipelineStageFlags2& stage, VkAccessFlags2& access )
	{
		switch( layout )
		{
		case VK_IMAGE_LAYOUT_UNDEFINED:
		case VK_IMAGE_LAYOUT_PREINITIALIZED:
			stage = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
			access = 0;
			break;
		case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
			stage = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
			access = VK_ACCESS_2_TRANSFER_WRITE_BIT;
			break;
		case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
			stage = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
			access = VK_ACCESS_2_TRANSFER_READ_BIT;
			break;
		case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
			// Not FRAGMENT_SHADER alone: a vertex shader can sample too, and the compute
			// path binds the same descriptor sets.
			stage = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
			access = VK_ACCESS_2_SHADER_READ_BIT;
			break;
		case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
			stage = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
			access = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
			break;
		case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
			stage = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
			access = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
			break;
		case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
			// Its own row, not DEPTH_STENCIL_ATTACHMENT's: this layout exists so a depth
			// buffer can be tested against and sampled at once, so the readers are the
			// fragment tests AND the shaders -- and there is no write access in a
			// read-only layout to declare.
			stage = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT
				| VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
			access = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_SHADER_READ_BIT;
			break;
		case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:
			// Nothing of ours reads it after this; the presentation engine's access is
			// synchronised by the semaphore, not by the barrier.
			stage = VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT;
			access = 0;
			break;
		case VK_IMAGE_LAYOUT_GENERAL:
		default:
			// MEMORY_READ/WRITE, not SHADER_READ/WRITE: GENERAL is also the layout the
			// UAV clears and the mip-generation blits run in, and a shader-only access
			// mask leaves every transfer command around such a transition unordered --
			// seven of the twelve WRITE_AFTER_WRITE hazards in the section 28 inventory
			// were vkCmdBlitImage racing the transition whose mask said "shaders only".
			stage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
			access = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
			break;
		}
	}

	VkFormat GetImageFormatVulkan( Tr2RenderContextEnum::PixelFormat format, VkPhysicalDevice physicalDevice )
	{
		const VkFormat vkFormat = GetVulkanFormat( format );
		if( vkFormat != VK_FORMAT_D24_UNORM_S8_UINT )
		{
			return vkFormat;
		}
		VkFormatProperties properties = {};
		vkGetPhysicalDeviceFormatProperties( physicalDevice, vkFormat, &properties );
		return ( properties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT )
			? vkFormat
			: VK_FORMAT_D32_SFLOAT_S8_UINT;
	}

	VkImageAspectFlags GetAspectMaskVulkan( VkFormat format )
	{
		switch( format )
		{
		case VK_FORMAT_D16_UNORM:
		case VK_FORMAT_X8_D24_UNORM_PACK32:
		case VK_FORMAT_D32_SFLOAT:
			return VK_IMAGE_ASPECT_DEPTH_BIT;
		case VK_FORMAT_D16_UNORM_S8_UINT:
		case VK_FORMAT_D24_UNORM_S8_UINT:
		case VK_FORMAT_D32_SFLOAT_S8_UINT:
			return VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
		case VK_FORMAT_S8_UINT:
			return VK_IMAGE_ASPECT_STENCIL_BIT;
		default:
			return VK_IMAGE_ASPECT_COLOR_BIT;
		}
	}

	VkExtent3D GetCopyTexelExtentVulkan( const Tr2BitmapDimensions& desc, uint32_t level )
	{
		// GetMipWidth's own out-of-range convention, so a caller looping on GetMipCount rather
		// than GetTrueMipCount still gets a zero it can test rather than a whole block.
		if( level >= desc.GetTrueMipCount() )
		{
			return { 0, 0, 0 };
		}

		// `>> level` with a floor of 1, which is the mip chain's definition and exactly what
		// GetMipWidth already does for an uncompressed format -- so this is the same number
		// there, and only the compressed case changes. Deliberately NOT routed through
		// GetMipWidth with a divide-back-down: the block-rounding loses the information, and
		// `min( GetMipWidth( level ), width >> level )` would be the same expression wearing
		// a disguise.
		return {
			std::max( desc.GetWidth() >> level, 1u ),
			std::max( desc.GetHeight() >> level, 1u ),
			desc.GetMipDepth( level )
		};
	}

	ALResult CreateImage( VkImage& image, VkDeviceMemory& memory, const Tr2BitmapDimensions& desc, const Tr2MsaaDesc& msaa, VkImageUsageFlags usage, VkImageCreateFlags flags, VkMemoryPropertyFlagBits memoryProperty, Tr2PrimaryRenderContextAL& renderContext )
	{
		image = VK_NULL_HANDLE;
		memory = VK_NULL_HANDLE;

		VkImageType imageType;
		if( desc.GetType() == Tr2RenderContextEnum::TEX_TYPE_3D )
		{
			imageType = VK_IMAGE_TYPE_3D;
		}
		else
		{
			imageType = VK_IMAGE_TYPE_2D;
		}

		VkImageCreateInfo createInfo = {
			VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
			nullptr,
			flags,
			imageType,
			GetImageFormatVulkan( desc.GetFormat(), renderContext.m_physicalDevice ),
			{ desc.GetWidth(), desc.GetHeight(), desc.GetDepth() },
			desc.GetTrueMipCount(),
			desc.GetArraySize(),
			VkSampleCountFlagBits( msaa.samples ),
			VK_IMAGE_TILING_OPTIMAL,
			usage,
			VK_SHARING_MODE_EXCLUSIVE,
			0,
			nullptr,
			VK_IMAGE_LAYOUT_UNDEFINED
		};

		CR_RETURN_HR( Vk2Al( vkCreateImage( renderContext.m_device, &createInfo, nullptr, &image ) ) );

		VkMemoryRequirements memoryRequirements;
		vkGetImageMemoryRequirements( renderContext.m_device, image, &memoryRequirements );

		CR_RETURN_HR( AllocateMemory( memory, memoryRequirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, renderContext ) );
		CR_RETURN_HR( vkBindImageMemory( renderContext.m_device, image, memory, 0 ) );
		return S_OK;
	}

}
#endif