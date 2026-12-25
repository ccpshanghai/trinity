// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if ( TRINITY_PLATFORM == TRINITY_VULKAN )

#include "TriDevice.h"

#include "RenderJob/Tr2RenderJobs.h"
#include "../trinityal/vulkan/Tr2BufferALVulkan.h"
#include "../trinityal/vulkan/Tr2ConstantBufferALVulkan.h"

using namespace Tr2RenderContextEnum;

CCP_STATS_DECLARED_ELSEWHERE( presentTime );

extern bool g_upscalingRequestChecks;
extern bool g_upscalerSwitchResetVulkan;


// This is the frame pump, and despite living in a per-platform translation unit there is
// nothing Vulkan-specific in it -- every call below is declared unconditionally in
// TriDevice.h, and Present() dispatches into the AL. It is modelled on TriDeviceMetal.cpp
// rather than TriDevice12.cpp: dx12's version carries DXGI device-lost and fullscreen
// handling that has no analogue here, while metal is the other modern explicit backend
// and its MarkFrameEvent calls line up with what the Vulkan AL already implements.
void TriDevice::HandleRenderTick( Be::Time realTime, Be::Time simTime )
{
	USE_MAIN_THREAD_RENDER_CONTEXT();

	if( !renderContext.IsValid() )
	{
		return;
	}

	if( ShouldSkipFrame() )
	{
		Throttle();
		return;
	}

	// A request the render context already runs needs no build; rebuilding it would only replace
	// the technique and drop every context's history.
	if( m_upscalingChanged && g_upscalingRequestChecks && m_upscalingRequest == GetAppliedUpscaling() )
	{
		m_upscalingChanged = false;
	}

	if( m_upscalingChanged )
	{
		const UpscalingState applied = GetAppliedUpscaling();
		// The frame being recorded may still bind the old technique's images, inside an open
		// render pass, and the build destroys them. Ending that command buffer afterwards is
		// VUID-vkEndCommandBuffer-commandBuffer-00059 and crashes some drivers in Present.
		// Submitting and waiting for it first leaves the build nothing in use; the frame goes on
		// in the buffer the flush re-began.
		if( renderContext.IsRecordingFrameVulkan() )
		{
			CR_RETURN( renderContext.FlushAndSyncVulkan() );
		}
		CreateUpscalingTechnique( mAdapter );
		// A refused build leaves what ran before, and resetting for it would repeat at every
		// request of the same technique.
		if( g_upscalingRequestChecks && GetAppliedUpscaling() == applied )
		{
			CCP_LOGNOTICE( "Upscaler unchanged (%s); no device reset", Tr2UpscalingAL::GetTechniqueName( applied.technique ) );
		}
		else if( g_upscalingRequestChecks && !g_upscalerSwitchResetVulkan )
		{
			// No device reset: the technique is the render context's, and nothing else the reset
			// rebuilds depends on it. Render drivers find their contexts gone and create new ones
			// at the new render size this frame (EveSpaceSceneRenderDriver::SetupUpscaling), and
			// the output size is the same. The reset rebuilt the swap chain for nothing: the frame
			// being recorded was dropped, the new swap chain presented an empty image first (a black
			// frame on the S24, then one without the scene) and Android's swap chain setup probed
			// formats gralloc refuses (format 59, R10G10B10A10).
			CCP_LOGNOTICE( "Upscaler changed to %s; no device reset", Tr2UpscalingAL::GetTechniqueName( GetAppliedUpscaling().technique ) );
		}
		else
		{
			CCP_LOGNOTICE( "Resetting device - Upscaler changed" );
			ResetDevice();
			return;
		}
	}

	if( mDeviceLost )
	{
		return;
	}

	renderContext.MarkFrameEvent( Tr2RenderContextEnum::FRAME_EVENT_UPDATE_STARTED );

	if( m_renderJobs )
	{
		m_renderJobs->RunUpdate( realTime, simTime );
	}
	renderContext.MarkFrameEvent( Tr2RenderContextEnum::FRAME_EVENT_UPDATE_FINISHED );

	m_postUpdateCallbacks->Update();

	{
		renderContext.MarkFrameEvent( Tr2RenderContextEnum::FRAME_EVENT_PRESENT_STARTED );
		TRINITY_STATS_SCOPED_TIME( presentTime );
		CR_RETURN( renderContext.Present() );
		renderContext.MarkFrameEvent( Tr2RenderContextEnum::FRAME_EVENT_PRESENT_FINISHED );
	}

	// A minimised Win32 window has a zero-sized surface, so no swapchain exists and Present
	// began no frame (IsPresentationSuspendedVulkan). Rendering now would record into the
	// previous, already submitted command buffer against a back buffer that is gone, and
	// every TriStepClear logged "Clear failed" once per frame. Skip the rendering, as
	// ShouldSkipFrame does; the update above (render jobs' update, post-update callbacks)
	// has run, and so has everything else in the device's tick. Present tries again next
	// frame and the first frame after the restore renders as usual.
	if( renderContext.IsPresentationSuspendedVulkan() )
	{
		return;
	}

	renderContext.MarkFrameEvent( Tr2RenderContextEnum::FRAME_EVENT_RENDERING_STARTED );
	if( !Render() )
	{
		CCP_LOGERR( "Failed to render a frame" );
	}
	renderContext.MarkFrameEvent( Tr2RenderContextEnum::FRAME_EVENT_RENDERING_FINISHED );
}

// -- Smaller helpers to enable big methods like TriDevice::Render to be mostly API neutral.

// Do we have a valid device pointer? Lower level question than "do we have a valid renderContext",
// so first question may be true while second one is still false.
bool TriDevice::DeviceExists()
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	return renderContext.IsValid();
}

// --------------------------------------------------------------------------------------
// Description:
//   A chance for device to respond to application window being activated/deactivated.
//   Not implemented for DX9 - we are happy with how windows behaves in DX9.
// Arguments:
//   activated - true if application was activated; false otherwise
// --------------------------------------------------------------------------------------
void TriDevice::ApplicationActivated( ApplicationActivation )
{
}


namespace
{
	typedef Tr2PrimaryRenderContextAL RingContext;

	struct RingCounterKey
	{
		const char* name;
		RingContext::BufferRingKindVulkan kind;
		RingContext::BufferRingEventVulkan event;
	};

	const RingCounterKey RING_COUNTER_KEYS[] = {
		{ "vertexWaits", RingContext::BUFFER_RING_VERTEX, RingContext::BUFFER_RING_WAIT },
		{ "vertexSpills", RingContext::BUFFER_RING_VERTEX, RingContext::BUFFER_RING_SPILL },
		{ "vertexOverwrites", RingContext::BUFFER_RING_VERTEX, RingContext::BUFFER_RING_OVERWRITE },
	};

	// Constant buffers have no ring to wait for, spill or overwrite. The keys stay, always 0,
	// because tools outside the engine read them.
	const char* const CONSTANT_COUNTER_KEYS[] = { "constantWaits", "constantSpills", "constantOverwrites" };

	// One lock's record: a stamp, its complement, the ring kind and the lock's index, so a copy
	// that read another lock's contents or uninitialised memory cannot match by accident.
	struct ProbeRecord
	{
		uint32_t stamp;
		uint32_t check;
		uint32_t kind;
		uint32_t index;
	};
	static_assert( sizeof( ProbeRecord ) == 16, "one record per 16-byte vertex" );
}

struct TriDeviceBufferRingProbe
{
	Tr2ConstantBufferAL constant;
	Tr2BufferAL vertex;

	// One readback per ProbeBufferRing call: what each lock wrote, and the buffer its copies
	// land in, record i at byte i * sizeof( ProbeRecord ).
	struct Readback
	{
		Tr2BufferAL buffer;
		std::vector<ProbeRecord> expected;
	};
	std::vector<Readback> readbacks;
	uint32_t nextStamp = 1;
};

std::map<std::string, uint64_t> TriDevice::GetBufferRingOverflows()
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	std::map<std::string, uint64_t> counts;
	for( const char* key : CONSTANT_COUNTER_KEYS )
	{
		counts[key] = 0;
	}
	for( const auto& key : RING_COUNTER_KEYS )
	{
		counts[key.name] = renderContext.GetBufferRingEventCountVulkan( key.kind, key.event );
	}
	return counts;
}

uint64_t TriDevice::GetBufferRingOverflowCount( const std::string& key )
{
	const auto counts = GetBufferRingOverflows();
	const auto found = counts.find( key );
	return found == counts.end() ? 0 : found->second;
}

void TriDevice::ResetBufferRingOverflows()
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	renderContext.ResetBufferRingEventCountsVulkan();
}

int32_t TriDevice::ProbeBufferRing( const std::string& kind, uint32_t locks )
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	const bool constant = kind == "constant";
	if( !constant && kind != "vertex" )
	{
		CCP_LOGERR( "ProbeBufferRing: kind is 'constant' or 'vertex', not '%s'", kind.c_str() );
		return -1;
	}
	if( locks == 0 || !renderContext.IsValid() || !renderContext.IsRecordingFrameVulkan() )
	{
		CCP_LOGERR( "ProbeBufferRing: needs at least one lock and a frame being recorded" );
		return -1;
	}
	if( !m_bufferRingProbe )
	{
		m_bufferRingProbe = std::make_shared<TriDeviceBufferRingProbe>();
	}
	TriDeviceBufferRingProbe& probe = *m_bufferRingProbe;
	if( constant && !probe.constant.IsValid() &&
		FAILED( probe.constant.Create( sizeof( ProbeRecord ), Tr2ConstantUsageAL::REUSABLE, nullptr, renderContext ) ) )
	{
		CCP_LOGERR( "ProbeBufferRing: the constant buffer was not created" );
		return -1;
	}
	if( !constant && !probe.vertex.IsValid() &&
		FAILED( probe.vertex.Create( sizeof( ProbeRecord ), 1, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::WRITE, nullptr, renderContext ) ) )
	{
		CCP_LOGERR( "ProbeBufferRing: the vertex buffer was not created" );
		return -1;
	}

	TriDeviceBufferRingProbe::Readback readback;
	readback.expected.resize( locks );
	// READ with initial data: host-visible, so CheckBufferRingProbe can map it. 0xff bytes never
	// form a valid record.
	std::vector<uint8_t> initial( locks * sizeof( ProbeRecord ), 0xff );
	if( FAILED( readback.buffer.Create( sizeof( ProbeRecord ), locks, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::READ, initial.data(), renderContext ) ) )
	{
		CCP_LOGERR( "ProbeBufferRing: the readback buffer was not created" );
		return -1;
	}
	const VkBuffer readbackBuffer = readback.buffer.TrinityALImpl_GetObject()->GetBufferVulkan();

	for( uint32_t i = 0; i < locks; ++i )
	{
		const uint32_t stamp = probe.nextStamp++;
		const ProbeRecord record = { stamp, ~stamp, constant ? 1u : 2u, i };
		readback.expected[i] = record;
		VkBuffer sourceBuffer = VK_NULL_HANDLE;
		VkDeviceSize sourceOffset = 0;
		void* data = nullptr;
		if( constant )
		{
			if( FAILED( probe.constant.Lock( &data, renderContext ) ) )
			{
				CCP_LOGERR( "ProbeBufferRing: Lock failed at lock %u", i );
				return -1;
			}
			memcpy( data, &record, sizeof( record ) );
			probe.constant.Unlock( renderContext );
			TrinityALImpl::ConstantPlacementVulkan placement;
			if( FAILED( renderContext.GetFrameConstantsVulkan().Commit( *probe.constant.TrinityALImpl_GetObject(), placement, renderContext ) ) )
			{
				CCP_LOGERR( "ProbeBufferRing: no constant memory at lock %u", i );
				return -1;
			}
			sourceBuffer = placement.buffer;
			sourceOffset = placement.offset;
		}
		else
		{
			if( FAILED( probe.vertex.MapForWriting( data, renderContext ) ) )
			{
				CCP_LOGERR( "ProbeBufferRing: MapForWriting failed at lock %u", i );
				return -1;
			}
			memcpy( data, &record, sizeof( record ) );
			probe.vertex.UnmapForWriting( renderContext );
			sourceBuffer = probe.vertex.TrinityALImpl_GetObject()->GetBufferVulkan();
			sourceOffset = probe.vertex.TrinityALImpl_GetObject()->GetOffsetVulkan();
		}
		// Stands for a draw recorded after the lock: it reads the memory when the GPU runs it, so
		// it reads another record if a later lock overwrote it before then. The host write
		// above is visible to it through the queue submission. Copies are illegal inside a
		// rendering instance.
		renderContext.EndRenderPassVulkan();
		renderContext.GetPrimaryRenderContext().NoteFrameWorkVulkan( __FUNCTION__ );
		const VkBufferCopy region = { sourceOffset, VkDeviceSize( i ) * sizeof( ProbeRecord ), sizeof( ProbeRecord ) };
		vkCmdCopyBuffer( renderContext.m_commandBuffer, sourceBuffer, readbackBuffer, 1, &region );
	}
	probe.readbacks.push_back( std::move( readback ) );

	return int32_t( constant ? renderContext.GetFrameConstantsVulkan().GetFrameBlockCount() : probe.vertex.TrinityALImpl_GetObject()->GetSlotCountVulkan() );
}

std::map<std::string, uint64_t> TriDevice::GetVulkanMemoryStats()
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	using TrinityALImpl::MemoryStatsVulkan;
	using TrinityALImpl::MemoryUsageVulkan;
	const MemoryStatsVulkan stats = renderContext.GetMemoryBlocksVulkan().GetStats();
	static const char* const USAGE_NAMES[] = { "vertex", "index", "constant", "other" };
	static_assert( sizeof( USAGE_NAMES ) / sizeof( USAGE_NAMES[0] ) == size_t( MemoryUsageVulkan::COUNT ), "a name per usage" );

	std::map<std::string, uint64_t> result;
	result["blocks"] = stats.blocks;
	result["blockBytes"] = stats.blockBytes;
	const struct
	{
		MemoryStatsVulkan::Kind kind;
		const char* allocations;
		const char* bytes;
	} kinds[] = {
		{ MemoryStatsVulkan::SUB_ALLOCATED, "SubAllocations", "SubAllocatedBytes" },
		{ MemoryStatsVulkan::DEDICATED, "DedicatedAllocations", "DedicatedBytes" },
	};
	for( const auto& kind : kinds )
	{
		uint64_t allocations = 0;
		uint64_t bytes = 0;
		for( size_t usage = 0; usage < size_t( MemoryUsageVulkan::COUNT ); ++usage )
		{
			result[std::string( USAGE_NAMES[usage] ) + kind.allocations] = stats.allocations[kind.kind][usage];
			result[std::string( USAGE_NAMES[usage] ) + kind.bytes] = stats.bytes[kind.kind][usage];
			allocations += stats.allocations[kind.kind][usage];
			bytes += stats.bytes[kind.kind][usage];
		}
		// "SubAllocations" -> "subAllocations": the totals carry no usage prefix.
		std::string allocationsKey = kind.allocations;
		std::string bytesKey = kind.bytes;
		allocationsKey[0] = char( tolower( allocationsKey[0] ) );
		bytesKey[0] = char( tolower( bytesKey[0] ) );
		result[allocationsKey] = allocations;
		result[bytesKey] = bytes;
	}
	return result;
}

uint64_t TriDevice::GetVulkanMemoryStat( const std::string& key )
{
	const auto stats = GetVulkanMemoryStats();
	const auto found = stats.find( key );
	return found == stats.end() ? 0 : found->second;
}

std::map<std::string, uint64_t> TriDevice::GetPipelineStats()
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	typedef Tr2PrimaryRenderContextAL Context;
	return {
		{ "graphics", renderContext.GetPipelineCreationCountVulkan( Context::PIPELINE_GRAPHICS, false ) },
		{ "compute", renderContext.GetPipelineCreationCountVulkan( Context::PIPELINE_COMPUTE, false ) },
		{ "preparedGraphics", renderContext.GetPipelineCreationCountVulkan( Context::PIPELINE_GRAPHICS, true ) },
		{ "preparedCompute", renderContext.GetPipelineCreationCountVulkan( Context::PIPELINE_COMPUTE, true ) },
		{ "graphicsCached", uint64_t( renderContext.GetGraphicsPipelineCountVulkan() ) },
	};
}

uint64_t TriDevice::GetPipelineStat( const std::string& key )
{
	const auto stats = GetPipelineStats();
	const auto found = stats.find( key );
	return found == stats.end() ? 0 : found->second;
}

void TriDevice::ResetPipelineStats()
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	renderContext.ResetPipelineCreationCountsVulkan();
}

extern bool g_renderWarmup;

bool TriDevice::ReserveBufferRings( uint32_t constantSlots, uint32_t vertexSlots, uint64_t uploadBytes, uint32_t descriptorPools )
{
	if( !g_renderWarmup )
	{
		return true;
	}
	USE_MAIN_THREAD_RENDER_CONTEXT();
	if( ( uploadBytes || descriptorPools ) && !renderContext.IsRecordingFrameVulkan() )
	{
		CCP_LOGERR( "ReserveBufferRings: upload memory and descriptor pools need a device and a frame being recorded" );
		return false;
	}
	if( FAILED( renderContext.ReserveBufferRingsVulkan( constantSlots, vertexSlots, uploadBytes, descriptorPools ) ) )
	{
		CCP_LOGERR( "ReserveBufferRings: the device could not grow its upload memory or descriptor pools" );
		return false;
	}
	return true;
}

int32_t TriDevice::CheckBufferRingProbe()
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	auto probe = std::move( m_bufferRingProbe );
	if( !probe || probe->readbacks.empty() || !renderContext.IsRecordingFrameVulkan() )
	{
		CCP_LOGERR( "CheckBufferRingProbe: nothing probed, or no frame being recorded" );
		return -1;
	}
	int32_t mismatches = 0;
	for( auto& readback : probe->readbacks )
	{
		const void* mapped = nullptr;
		if( FAILED( readback.buffer.MapForReading( mapped, renderContext ) ) )
		{
			CCP_LOGERR( "CheckBufferRingProbe: the readback was not mapped" );
			return -1;
		}
		const ProbeRecord* got = static_cast<const ProbeRecord*>( mapped );
		for( size_t i = 0; i < readback.expected.size(); ++i )
		{
			const ProbeRecord& want = readback.expected[i];
			if( memcmp( &got[i], &want, sizeof( ProbeRecord ) ) != 0 )
			{
				if( mismatches < 8 )
				{
					CCP_LOGNOTICE( "CheckBufferRingProbe: lock %u read stamp %u, wrote stamp %u", unsigned( i ), got[i].stamp, want.stamp );
				}
				++mismatches;
			}
		}
		readback.buffer.UnmapForReading( renderContext );
	}
	return mismatches;
}

#endif
