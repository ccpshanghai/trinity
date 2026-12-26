// Copyright © 2026 CCP ehf.

// Device memory for the Vulkan AL's buffers, taken as ranges of a few large blocks instead of one
// vkAllocateMemory per buffer. Each buffer keeps its own VkBuffer, bound at its range's offset, so
// offsets inside a buffer stay 0-based. While frames are drawn, a range is freed only through
// Tr2PrimaryRenderContextAL::FreeMemoryRangeLaterVulkan, once the frames that may read it are done.

#pragma once

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "../ALResult.h"
#include "vk_mem_alloc.h"
#include <map>
#include <memory>
#include <mutex>
#include <vector>

class Tr2PrimaryRenderContextAL;

// True (default): buffers created from then on take their memory from shared blocks. False: each
// buffer gets a vkAllocateMemory of its own, kept for A/B runs. Read at every buffer creation, so
// a change applies to buffers created after it; existing buffers keep their memory. trinity
// exposes it as the setting vulkanSubAllocation.
extern bool g_subAllocationVulkan;

namespace TrinityALImpl
{
	// What a buffer's memory is for, as the memory statistics split it.
	enum class MemoryUsageVulkan
	{
		VERTEX,   // a Tr2BufferAL with vertex-buffer usage
		INDEX,    // a Tr2BufferAL with index-buffer usage and no vertex-buffer usage
		CONSTANT, // a block of the frames' shared constant memory (Tr2FrameConstantsVulkan)
		OTHER,    // any other Tr2BufferAL
		COUNT
	};

	struct MemoryBlockVulkan;

	// One buffer's memory: a range of a shared block, or a dedicated allocation of its own.
	struct MemoryRangeVulkan
	{
		// The VkDeviceMemory to bind at `offset`: the block's, or the dedicated allocation.
		VkDeviceMemory memory = VK_NULL_HANDLE;
		VkDeviceSize offset = 0;
		VkDeviceSize size = 0;
		// The host address of byte `offset`, valid until the range is freed; null for memory the
		// host cannot see. The memory is mapped for its whole life, so nothing unmaps a range.
		uint8_t* mapped = nullptr;
		// Null for a dedicated allocation.
		MemoryBlockVulkan* block = nullptr;
		VmaVirtualAllocation allocation = VK_NULL_HANDLE;
		// The Tr2MemoryBlocksVulkan::Destroy count the range was allocated under. A range of an
		// earlier device is never freed, because its memory went with that device.
		uint64_t generation = 0;
		MemoryUsageVulkan usage = MemoryUsageVulkan::OTHER;

		bool IsValid() const
		{
			return memory != VK_NULL_HANDLE;
		}
	};

	// Counts of the buffer memory Tr2MemoryBlocksVulkan has handed out and not freed. Images and
	// the render context's own buffers (upload chunks, scratch) are not counted.
	struct MemoryStatsVulkan
	{
		enum Kind
		{
			SUB_ALLOCATED, // ranges of shared blocks
			DEDICATED,     // allocations of their own (g_subAllocationVulkan off, or no block fitted)
			KIND_COUNT
		};
		uint64_t blocks = 0;
		uint64_t blockBytes = 0;
		uint64_t allocations[KIND_COUNT][size_t( MemoryUsageVulkan::COUNT )] = {};
		uint64_t bytes[KIND_COUNT][size_t( MemoryUsageVulkan::COUNT )] = {};
	};

	// The block pools of one device: one pool per memory type and device-address flag. Blocks are
	// BLOCK_SIZE bytes; a larger request gets a block of its own, freed with the request. Every
	// block of a host-visible memory type is mapped once, for its whole life. Thread safe.
	class Tr2MemoryBlocksVulkan
	{
	public:
		static const VkDeviceSize BLOCK_SIZE = VkDeviceSize( 16 ) << 20;

		Tr2MemoryBlocksVulkan();
		~Tr2MemoryBlocksVulkan();

		// Memory for a buffer with `requirements`, in a memory type with every flag of
		// `memoryProperty`. `allocateFlags` is VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT for a buffer
		// whose address is taken, 0 otherwise. Sub-allocated while g_subAllocationVulkan is on,
		// dedicated otherwise or when no block can be created. E_FAIL when no memory type has the
		// memory.
		ALResult Allocate(
			Tr2PrimaryRenderContextAL& renderContext,
			const VkMemoryRequirements& requirements,
			VkMemoryPropertyFlags memoryProperty,
			VkMemoryAllocateFlags allocateFlags,
			MemoryUsageVulkan usage,
			MemoryRangeVulkan& range );

		// Returns `range` to its block, or frees its dedicated memory, now. The GPU must be done with
		// it: callers go through FreeMemoryRangeLaterVulkan, or have waited for the device to be idle.
		// A block left empty is freed unless it is the only empty block of its pool. A range of an
		// earlier device is ignored.
		void Free( VkDevice device, const MemoryRangeVulkan& range );

		// Frees every block and its memory, at device teardown, after the pending frees have run.
		// Ranges still held by buffers become stale and their later frees are ignored.
		void Destroy( VkDevice device );

		MemoryStatsVulkan GetStats() const;

	private:
		Tr2MemoryBlocksVulkan( const Tr2MemoryBlocksVulkan& ) = delete;
		Tr2MemoryBlocksVulkan& operator=( const Tr2MemoryBlocksVulkan& ) = delete;

		bool AllocateInPool( VkDevice device, uint32_t memoryType, bool hostVisible, VkMemoryAllocateFlags allocateFlags, const VkMemoryRequirements& requirements, MemoryRangeVulkan& range );
		void DestroyBlock( VkDevice device, MemoryBlockVulkan& block );

		mutable std::mutex m_mutex;
		// Keyed by memory type index * 2 + (1 for device-address memory).
		std::map<uint32_t, std::vector<std::unique_ptr<MemoryBlockVulkan>>> m_pools;
		uint64_t m_generation;
		MemoryStatsVulkan m_stats;
	};
}

#endif
