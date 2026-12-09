// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "Tr2MemoryBlocksVulkan.h"
#include "Tr2PrimaryRenderContextVulkan.h"
#include "UtilitiesVulkan.h"
#include "VkResult.h"
#include <algorithm>

bool g_subAllocationVulkan = true;

namespace TrinityALImpl
{
	struct MemoryBlockVulkan
	{
		VkDeviceMemory memory = VK_NULL_HANDLE;
		VmaVirtualBlock virtualBlock = VK_NULL_HANDLE;
		uint8_t* mapped = nullptr;
		VkDeviceSize size = 0;
		uint32_t poolKey = 0;
		uint32_t allocations = 0;
		// A block made for one request larger than BLOCK_SIZE; freed as soon as it is empty.
		bool oversized = false;
	};

	namespace
	{
		uint32_t PoolKey( uint32_t memoryType, VkMemoryAllocateFlags allocateFlags )
		{
			return memoryType * 2 + ( ( allocateFlags & VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT ) ? 1 : 0 );
		}

		ALResult AllocateDeviceMemory( VkDevice device, uint32_t memoryType, VkDeviceSize size, VkMemoryAllocateFlags allocateFlags, VkDeviceMemory& memory )
		{
			VkMemoryAllocateFlagsInfo flagsInfo = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO };
			flagsInfo.flags = allocateFlags;
			VkMemoryAllocateInfo info = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
			info.pNext = allocateFlags ? &flagsInfo : nullptr;
			info.allocationSize = size;
			info.memoryTypeIndex = memoryType;
			return Vk2Al( vkAllocateMemory( device, &info, nullptr, &memory ) );
		}
	}

	Tr2MemoryBlocksVulkan::Tr2MemoryBlocksVulkan()
		: m_generation( 1 )
	{
	}

	Tr2MemoryBlocksVulkan::~Tr2MemoryBlocksVulkan()
	{
		// The render context calls Destroy before its device goes; nothing is left to free here.
	}

	ALResult Tr2MemoryBlocksVulkan::Allocate(
		Tr2PrimaryRenderContextAL& renderContext,
		const VkMemoryRequirements& requirements,
		VkMemoryPropertyFlags memoryProperty,
		VkMemoryAllocateFlags allocateFlags,
		MemoryUsageVulkan usage,
		MemoryRangeVulkan& range )
	{
		range = MemoryRangeVulkan();
		VkPhysicalDeviceMemoryProperties memoryProperties;
		vkGetPhysicalDeviceMemoryProperties( renderContext.m_physicalDevice, &memoryProperties );

		std::lock_guard<std::mutex> lock( m_mutex );
		const bool subAllocate = g_subAllocationVulkan;
		// The same memory-type order AllocateMemory tries: the first type that fits and has the
		// memory wins.
		for( uint32_t type = 0; type < memoryProperties.memoryTypeCount; ++type )
		{
			const VkMemoryPropertyFlags flags = memoryProperties.memoryTypes[type].propertyFlags;
			if( !( requirements.memoryTypeBits & ( 1u << type ) ) || ( flags & memoryProperty ) != memoryProperty )
			{
				continue;
			}
			// A block is mapped whenever its type is host-visible: a device-local request on a
			// unified-memory GPU shares the pool of host-visible requests of the same type.
			const bool hostVisible = ( flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT ) != 0;
			// A block that cannot be had (a 16 MB allocation failing where a small one would not)
			// leaves the request to a dedicated allocation of its exact size.
			bool allocated = subAllocate && AllocateInPool( renderContext.m_device, type, hostVisible, allocateFlags, requirements, range );
			if( !allocated )
			{
				VkDeviceMemory memory = VK_NULL_HANDLE;
				if( SUCCEEDED( AllocateDeviceMemory( renderContext.m_device, type, requirements.size, allocateFlags, memory ) ) )
				{
					void* mapped = nullptr;
					if( hostVisible && vkMapMemory( renderContext.m_device, memory, 0, VK_WHOLE_SIZE, 0, &mapped ) != VK_SUCCESS )
					{
						vkFreeMemory( renderContext.m_device, memory, nullptr );
					}
					else
					{
						range.memory = memory;
						range.mapped = static_cast<uint8_t*>( mapped );
						allocated = true;
					}
				}
			}
			if( !allocated )
			{
				continue;
			}
			const MemoryStatsVulkan::Kind kind = range.block ? MemoryStatsVulkan::SUB_ALLOCATED : MemoryStatsVulkan::DEDICATED;
			range.size = requirements.size;
			range.generation = m_generation;
			range.usage = usage;
			++m_stats.allocations[kind][size_t( usage )];
			m_stats.bytes[kind][size_t( usage )] += requirements.size;
			return S_OK;
		}
		return E_FAIL;
	}

	bool Tr2MemoryBlocksVulkan::AllocateInPool( VkDevice device, uint32_t memoryType, bool hostVisible, VkMemoryAllocateFlags allocateFlags, const VkMemoryRequirements& requirements, MemoryRangeVulkan& range )
	{
		auto& pool = m_pools[PoolKey( memoryType, allocateFlags )];

		VmaVirtualAllocationCreateInfo request = {};
		request.size = requirements.size;
		request.alignment = requirements.alignment;

		auto take = [&]( MemoryBlockVulkan& block ) {
			VmaVirtualAllocation allocation = VK_NULL_HANDLE;
			VkDeviceSize offset = 0;
			if( vmaVirtualAllocate( block.virtualBlock, &request, &allocation, &offset ) != VK_SUCCESS )
			{
				return false;
			}
			++block.allocations;
			range.memory = block.memory;
			range.offset = offset;
			range.mapped = block.mapped ? block.mapped + offset : nullptr;
			range.block = &block;
			range.allocation = allocation;
			return true;
		};

		if( requirements.size <= BLOCK_SIZE )
		{
			for( auto& block : pool )
			{
				if( !block->oversized && take( *block ) )
				{
					return true;
				}
			}
		}

		auto block = std::make_unique<MemoryBlockVulkan>();
		block->oversized = requirements.size > BLOCK_SIZE;
		block->size = block->oversized ? requirements.size : BLOCK_SIZE;
		block->poolKey = PoolKey( memoryType, allocateFlags );
		if( FAILED( AllocateDeviceMemory( device, memoryType, block->size, allocateFlags, block->memory ) ) )
		{
			return false;
		}
		void* mapped = nullptr;
		if( hostVisible && vkMapMemory( device, block->memory, 0, VK_WHOLE_SIZE, 0, &mapped ) != VK_SUCCESS )
		{
			vkFreeMemory( device, block->memory, nullptr );
			return false;
		}
		block->mapped = static_cast<uint8_t*>( mapped );
		VmaVirtualBlockCreateInfo blockInfo = {};
		blockInfo.size = block->size;
		if( vmaCreateVirtualBlock( &blockInfo, &block->virtualBlock ) != VK_SUCCESS )
		{
			vkFreeMemory( device, block->memory, nullptr );
			return false;
		}
		if( !take( *block ) )
		{
			DestroyBlock( device, *block );
			return false;
		}
		++m_stats.blocks;
		m_stats.blockBytes += block->size;
		pool.push_back( std::move( block ) );
		return true;
	}

	void Tr2MemoryBlocksVulkan::DestroyBlock( VkDevice device, MemoryBlockVulkan& block )
	{
		vmaClearVirtualBlock( block.virtualBlock );
		vmaDestroyVirtualBlock( block.virtualBlock );
		// Freeing the memory also unmaps it.
		vkFreeMemory( device, block.memory, nullptr );
		block = MemoryBlockVulkan();
	}

	void Tr2MemoryBlocksVulkan::Free( VkDevice device, const MemoryRangeVulkan& range )
	{
		std::lock_guard<std::mutex> lock( m_mutex );
		if( !range.IsValid() || range.generation != m_generation || device == VK_NULL_HANDLE )
		{
			return;
		}
		const MemoryStatsVulkan::Kind kind = range.block ? MemoryStatsVulkan::SUB_ALLOCATED : MemoryStatsVulkan::DEDICATED;
		--m_stats.allocations[kind][size_t( range.usage )];
		m_stats.bytes[kind][size_t( range.usage )] -= range.size;

		if( !range.block )
		{
			vkFreeMemory( device, range.memory, nullptr );
			return;
		}

		MemoryBlockVulkan& block = *range.block;
		vmaVirtualFree( block.virtualBlock, range.allocation );
		if( --block.allocations > 0 )
		{
			return;
		}
		// One empty block per pool stays, so a buffer that is destroyed and created again every
		// frame does not allocate device memory every frame.
		auto& pool = m_pools[block.poolKey];
		const bool anotherEmpty = std::any_of( pool.begin(), pool.end(), [&]( const std::unique_ptr<MemoryBlockVulkan>& other ) {
			return other.get() != &block && !other->oversized && other->allocations == 0;
		} );
		if( !block.oversized && !anotherEmpty )
		{
			return;
		}
		--m_stats.blocks;
		m_stats.blockBytes -= block.size;
		DestroyBlock( device, block );
		pool.erase( std::remove_if( pool.begin(), pool.end(), [&]( const std::unique_ptr<MemoryBlockVulkan>& other ) {
			return other.get() == &block;
		} ), pool.end() );
	}

	void Tr2MemoryBlocksVulkan::Destroy( VkDevice device )
	{
		std::lock_guard<std::mutex> lock( m_mutex );
		for( auto& pool : m_pools )
		{
			for( auto& block : pool.second )
			{
				if( device != VK_NULL_HANDLE )
				{
					DestroyBlock( device, *block );
				}
			}
		}
		m_pools.clear();
		m_stats = MemoryStatsVulkan();
		++m_generation;
	}

	MemoryStatsVulkan Tr2MemoryBlocksVulkan::GetStats() const
	{
		std::lock_guard<std::mutex> lock( m_mutex );
		return m_stats;
	}
}

#endif
