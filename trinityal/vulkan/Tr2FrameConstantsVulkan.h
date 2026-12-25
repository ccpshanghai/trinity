// Copyright © 2026 CCP ehf.

#pragma once

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "../ALResult.h"
#include "Tr2MemoryBlocksVulkan.h"
#include <cstddef>
#include <cstdint>
#include <vector>

class Tr2PrimaryRenderContextAL;

namespace TrinityALImpl
{
	class Tr2ConstantBufferAL;

	// Where the recording frame keeps a constant buffer's contents. `buffer` is null when there
	// are none.
	struct ConstantPlacementVulkan
	{
		VkBuffer buffer = VK_NULL_HANDLE;
		VkDeviceSize offset = 0;
	};

	// The memory the GPU reads constant buffers from. A Tr2ConstantBufferAL is CPU memory; a draw,
	// dispatch or ray trace that uses one commits it, which copies its contents into the blocks of
	// the frame being recorded. What a command was recorded with therefore never changes, whatever
	// is written to the buffer afterwards.
	//
	// Every frame in flight holds blocks of its own. They go back to a shared free list once the
	// GPU has finished the frame, and are destroyed only with the device.
	//
	// Render thread only. The primary render context owns the one instance.
	class Tr2FrameConstantsVulkan
	{
	public:
		// The size of every block. No constant buffer is larger (the AL refuses more than 64 KB).
		static constexpr VkDeviceSize BLOCK_SIZE = VkDeviceSize( 1 ) << 20;

		// One block, for tests and diagnostics.
		struct BlockInfo
		{
			VkBuffer buffer;
			uint64_t lastFrame; // the recording frame that last took it
			bool inFrame;       // held by the frame being recorded
		};

		Tr2FrameConstantsVulkan() = default;

		// Makes `buffer`'s contents readable by the commands recorded next, and says where they are.
		// They are copied only when the buffer was locked or created since its last commit of this
		// frame. The placement holds until the next frame begins, across a FlushAndSyncVulkan too.
		// E_INVALIDCALL for a buffer that is not valid and while no frame is recording. On any failure
		// `placement` is empty.
		ALResult Commit( const Tr2ConstantBufferAL& buffer, ConstantPlacementVulkan& placement, Tr2PrimaryRenderContextAL& ctx );

		// The copies made and the bytes they copied since the device was created.
		uint64_t GetCopyCount() const
		{
			return m_copyCount;
		}
		uint64_t GetCopiedBytes() const
		{
			return m_copiedBytes;
		}

		// How many blocks the frame being recorded holds.
		uint32_t GetFrameBlockCount() const;
		// Every block of the device.
		std::vector<BlockInfo> GetBlocks() const;

		// Starts frame `recordingFrame` in frame slot `frameSlot`: takes back the blocks the slot
		// held and makes every earlier placement stale. The GPU must be done with the slot's last
		// frame. `renderedFrame` is the newest frame known to be finished on the GPU.
		void BeginFrame( uint32_t frameSlot, uint64_t recordingFrame, uint64_t renderedFrame );

		// Destroys every block. The device must be idle, and `memoryBlocks`, which the blocks'
		// memory came from, must not be destroyed yet.
		void Destroy( VkDevice device, Tr2MemoryBlocksVulkan& memoryBlocks );

	private:
		Tr2FrameConstantsVulkan( const Tr2FrameConstantsVulkan& ) = delete;
		Tr2FrameConstantsVulkan& operator=( const Tr2FrameConstantsVulkan& ) = delete;

		struct Block
		{
			VkBuffer buffer = VK_NULL_HANDLE;
			MemoryRangeVulkan range; // mapped for the block's whole life
			uint64_t lastFrame = 0;
		};

		// `size` bytes of the recording frame's blocks, at an offset a uniform buffer may have.
		ALResult Allocate( VkDeviceSize size, ConstantPlacementVulkan& placement, uint8_t*& mapped, Tr2PrimaryRenderContextAL& ctx );
		// Gives the recording frame one more block, a free one or a new one.
		ALResult AddFrameBlock( Tr2PrimaryRenderContextAL& ctx );

		std::vector<Block> m_blocks;
		// Indices into m_blocks: the blocks no frame holds, and those each frame slot holds in the
		// order it took them. A frame allocates from the last one.
		std::vector<size_t> m_freeBlocks;
		std::vector<std::vector<size_t>> m_slotBlocks;
		size_t m_recordingSlot = 0;
		// Bytes used of the recording frame's last block.
		VkDeviceSize m_used = 0;

		uint64_t m_recordingFrame = 0;
		uint64_t m_renderedFrame = 0;
		// Names the recording frame in the buffers' upload tokens. Unlike a frame number it never
		// repeats in the process: frame numbers restart with every device, and a constant buffer
		// outlives the device it was created on. 0 before the first frame.
		uint64_t m_serial = 0;

		uint64_t m_copyCount = 0;
		uint64_t m_copiedBytes = 0;
		bool m_loggedBlockFailure = false;
	};
}

#endif
