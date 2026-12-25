// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "Tr2FrameConstantsVulkan.h"
#include "Tr2ConstantBufferALVulkan.h"
#include "Tr2PrimaryRenderContextVulkan.h"
#include "Tr2RtUtilitiesVulkan.h"
#include "UtilitiesVulkan.h"
#include "../ALLog.h"

#include <atomic>
#include <cstring>

CCP_STATS_DECLARE( constantUploads, "Trinity/AL/constantUploads", true, CST_COUNTER_LOW, "Constant buffers copied into the frame's constant memory per frame." );
CCP_STATS_DECLARE( constantUploadBytes, "Trinity/AL/constantUploadBytes", true, CST_COUNTER_LOW, "Bytes of constant buffers copied into the frame's constant memory per frame." );

namespace
{
	std::atomic<uint64_t> s_lastSerial( 0 );
}

namespace TrinityALImpl
{
	ALResult Tr2FrameConstantsVulkan::Commit( const Tr2ConstantBufferAL& buffer, ConstantPlacementVulkan& placement, Tr2PrimaryRenderContextAL& ctx )
	{
		ctx.AssertRenderThreadVulkan( "Tr2FrameConstantsVulkan::Commit" );

		placement = ConstantPlacementVulkan();
		if( !buffer.IsValid() || !ctx.IsRecordingFrameVulkan() )
		{
			return E_INVALIDCALL;
		}

		Tr2ConstantBufferAL::UploadToken& token = buffer.m_token;
		if( token.serial != m_serial || token.version != buffer.m_version )
		{
			ConstantPlacementVulkan fresh;
			uint8_t* mapped = nullptr;
			FORWARD_HR( Allocate( buffer.m_size, fresh, mapped, ctx ) );
			// No flush: the blocks are HOST_COHERENT, and the queue submission makes host writes
			// visible to the commands it submits.
			memcpy( mapped, buffer.m_data.get(), buffer.m_size );
			token.serial = m_serial;
			token.version = buffer.m_version;
			token.placement = fresh;

			++m_copyCount;
			m_copiedBytes += buffer.m_size;
			CCP_STATS_INC( constantUploads );
			CCP_STATS_ADD( constantUploadBytes, buffer.m_size );
		}
		placement = token.placement;
		return S_OK;
	}

	ALResult Tr2FrameConstantsVulkan::Allocate( VkDeviceSize size, ConstantPlacementVulkan& placement, uint8_t*& mapped, Tr2PrimaryRenderContextAL& ctx )
	{
		if( size > BLOCK_SIZE )
		{
			return E_INVALIDARG;
		}
		VkDeviceSize offset = AlignUpVulkan( m_used, ctx.GetUniformBufferOffsetAlignmentVulkan() );
		if( GetFrameBlockCount() == 0 || offset + size > BLOCK_SIZE )
		{
			FORWARD_HR( AddFrameBlock( ctx ) );
			offset = 0;
		}
		const Block& block = m_blocks[m_slotBlocks[m_recordingSlot].back()];
		placement.buffer = block.buffer;
		placement.offset = offset;
		mapped = block.range.mapped + offset;
		m_used = offset + size;
		return S_OK;
	}

	ALResult Tr2FrameConstantsVulkan::AddFrameBlock( Tr2PrimaryRenderContextAL& ctx )
	{
		size_t index = m_blocks.size();
		if( !m_freeBlocks.empty() )
		{
			index = m_freeBlocks.back();
			m_freeBlocks.pop_back();
			// A block is freed only after the fence wait of the slot that held it.
			CCP_ASSERT( m_blocks[index].lastFrame <= m_renderedFrame );
		}
		else
		{
			Block block;
			// TRANSFER_SRC: contents can be copied out, so TriDevice.ProbeBufferRing can check on
			// the GPU what a command recorded after a commit reads.
			const ALResult created = CreatePooledBufferVulkan( block.buffer, block.range, BLOCK_SIZE, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
				VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, MemoryUsageVulkan::CONSTANT, ctx );
			if( FAILED( created ) )
			{
				if( !m_loggedBlockFailure )
				{
					m_loggedBlockFailure = true;
					CCP_AL_LOGERR( "vulkan: no memory for another block of constants (0x%08x, %u blocks so far); draws and dispatches that need it fail. Logged once per device.", unsigned( HRESULT( created ) ), unsigned( m_blocks.size() ) );
				}
				return created;
			}
			m_blocks.push_back( block );
		}
		m_blocks[index].lastFrame = m_recordingFrame;
		m_slotBlocks[m_recordingSlot].push_back( index );
		return S_OK;
	}

	uint32_t Tr2FrameConstantsVulkan::GetFrameBlockCount() const
	{
		return m_recordingSlot < m_slotBlocks.size() ? uint32_t( m_slotBlocks[m_recordingSlot].size() ) : 0;
	}

	std::vector<Tr2FrameConstantsVulkan::BlockInfo> Tr2FrameConstantsVulkan::GetBlocks() const
	{
		std::vector<BlockInfo> blocks;
		blocks.reserve( m_blocks.size() );
		for( const Block& block : m_blocks )
		{
			blocks.push_back( { block.buffer, block.lastFrame, false } );
		}
		if( m_recordingSlot < m_slotBlocks.size() )
		{
			for( size_t index : m_slotBlocks[m_recordingSlot] )
			{
				blocks[index].inFrame = true;
			}
		}
		return blocks;
	}

	void Tr2FrameConstantsVulkan::BeginFrame( uint32_t frameSlot, uint64_t recordingFrame, uint64_t renderedFrame )
	{
		if( m_slotBlocks.size() <= frameSlot )
		{
			m_slotBlocks.resize( size_t( frameSlot ) + 1 );
		}
		std::vector<size_t>& held = m_slotBlocks[frameSlot];
		m_freeBlocks.insert( m_freeBlocks.end(), held.begin(), held.end() );
		held.clear();

		m_recordingSlot = frameSlot;
		m_used = 0;
		m_recordingFrame = recordingFrame;
		m_renderedFrame = renderedFrame;
		m_serial = ++s_lastSerial;
	}

	void Tr2FrameConstantsVulkan::Destroy( VkDevice device, Tr2MemoryBlocksVulkan& memoryBlocks )
	{
		for( const Block& block : m_blocks )
		{
			vkDestroyBuffer( device, block.buffer, nullptr );
			memoryBlocks.Free( device, block.range );
		}
		m_blocks.clear();
		m_freeBlocks.clear();
		m_slotBlocks.clear();
		m_recordingSlot = 0;
		m_used = 0;
		m_recordingFrame = 0;
		m_renderedFrame = 0;
		m_serial = 0;
		m_copyCount = 0;
		m_copiedBytes = 0;
		m_loggedBlockFailure = false;
	}
}

#endif
