// Copyright © 2026 CCP ehf.

#pragma once


#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "../Tr2MemoryCounterAL.h"
#include "../include/Tr2RenderContextAL.h"
#include "../include/Tr2CapsAL.h"
#include "../include/Tr2SamplerStateAL.h"
#include "../include/Tr2ShaderAL.h"
#include "../include/Tr2TextureAL.h"
#include "../include/upscaling/Tr2UpscalingAL.h"
#include "../Tr2AdapterStructures.h"
#include "RecordingPointVulkan.h"
#include "Tr2FrameConstantsVulkan.h"
#include "Tr2MemoryBlocksVulkan.h"

#include <CcpThread.h>
#include <atomic>
#include <functional>
#include <string_view>
#include <unordered_map>
#include <vector>

// 1: AssertRenderThreadVulkan stops the process when the render context's unlocked state is used
// from another thread than the render thread; 0: it compiles to nothing. On in builds with asserts;
// the CMake option of the same name turns it on in any other build.
#ifndef TRINITYAL_CHECK_RENDER_THREAD
#if CCP_ASSERT_ENABLED
#define TRINITYAL_CHECK_RENDER_THREAD 1
#else
#define TRINITYAL_CHECK_RENDER_THREAD 0
#endif
#endif

// The most slots a renaming vertex/index-buffer ring grows to; at the cap a busy slot is waited
// for or spilled (Tr2PrimaryRenderContextAL::ClaimRingSlotAtCapVulkan). Default 4096; values below
// 1 count as 1. Read at every MapForWriting, so a change applies from the next one. trinity
// exposes it as the setting vulkanRenameSlotCap.
extern uint32_t g_bufferRingSlotCapVulkan;

// g_bufferRingSlotCapVulkan as the rings use it: at least 1.
inline uint32_t BufferRingSlotCapVulkan()
{
	return g_bufferRingSlotCapVulkan > 0 ? g_bufferRingSlotCapVulkan : 1;
}

// True (default): a ring at its cap never hands out a slot the GPU may still read. False: the
// slot is reused anyway and counted as an overwrite, the behaviour before waits and spills,
// kept for A/B runs. trinity exposes it as the setting vulkanBufferRingNoOverwrite.
extern bool g_bufferRingNoOverwriteVulkan;



class Tr2PrimaryRenderContextAL : public Tr2RenderContextAL
{
public:
	Tr2PrimaryRenderContextAL();
	~Tr2PrimaryRenderContextAL();

	ALResult CreateDevice( uint32_t adapter, Tr2WindowHandle focusWindow, const Tr2PresentParametersAL& presentationParameters );
	void Destroy();

	// Loaded from disk at device creation and written back at teardown when
	// g_pipelineCacheDirectory is set; VK_NULL_HANDLE otherwise, which every
	// vkCreate*Pipelines call accepts as "no cache".
	VkPipelineCache m_pipelineCache = VK_NULL_HANDLE;

	// Blocks until the GPU has finished the work submitted so far, for an app going to the
	// background (task prototype-surface-lifecycle). waitedMs is how long it blocked; status
	// names the state of the last submitted work afterwards ("completed", "error", "none" when
	// nothing was ever submitted, or "not implemented" on a backend without it).
	ALResult WaitForSubmittedWork( double& waitedMs, const char*& status );
	ALResult SetPresentParameters( unsigned adapter, const Tr2PresentParametersAL& pPresentationParameters );

	const Tr2CapsAL& GetCaps() const
	{
		return m_caps;
	}
		
	ALResult Present();

	// True while the window's surface has a zero extent (a minimised Win32 window): no
	// swapchain can exist, so no frame is being recorded and nothing rendered now could be
	// presented. BeginFrame keeps trying every frame, and the first one that builds a
	// swapchain again clears it. TriDevice skips the frame's rendering while it is set, so
	// render jobs do not record into a frame that does not exist.
	bool IsPresentationSuspendedVulkan() const
	{
		return m_presentationSuspended;
	}

	// True while a frame's command buffer is open for recording. FlushAndSyncVulkan needs
	// one: it ends the buffer, and ending a buffer that is not recording is
	// VUID-vkEndCommandBuffer-commandBuffer-00059.
	bool IsRecordingFrameVulkan() const
	{
		return m_commandBufferRecording;
	}

	// The present mode the live swapchain was created with (GetSwapChainPresentMode's choice for
	// the present interval among the modes the surface offers), VK_PRESENT_MODE_MAX_ENUM_KHR while
	// there is no swapchain. A host that lets the user switch vsync reports what it got with it.
	VkPresentModeKHR GetPresentModeVulkan() const
	{
		return m_swapChainPresentMode;
	}

	bool IsValid() const;

	// The swapchain's format, which the default back buffer already carries -- it is set
	// from the presentation mode in AssignFromSwapChainVulkan. Returning UNKNOWN was a
	// placeholder, and one that no caller could distinguish from "there is no device".
	Tr2RenderContextEnum::PixelFormat GetBackBufferFormat() const
	{
		return m_defaultBackBuffer.IsValid()
			? m_defaultBackBuffer.GetFormat()
			: Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN;
	}
	
	static const uint32_t SHADER_TYPE_MASK = 
		( 1 << Tr2RenderContextEnum::VERTEX_SHADER ) |
		( 1 << Tr2RenderContextEnum::PIXEL_SHADER ) |
		( 1 << Tr2RenderContextEnum::COMPUTE_SHADER ) |
		( 1 << Tr2RenderContextEnum::GEOMETRY_SHADER ) |
		( 1 << Tr2RenderContextEnum::HULL_SHADER ) |
		( 1 << Tr2RenderContextEnum::DOMAIN_SHADER );

	// Guards state of the render context that has no lock: the deferred destruction lists, the
	// buffer rings at their cap, the upload memory and the frame's constant memory. The render
	// thread is the one that created the device or, if later, began the last frame. On any other
	// thread this logs `what` and both thread ids and stops the process where it is, so that a
	// debugger or crash dump shows the caller. Does nothing unless TRINITYAL_CHECK_RENDER_THREAD
	// is 1, and before the first device.
	void AssertRenderThreadVulkan( const char* what ) const
	{
#if TRINITYAL_CHECK_RENDER_THREAD
		const CcpThreadId_t renderThread = m_renderThread.load( std::memory_order_relaxed );
		if( renderThread != CcpThreadId_t() && renderThread != CcpGetCurrentThreadId() )
		{
			StopOnWrongThreadVulkan( what, renderThread );
		}
#else
		(void)what;
#endif
	}

	// Destroys `object` once this frame slot's fence has passed. Render thread only.
	template <typename T>
	void DestroyLaterVulkan( T object, void( VKAPI_CALL *destroyFunction )( VkDevice, T, const VkAllocationCallbacks* ) )
	{
		if( !object )
		{
			return;
		}
		AssertRenderThreadVulkan( "DestroyLaterVulkan" );
		PendingDestroy pd = { (VkBuffer)object, (DestroyFunction)destroyFunction };
		m_frameData[m_frameIndex].pendingDestroys.push_back( pd );
	}

	template <typename T>
	void DestroyLaterVulkan( const std::vector<T> objects, void( VKAPI_CALL *destroyFunction )( VkDevice, T, const VkAllocationCallbacks* ) )
	{
		for( auto it = begin( objects ); it != end( objects ); ++it )
		{
			this->DestroyLaterVulkan( *it, destroyFunction );
		}
	}

	// Returns `range` to the block pools (or frees its dedicated memory) once this frame slot's
	// fence has passed, in order with the DestroyLaterVulkan calls around it. An invalid range is
	// ignored. Every range of a buffer that is released while the device lives goes this way, so
	// none is reused while the GPU may read it. Render thread only.
	void FreeMemoryRangeLaterVulkan( const TrinityALImpl::MemoryRangeVulkan& range )
	{
		if( !range.IsValid() )
		{
			return;
		}
		AssertRenderThreadVulkan( "FreeMemoryRangeLaterVulkan" );
		PendingDestroy pd = { VK_NULL_HANDLE, nullptr, range };
		m_frameData[m_frameIndex].pendingDestroys.push_back( pd );
	}

	// The device's buffer memory pools (Tr2BufferALVulkan, Tr2FrameConstantsVulkan).
	TrinityALImpl::Tr2MemoryBlocksVulkan& GetMemoryBlocksVulkan()
	{
		return m_memoryBlocks;
	}
	const TrinityALImpl::Tr2MemoryBlocksVulkan& GetMemoryBlocksVulkan() const
	{
		return m_memoryBlocks;
	}

	// The memory the commands of the frame being recorded read constant buffers from.
	TrinityALImpl::Tr2FrameConstantsVulkan& GetFrameConstantsVulkan()
	{
		return m_frameConstants;
	}
	const TrinityALImpl::Tr2FrameConstantsVulkan& GetFrameConstantsVulkan() const
	{
		return m_frameConstants;
	}

	VkBuffer GetZeroBufferVulkan() const;

	// Whether programs created on this device may declare set 0 UNIFORM_BUFFER_DYNAMIC
	// (g_dynamicConstantsVulkan), fixed when the device is created.
	bool DynamicConstantsEnabledVulkan() const
	{
		return m_dynamicConstantsVulkan;
	}
	// The most set-0 bindings a dynamic program may have: the device's
	// maxDescriptorSetUniformBuffersDynamic, lowered by TRINITY_VULKAN_DYNAMIC_CONSTANTS_LIMIT
	// when that is set, so that a desktop run can send some programs down the UNIFORM_BUFFER path.
	uint32_t GetDynamicConstantLimitVulkan() const
	{
		return m_dynamicConstantLimitVulkan;
	}
	// A zero-filled uniform buffer of GetConstantPlaceholderRangeVulkan() bytes, which a dynamic
	// set 0 names at every binding the caller has not set. Null when dynamic constants are off.
	VkBuffer GetConstantPlaceholderVulkan() const
	{
		return m_constantPlaceholder;
	}
	VkDeviceSize GetConstantPlaceholderRangeVulkan() const
	{
		return m_constantPlaceholderRange;
	}

	// `size` bytes of host-visible, persistently mapped upload memory that stays valid until
	// this frame's fence has passed -- the source side of every synchronized MapForWriting
	// and UpdateBuffer (Tr2BufferALVulkan.cpp). One bump allocator per frame slot, reset when
	// BeginFrame has waited on the slot's fence; a chunk that runs out is retired with the
	// frame and replaced by a bigger one, so after the first few frames nothing here allocates.
	// HOST_COHERENT, so the caller neither flushes nor unmaps.
	ALResult AllocateUploadVulkan( VkDeviceSize size, VkBuffer& buffer, VkDeviceSize& offset, void*& mapped );

	// The same memory read by the GPU through its device address, at an address aligned to
	// `alignment`: a shader binding table (shaderGroupBaseAlignment) or a TLAS build's instance
	// descriptors (16). Valid, like every upload, only in the frame that allocated it -- what a
	// table records and DispatchRays checks (Tr2RtShaderTableALVulkan). The chunks carry the
	// address and build-input usage only on a device that can build acceleration structures, and
	// the shader binding table usage only with the ray tracing pipeline; E_INVALIDCALL without.
	ALResult AllocateUploadVulkan( VkDeviceSize size, VkDeviceSize alignment, VkDeviceAddress& address, void*& mapped );

	// `size` bytes of device-local scratch for one acceleration structure build, at an address
	// aligned to minAccelerationStructureScratchOffsetAlignment
	// (VUID-vkCmdBuildAccelerationStructuresKHR-pInfos-03710), inside one buffer (-03671 and
	// -03672), created with STORAGE_BUFFER usage (-03674). A build reads and writes its scratch
	// only while it executes, and an UPDATE build needs updateScratchSize bytes of scratch, not
	// the scratch of the build it refits, so nothing outlives the command. One bump arena per
	// frame slot, reset in BeginFrame after the slot's fence: ranges handed out in one frame never
	// overlap, so builds back to back need no barrier for their scratch. An arena that runs out
	// is retired with the frame (DestroyLaterVulkan) and replaced by one at least twice its size;
	// it never shrinks. Created on the first build, which needs the ray tracing capability, so a
	// device without it never has one.
	ALResult AllocateRtScratchVulkan( VkDeviceSize size, VkDeviceAddress& address );
public:
	Tr2TextureAL m_defaultBackBuffer;
		
	ITr2RenderContextEvents* m_events;

public:
	TrinityALImpl::Tr2SamplerStateALFactory m_samplerStateFactory;

	Tr2TextureAL&			GetDefaultBackBuffer()
	{
		return m_defaultBackBuffer;
	}

	// Submit everything recorded so far and wait for the GPU to finish it, then carry on
	// recording into the same command buffer. The dx12 equivalent is FlushAndSyncDx12.
	// It is for the few places that must see recorded work finished:
	// - a CPU read of something the GPU wrote (Map-for-read, fences, readbacks);
	// - device setup, so the dummy resources' uploads are not dropped;
	// - the device, before the device reset of an upscaler change, so the reset destroys
	//   nothing the open frame still uses.
	// This is a full stall by design, as dx12's is. Call it only while a frame is
	// recording (IsRecordingFrameVulkan).
	ALResult FlushAndSyncVulkan();

	// True when the frame being recorded holds anything beyond what BeginFrame put there
	// (the acquire wait, the frame timer and the back buffer's barrier). Whatever was
	// recorded, the CPU side already believes it ran: an upload's contents, a GPU-to-GPU copy
	// whose source was freed (Tr2SuballocatedBuffer::Expand), a mip chain, a clear, a
	// one-off bake, and every layout the texture trackers moved. So a frame with this set
	// must not be dropped: SetPresentParameters submits it before it tears a surface down.
	//
	// It used to cover CPU uploads only, which left all of the above to be thrown away with
	// the frame when the window went away (prototype-frame-pacing review, plan A). Set by
	// every barrier on the frame's buffer (CmdPipelineBarrier2Vulkan), by SetPass, compute,
	// clears and copies, and by the upload paths; cleared at the end of BeginFrame and when
	// FlushAndSyncVulkan restarts the buffer empty. Public for the AL objects that record.
	bool m_frameRecordedWork = false;

	// What set m_frameRecordedWork first in this frame, for the teardown log line in
	// SetPresentParameters: the recording function, and a resource name where there is one.
	const char* m_frameWorkSource = nullptr;
	std::string m_frameWorkDetail;

	void NoteFrameWorkVulkan( const char* source, const char* detail = nullptr )
	{
		if( !m_frameRecordedWork )
		{
			m_frameRecordedWork = true;
			m_frameWorkSource = source;
			m_frameWorkDetail = detail ? detail : "";
		}
	}

	// Every vkCmdPipelineBarrier2 in the backend goes through here, so that a barrier on the
	// frame's command buffer marks the frame as carrying work (see m_frameRecordedWork). A
	// one-off setup buffer is not the frame and leaves the flag alone.
	void CmdPipelineBarrier2Vulkan( VkCommandBuffer commandBuffer, const VkDependencyInfo* dependencyInfo, const char* detail = nullptr, const char* source = __builtin_FUNCTION() )
	{
		if( commandBuffer == m_commandBuffer )
		{
			NoteFrameWorkVulkan( source, detail );
		}
		m_vkCmdPipelineBarrier2( commandBuffer, dependencyInfo );
	}

	// Frame numbering. dx12 and the stub backend both expose this pair, and everything in
	// the AL that has to answer "has the GPU finished the work I recorded?" is written
	// against it: Tr2FenceAL, Tr2OcclusionQueryAL, Tr2GpuTimerAL and
	// Tr2PipelineStatsQueryAL each store a recording frame number at record time and
	// compare it against the rendered one at read time. Vulkan had neither number, which
	// is the single reason all four were E_NOTIMPL.
	//
	// GetRenderedFrameNumber is the largest N for which every frame up to and including N
	// has completed on the GPU. It polls the per-frame fences rather than caching, so it
	// needs no callback and cannot go stale. A FlushAndSyncVulkan advances it to the frame
	// before the one being recorded and no further: that frame goes on recording, and rings,
	// pools and fences would otherwise take back what the rest of it still uses.
	uint64_t GetRecordingFrameNumber() const;
	// How many frames can be in flight at once, the recording one included.
	static const uint32_t VIRTUAL_FRAMES = 3;
	uint64_t GetRenderedFrameNumber() const;

	TrinityALImpl::RecordingPointVulkan GetRecordingPointVulkan() const
	{
		return { m_recordingFrame, m_flushCount };
	}
	// Whether the GPU has finished the work recorded up to `point`. Never waits.
	bool IsFinishedVulkan( const TrinityALImpl::RecordingPointVulkan& point ) const
	{
		return point.flushCount != m_flushCount || GetRenderedFrameNumber() >= point.frame;
	}

	// Whether a ring slot last taken in `slotFrame` (0: never taken) may still be read by the
	// GPU. Answered from the rendered frame number cached at the frame start, at the last flush
	// and at the last WaitForFrameVulkan, so it polls no fence. A slot of the frame being recorded
	// is always in use, even after a FlushAndSyncVulkan, because draws recorded after the flush
	// may still read it.
	bool IsRingSlotInUseVulkan( uint64_t slotFrame ) const
	{
		return slotFrame != 0 && slotFrame > m_renderedFrameCache;
	}

	// What a buffer ring at its slot cap does with its next slot, which IsRingSlotInUseVulkan
	// reported in use. REUSE: the slot is free to write (the GPU is done with it, or the
	// no-overwrite switch is off). SPILL: the ring takes a fresh allocation of the same size and
	// retires the old one through DestroyLaterVulkan.
	enum class RingSlotAtCapVulkan
	{
		REUSE,
		SPILL,
	};

	// The buffer rings whose cap events are counted apart.
	enum BufferRingKindVulkan
	{
		BUFFER_RING_VERTEX,    // Tr2BufferAL::MapForWriting of a renaming vertex or index buffer
		BUFFER_RING_KIND_COUNT
	};

	// What happened at a ring's cap.
	enum BufferRingEventVulkan
	{
		BUFFER_RING_WAIT,      // waited for the frame that last took the slot
		BUFFER_RING_SPILL,     // the slot belongs to the frame being recorded: a fresh allocation
		BUFFER_RING_OVERWRITE, // the slot was reused while in use (only with g_bufferRingNoOverwriteVulkan off)
		BUFFER_RING_EVENT_COUNT
	};

	// Decides, counts and carries out the cap case for a ring of `kind` whose next slot was last
	// taken in `slotFrame`. With g_bufferRingNoOverwriteVulkan on, a slot of an earlier frame is
	// waited for (WaitForFrameVulkan) and a slot the GPU cannot finish before this frame is
	// submitted is spilled; nothing is overwritten and the queue is never drained. Render thread,
	// while a frame is recording.
	RingSlotAtCapVulkan ClaimRingSlotAtCapVulkan( BufferRingKindVulkan kind, uint64_t slotFrame );

	// Blocks until the GPU has finished every read of frame `frame`, and returns true; false when
	// that cannot happen before this frame is submitted: `frame` is the frame being recorded, or
	// the fence wait failed. A frame that was never submitted, or whose frame slot has been
	// reused since, counts as finished. Never drains the queue.
	bool WaitForFrameVulkan( uint64_t frame );

	// The cap events counted since the device was created or the last reset, by kind and event.
	uint64_t GetBufferRingEventCountVulkan( BufferRingKindVulkan kind, BufferRingEventVulkan event ) const
	{
		return m_bufferRingEvents[kind][event];
	}
	void ResetBufferRingEventCountsVulkan();

	// Sizes the buffer rings ahead of a load, so their first frames do not grow them:
	// - `constantSlots`: accepted and ignored. Constant buffers have no ring; the frame's constant
	//   memory (GetFrameConstantsVulkan) grows by whole blocks and keeps them.
	// - `vertexSlots`: the slots a renaming vertex/index buffer starts with, for buffers created
	//   from then on. Clamped to at least 2 and at most the slot cap (vulkanRenameSlotCap) when
	//   that is 2 or more. 0 keeps the current count; the default is 4.
	// - `uploadBytes`: each frame slot's upload chunk grows to at least this size now, and a chunk
	//   that is replaced later is never made smaller. 0 changes nothing.
	// - `descriptorPools`: each frame slot gets at least this many constant descriptor pools now.
	//   0 changes nothing.
	// Holds until the device is destroyed. Main thread, while a frame is recording: a chunk the
	// recording frame or an earlier one may still read is retired through DestroyLaterVulkan.
	ALResult ReserveBufferRingsVulkan( uint32_t constantSlots, uint32_t vertexSlots, uint64_t uploadBytes, uint32_t descriptorPools );
	// The slot count ReserveBufferRingsVulkan set, for Tr2BufferAL.
	uint32_t GetInitialRenameSlotsVulkan() const
	{
		return m_initialRenameSlots;
	}

	// The pipelines the device creates lazily, on their first draw or dispatch.
	enum PipelineKindVulkan
	{
		PIPELINE_GRAPHICS,
		PIPELINE_COMPUTE,
		PIPELINE_KIND_COUNT
	};
	// Counts one pipeline of `kind` created, apart for those created in prepare-only mode.
	void CountPipelineCreationVulkan( PipelineKindVulkan kind, bool prepareOnly )
	{
		++m_pipelinesCreated[kind];
		if( prepareOnly )
		{
			++m_pipelinesPrepared[kind];
		}
	}
	// The pipelines of `kind` created since the device was created or the last reset; with
	// `preparedOnly`, only those created in prepare-only mode.
	uint64_t GetPipelineCreationCountVulkan( PipelineKindVulkan kind, bool preparedOnly ) const
	{
		return preparedOnly ? m_pipelinesPrepared[kind] : m_pipelinesCreated[kind];
	}
	void ResetPipelineCreationCountsVulkan();
	// The graphics pipelines the device holds, whoever created them.
	size_t GetGraphicsPipelineCountVulkan() const
	{
		return m_pipelines.size() + m_pipelinesByKey.size();
	}

	// The device's minUniformBufferOffsetAlignment, which every constant buffer's place in the
	// frame's constant memory is aligned to. Never below 16.
	VkDeviceSize GetUniformBufferOffsetAlignmentVulkan() const;

	// trinity's upscaling contract (Tr2UpscalingAL.h). The primary context owns the one live
	// technique. Main thread only.
	// - EnableUpscaling replaces the technique, waiting for the GPU before the old one goes.
	//   It returns TECHNIQUE_NOT_SUPPORTED for a technique this backend lacks and
	//   HARDWARE_NOT_SUPPORTED for one this device cannot run; either leaves no technique.
	//   Called before the device exists, it keeps the request and builds it in CreateDevice.
	// - A context id stays valid until its context is deleted or the technique is replaced.
	Tr2UpscalingAL::Result EnableUpscaling( Tr2UpscalingAL::Technique tech, Tr2UpscalingAL::Setting setting, bool framegeneration, uint32_t adapter );
	Tr2UpscalingContextAL* GetUpscalingContext( uint32_t upscalingContextID ) const;
	Tr2UpscalingContextAL* CreateUpscalingContext( Tr2UpscalingAL::UpscalingContextParams params, uint32_t existingContext = Tr2UpscalingAL::INVALID_CONTEXT_ID );
	void DeleteUpscalingContext( uint32_t contextID );
	Tr2UpscalingAL::UpscalingInfo GetUpscalingInfo( uint32_t upscalingContextID ) const;
	// Only the techniques this device can run, each with the settings it offers. Every probe
	// technique is deleted before the call returns.
	std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>> GetSupportedUpscalingTechniques( uint32_t adapter );
	void GetUpscalingSetup( Tr2UpscalingAL::Technique& technique, Tr2UpscalingAL::Setting& setting, bool& framegeneration, bool& temporal ) const;
	void MarkFrameEvent( Tr2RenderContextEnum::FrameEvent frameEvent );

private:
	Tr2PrimaryRenderContextAL( const Tr2PrimaryRenderContextAL& ) /* = delete */;
	Tr2PrimaryRenderContextAL& operator=( const Tr2PrimaryRenderContextAL& ) /* = delete */;

	typedef void( VKAPI_CALL *DestroyFunction )( VkDevice, VkBuffer, const VkAllocationCallbacks* );

	// A handle and its destroy function, or, with no destroy function, a memory range to free.
	struct PendingDestroy
	{
		VkBuffer object;
		DestroyFunction destroyFunction;
		TrinityALImpl::MemoryRangeVulkan range;
	};
	void RunPendingDestroysVulkan( std::vector<PendingDestroy>& pendingDestroys );

	TrinityALImpl::Tr2MemoryBlocksVulkan m_memoryBlocks;
	TrinityALImpl::Tr2FrameConstantsVulkan m_frameConstants;

	// AssertRenderThreadVulkan's render thread; 0 before the first device. Atomic because the
	// threads the check is there to catch read it.
	std::atomic<CcpThreadId_t> m_renderThread{ CcpThreadId_t() };
	void NoteRenderThreadVulkan()
	{
		m_renderThread.store( CcpGetCurrentThreadId(), std::memory_order_relaxed );
	}
	void StopOnWrongThreadVulkan( const char* what, CcpThreadId_t renderThread ) const;

	struct FrameData 
	{
		VkCommandBuffer commandBuffer;
		// The pool commandBuffer comes from, the slot's own.
		VkCommandPool commandPool = VK_NULL_HANDLE;
		VkSemaphore imageAvailableSemaphore;
		VkFence fence;
		std::vector<PendingDestroy> pendingDestroys;

		// Which absolute frame this slot's fence belongs to, or 0 if the slot has never
		// been submitted. Needed because the fence array cycles and the frame number does
		// not, so a signalled fence on its own does not say *which* frame finished.
		uint64_t submittedFrame;

		// Whether a vkQueueSubmit that signals this slot's fence is outstanding, which is
		// not the same question as whether the slot has ever been used.
		//
		// BeginFrame resets the fence and Present signals it, and those are not the same
		// code path: SetPresentParameters ends the frame it was recording and rebuilds
		// without ever submitting it. That leaves a fence reset by BeginFrame and signalled
		// by nobody, and one lap round the ring later the wait on it can only time out --
		// for the whole budget, every time, deterministically.
		//
		// It was invisible until the timeout stopped being stepped over. So the wait is
		// conditional on this rather than on the slot having been used, and the fences are
		// created *unsignalled*: nothing waits on a fence with no submit behind it, so
		// nothing needs the initial signal that used to paper over the first lap.
		bool fencePending;

		FrameData();
	};

	// The pipeline stage at which a submit waits on imageAvailableSemaphore, and therefore
	// the earliest stage at which anything may touch the acquired image.
	//
	// It has to appear in the srcStageMask of the first barrier of the frame as well, or
	// that barrier's layout transition is not ordered after the wait and races the
	// presentation engine's read -- SYNC-HAZARD-WRITE-AFTER-READ, one per frame, which is
	// what happened the moment the barrier stopped naming this stage by hand. Two places
	// have to agree and neither can see the other, so the constant is the agreement.
	static const VkPipelineStageFlags2 ACQUIRE_WAIT_STAGE = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;

	FrameData m_frameData[VIRTUAL_FRAMES];
	uint32_t m_frameIndex;

	struct UploadChunk
	{
		VkBuffer buffer = VK_NULL_HANDLE;
		VkDeviceMemory memory = VK_NULL_HANDLE;
		uint8_t* mapped = nullptr;
		VkDeviceAddress address = 0; // of byte 0; 0 without acceleration structures
		VkDeviceSize size = 0;
		VkDeviceSize used = 0;
	};
	UploadChunk m_upload[VIRTUAL_FRAMES];
	// Both AllocateUploadVulkan: `addressAlignment` 0 aligns the offset to 16 and needs no address.
	ALResult AllocateUploadChunkVulkan( VkDeviceSize size, VkDeviceSize addressAlignment, VkBuffer& buffer, VkDeviceSize& offset, void*& mapped );
	// Retires `chunk` (if any) through DestroyLaterVulkan and gives it a fresh, mapped buffer of
	// `size` bytes.
	ALResult ReplaceUploadChunkVulkan( UploadChunk& chunk, VkDeviceSize size );
	void DestroyUploadVulkan();

	// AllocateRtScratchVulkan's arenas. `address` is the buffer's device address, unaligned;
	// `size` is the bytes from it.
	struct RtScratchArena
	{
		VkBuffer buffer = VK_NULL_HANDLE;
		VkDeviceMemory memory = VK_NULL_HANDLE;
		VkDeviceAddress address = 0;
		VkDeviceSize size = 0;
		VkDeviceSize used = 0;
	};
	RtScratchArena m_rtScratch[VIRTUAL_FRAMES];
	void DestroyRtScratchVulkan();

	// imageAvailableSemaphore is a binary semaphore signalled by vkAcquireNextImageKHR in
	// BeginFrame, and BeginFrame immediately records a barrier against the acquired image
	// -- so whichever submit carries that barrier has to wait on it. Normally that is
	// Present's. When FlushAndSyncVulkan submits first it must take the wait instead, and
	// Present must then not wait on an already-consumed semaphore, which would never be
	// signalled again and would hang. This flag is which of the two has it.
	bool m_acquireWaited;

	// True exactly while m_commandBuffer is in the recording state.
	//
	// BeginFrame is the only thing that calls vkBeginCommandBuffer, and it has three ways
	// to return before reaching it -- a minimised window, a failed acquire, and a fence
	// wait that did not succeed. On any of them m_commandBuffer still names the *previous*
	// slot's buffer, which is submitted and pending, and the next Present would end it and
	// submit it a second time: VUID-vkQueueSubmit-pCommandBuffers-00071. So Present has to
	// know whether there is a frame to present at all, and this is how.
	bool m_commandBufferRecording;

	// The frame being recorded right now; 0 before the first BeginFrame. Monotonic for the
	// life of the device, unlike m_frameIndex, which cycles 0..VIRTUAL_FRAMES-1.
	uint64_t m_recordingFrame;

	// The newest frame known complete because the queue was idle, whether or not its fence has
	// been polled since.
	uint64_t m_flushedFrame;

	// How many times FlushAndSyncVulkan has waited for the queue.
	uint64_t m_flushCount;

	// GetRenderedFrameNumber as of the last RefreshRenderedFrameCacheVulkan, held below the
	// frame being recorded. What IsRingSlotInUseVulkan compares against.
	uint64_t m_renderedFrameCache;
	void RefreshRenderedFrameCacheVulkan();

	uint64_t m_bufferRingEvents[BUFFER_RING_KIND_COUNT][BUFFER_RING_EVENT_COUNT];

	uint64_t m_pipelinesCreated[PIPELINE_KIND_COUNT];
	uint64_t m_pipelinesPrepared[PIPELINE_KIND_COUNT];

	// ReserveBufferRingsVulkan's sizes.
	uint32_t m_initialRenameSlots;
	VkDeviceSize m_uploadReserve;

	ALResult BeginFrame();

	// The single place that quiesces everything referencing the current swapchain
	// images before that swapchain is touched: waits the device idle, retires the
	// frame counters, drops the default back buffer's views and every attachment
	// built from them. Both RecreateSurfaceVulkan (about to destroy the swapchain
	// outright) and RebuildSwapChainVulkan (about to replace it) need this exactly
	// once. When SetPresentParameters calls both in the same window-change, the
	// second call is told to skip it via alreadyQuiesced rather than repeating the
	// work -- see RebuildSwapChainVulkan's parameter.
	void QuiesceSwapChainStateVulkan();

	// Throw the swapchain away and build it again against the surface as it is now. One
	// action for every cause -- a present that reported SUBOPTIMAL or OUT_OF_DATE, a submit
	// that failed, or SetPresentParameters -- because they all leave the same mess and there
	// is only one sound way out of it.
	//
	// The per-frame acquire semaphores are recreated too. That is the point: a failed submit
	// leaves one signalled with nothing to wait on it, Vulkan has no vkResetSemaphore, and
	// the next vkAcquireNextImageKHR on a signalled semaphore is illegal. Waiting the device
	// idle and building new ones is the only way to drain that state.
	//
	// alreadyQuiesced: true when the caller (SetPresentParameters, after
	// RecreateSurfaceVulkan) already ran QuiesceSwapChainStateVulkan for this same
	// window change. Every other caller leaves it false and gets the quiesce here.
	ALResult RebuildSwapChainVulkan( bool alreadyQuiesced = false );

	// True when BuildSwapChain, run now, would choose the extent and transform the live
	// swapchain already has -- i.e. a rebuild would recreate the same swapchain. Present
	// asks this before honouring VK_SUBOPTIMAL_KHR; false on a failed capabilities query,
	// so the caller errs towards rebuilding.
	bool SwapChainMatchesSurfaceVulkan() const;

	// Drops the current swapchain + VkSurfaceKHR and, if outputWindow is non-null,
	// creates a new surface from it. SetPresentParameters calls this when the
	// window handle changes (Android surface loss); a null outputWindow is the
	// teardown half of that handshake. Always immediately followed, in the same
	// SetPresentParameters call, by RebuildSwapChainVulkan( true ).
	ALResult RecreateSurfaceVulkan();

	// Builds the requested technique on the live device; deletes it when the device cannot run it.
	Tr2UpscalingAL::Result BuildUpscalingTechniqueVulkan();
	void DeleteUpscalingTechniqueVulkan();

	struct UpscalingRequest
	{
		Tr2UpscalingAL::Technique technique = Tr2UpscalingAL::Technique::NONE;
		Tr2UpscalingAL::Setting setting = Tr2UpscalingAL::Setting::NATIVE;
		bool frameGeneration = false;
		uint32_t adapter = 0;
	};
	UpscalingRequest m_upscalingRequest;
	Tr2UpscalingTechniqueAL* m_upscalingTechnique = nullptr;

	Tr2CapsAL m_caps;
	VkQueue m_graphicsQueue;
	VkQueue m_presentQueue;

	VkSwapchainKHR m_swapChain;
	VkSurfaceKHR m_surface;

	// Kept so the swapchain can be rebuilt without the caller having to hand them over
	// again -- a rebuild triggered by VK_ERROR_OUT_OF_DATE_KHR has no caller to ask.
	Tr2PresentParametersAL m_presentParameters;

	// What the live swapchain was actually created with, kept so a SUBOPTIMAL present can
	// be checked against what a rebuild would choose now -- see SwapChainMatchesSurfaceVulkan.
	VkExtent2D m_swapChainExtent = { 0, 0 };
	VkSurfaceTransformFlagBitsKHR m_swapChainTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
	VkPresentModeKHR m_swapChainPresentMode = VK_PRESENT_MODE_MAX_ENUM_KHR; // see GetPresentModeVulkan

	// Set when the swapchain has to be thrown away and built again: a present that reported
	// OUT_OF_DATE (or SUBOPTIMAL when a rebuild would change the swapchain -- Present says
	// why that qualifier exists), a submit that failed, or a rebuild that met a zero-sized
	// surface (a minimised window, whether Present or SetPresentParameters asked for it).
	// Acted on in BeginFrame, which is the one place that is between frames by construction.
	//
	// Recovery is deliberately one action for all of those causes. A failed submit leaves
	// the acquire semaphore signalled with nothing to wait on it, and Vulkan has no
	// vkResetSemaphore -- so the only sound way back is to wait the device idle and rebuild
	// the sync objects along with the swapchain. Trying to un-signal a semaphore, or to
	// carry on from a half-submitted frame, is what makes this look like it needs cleverness.
	bool m_needsSwapChainRebuild;

	// The last RebuildSwapChainVulkan found a zero-sized surface (see
	// IsPresentationSuspendedVulkan). Set and cleared there, and cleared by CreateDevice.
	bool m_presentationSuspended = false;
	uint32_t m_currentImage;

	// One binary semaphore per swapchain image, NOT per virtual frame. It is signalled by
	// Present's submit and waited on by vkQueuePresentKHR for image m_currentImage, so it
	// stays in use until that present completes -- and the only thing that proves a present
	// completed is the image coming back out of vkAcquireNextImageKHR. The frame fence does
	// not prove it: the fence says the submit finished, not the present.
	//
	// Frame index is not that proof either. The presentation engine hands back whichever
	// image is free, so the two indices desync -- observed acquire order on a 3-image
	// swapchain with VIRTUAL_FRAMES == 3 was 2,0,1,2,0,1,2,2. At that last 2 the frame index
	// had come round to the semaphore last used to present image 0, which had not been
	// re-acquired, so signalling it again broke
	// VUID-vkQueueSubmit-pSignalSemaphores-00067 and this driver answered the submit with
	// VK_ERROR_DEVICE_LOST.
	std::vector<VkSemaphore> m_finishedRenderingSemaphores;

	VkBuffer m_zeroBuffer;
	VkDeviceMemory m_zeroBufferMemory;
	bool m_dynamicConstantsVulkan = false;
	uint32_t m_dynamicConstantLimitVulkan = 0;
	VkBuffer m_constantPlaceholder = VK_NULL_HANDLE;
	VkDeviceMemory m_constantPlaceholderMemory = VK_NULL_HANDLE;
	VkDeviceSize m_constantPlaceholderRange = 0;
	// Reads the setting and its overrides, and logs them with the device's uniform buffer limits.
	void ChooseDynamicConstantsVulkan();
	// Creates the placeholder buffer when dynamic constants are on; turns them off if it cannot.
	void CreateConstantPlaceholderVulkan();
public:
	VkDevice m_device;
	VkPhysicalDevice m_physicalDevice;
	VkPhysicalDeviceProperties m_physicalDeviceProperties;

	// The graphics queue itself, for the same caller and the same reason -- m_graphicsQueue
	// sits above the public: line with the swapchain internals, and widening that whole
	// section to expose one handle would be the wrong trade.
	VkQueue GetGraphicsQueueVulkan() const
	{
		return m_graphicsQueue;
	}

	// The queue family m_graphicsQueue came out of. Kept because a hosted UI needs it and
	// nothing else does: ImGui_ImplVulkan_InitInfo wants the family index beside the queue,
	// and Vulkan offers no way to ask a VkQueue which family it belongs to. 0xffffffff is
	// "no device", matching FindPresentableQueues' own not-found value.
	uint32_t m_graphicsQueueFamilyIndex;

	// What vkCreateDevice was actually given, which is the intersection of what this
	// backend wants and what the device reports -- so a caller that needs a feature asks
	// here rather than assuming it got what it asked for.
	VkPhysicalDeviceFeatures m_enabledFeatures;

	// Fetched with vkGetDeviceProcAddr at device creation, core name first and the KHR
	// alias second. The loader's statically-exported vkCmdBeginRendering symbol is not
	// used because it only dispatches on devices where the *loader* knows 1.3 -- Android's
	// libvulkan exports core 1.3 entry points only from API level 33, while the same
	// devices commonly ship VK_KHR_dynamic_rendering well below that. Going through
	// GetDeviceProcAddr works identically in both worlds.
	PFN_vkCmdBeginRendering m_vkCmdBeginRendering;
	PFN_vkCmdEndRendering m_vkCmdEndRendering;

	// synchronization2's entry points, fetched the same way and for the same reason.
	PFN_vkCmdPipelineBarrier2 m_vkCmdPipelineBarrier2;
	PFN_vkQueueSubmit2 m_vkQueueSubmit2;

	// The ray-tracing entry points, fetched with vkGetDeviceProcAddr at device creation for the
	// same reason as the two pairs above, in the two groups of RaytracingLevelVulkan. All null
	// unless the device has a ray tracing level, and a level is only enabled when every entry
	// point of it and of the levels below resolved.
	struct RaytracingEntryPointsVulkan
	{
		// VK_KHR_acceleration_structure, and the buffer addresses its builds read.
		PFN_vkGetAccelerationStructureBuildSizesKHR getAccelerationStructureBuildSizes = nullptr;
		PFN_vkCreateAccelerationStructureKHR createAccelerationStructure = nullptr;
		PFN_vkDestroyAccelerationStructureKHR destroyAccelerationStructure = nullptr;
		PFN_vkCmdBuildAccelerationStructuresKHR cmdBuildAccelerationStructures = nullptr;
		PFN_vkGetAccelerationStructureDeviceAddressKHR getAccelerationStructureDeviceAddress = nullptr;
		PFN_vkGetBufferDeviceAddress getBufferDeviceAddress = nullptr;
		// VK_KHR_ray_tracing_pipeline.
		PFN_vkCreateRayTracingPipelinesKHR createRayTracingPipelines = nullptr;
		PFN_vkGetRayTracingShaderGroupHandlesKHR getRayTracingShaderGroupHandles = nullptr;
		PFN_vkCmdTraceRaysKHR cmdTraceRays = nullptr;

		bool HasAccelerationStructureEntryPoints() const
		{
			return getAccelerationStructureBuildSizes && createAccelerationStructure && destroyAccelerationStructure && cmdBuildAccelerationStructures && getAccelerationStructureDeviceAddress && getBufferDeviceAddress;
		}
		bool HasPipelineEntryPoints() const
		{
			return createRayTracingPipelines && getRayTracingShaderGroupHandles && cmdTraceRays;
		}
	};
	RaytracingEntryPointsVulkan m_raytracing;

	// Read at device creation when ray tracing is on (zeroed, sType aside, otherwise): the
	// shader binding table's handle size and alignments, the recursion limit, and the scratch
	// alignment acceleration structure builds need.
	VkPhysicalDeviceRayTracingPipelinePropertiesKHR m_rayTracingPipelineProperties = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR };
	VkPhysicalDeviceAccelerationStructurePropertiesKHR m_accelerationStructureProperties = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR };

	// True when the device was created with VK_KHR_swapchain_mutable_format, which is
	// what lets the swapchain carry an sRGB view alongside its UNORM one -- the whole
	// mechanism behind RS_SRGBWRITEENABLE on the default back buffer. Where the
	// extension is absent that render state is E_NOTIMPL, the honest answer: there is
	// no fallback for writing through a view of a different transfer function.
	bool m_swapChainMutableFormat;

	// What the default descriptor set binds for slots a shader declares but the caller
	// never set: a 1x1 black texture and a plain sampler, so sampling an unassigned
	// slot reads something defined -- D3D9's answer -- instead of whatever the
	// descriptor pool last held. Created at device creation, next to m_zeroBuffer,
	// because texture creation records upload commands and cannot run mid-pass.
	Tr2TextureAL m_dummyTexture;
	VkSampler m_dummySampler;

	// The dummy's sampled view, for writers that are not friends of the texture wrapper
	// (the shader program's default descriptor set). Defined in the .cpp because it
	// needs the texture impl's full type.
	VkImageView GetDummyImageViewVulkan() const;

	// The fallback for every other unset texture SRV: a view whose type matches the
	// dimension the register declares (1D, 1D array, 2D array, 2D MS, 2D MS array, 3D,
	// cube, cube array), over an image cleared to transparent black. A descriptor's view
	// type has to match the shader's declaration, so the 2D dummy above cannot stand in
	// for these, and they used to be left unwritten: a shader that read one sampled
	// whatever the descriptor pool last held there. The lens flare occluders, which read
	// the scene's fog volume (a Texture2DArray) after the scene has unset it, flickered
	// with it. Every channel reads 0, alpha included, which is what dx12's null SRVs
	// return -- not the dummy's opaque black.
	//
	// VK_NULL_HANDLE for SRV_TEXTURE2D (the dummy covers it), for any non-texture type,
	// and for a type this device could not get a view for: cube arrays need the
	// imageCubeArray feature, which this backend does not enable, and the MS views need a
	// sample count above 1 that R8G8B8A8_UNORM supports for sampling.
	VkImageView GetZeroImageViewVulkan( Tr2ShaderRegisterAL::RegisterType registerType ) const;

private:
	ALResult CreateZeroImagesVulkan();
	void DestroyZeroImagesVulkan();

	// Work that has to have run before the first frame: SetPresentParameters discards the
	// frame being recorded, and TriDevice calls it right after device creation. Begin hands
	// out a recording one-off command buffer; Submit ends it, submits it, waits for the
	// queue and frees it.
	ALResult BeginSetupCommandsVulkan( VkCommandBuffer& commandBuffer );
	ALResult SubmitSetupCommandsVulkan( VkCommandBuffer commandBuffer );

	enum ZeroImageKind
	{
		ZERO_IMAGE_1D,		// one texel: the 1D and 1D array views
		ZERO_IMAGE_2D,		// 1x1, six layers, cube compatible: the 2D array, cube and cube array views
		ZERO_IMAGE_2DMS,	// 1x1, one layer, multisampled: the 2D MS and 2D MS array views
		ZERO_IMAGE_3D,		// 1x1x1
		ZERO_IMAGE_COUNT
	};
	VkImage m_zeroImages[ZERO_IMAGE_COUNT] = {};
	VkDeviceMemory m_zeroImageMemory[ZERO_IMAGE_COUNT] = {};

	// Indexed by register type minus SRV_TEXTURE1D, through SRV_TEXTURECUBEARRAY.
	static const uint32_t ZERO_VIEW_COUNT = Tr2ShaderRegisterAL::SRV_TEXTURECUBEARRAY - Tr2ShaderRegisterAL::SRV_TEXTURE1D + 1;
	VkImageView m_zeroImageViews[ZERO_VIEW_COUNT] = {};

public:

	// size_t, not unsigned: the key is the size_t composite of two GetHash() results
	// built in Tr2RenderContextVulkan.cpp's SetPipeline, so a 32-bit key truncated it
	// on both insert and lookup -- a collision between two different pipelines, not
	// just a warning. Only ever iterated for destruction, never serialized. Used with
	// g_bindingCacheVulkan off; two pipelines whose hashes collide share an entry.
	std::map<size_t, VkPipeline> m_pipelines;

	// The graphics pipelines found with g_bindingCacheVulkan on, by their full key (the render
	// context's BuildPipelineKeyVulkan), so a hash collision cannot return another pipeline.
	struct PipelineKeyHashVulkan
	{
		size_t operator()( const std::vector<uint8_t>& key ) const
		{
			return std::hash<std::string_view>()( std::string_view( reinterpret_cast<const char*>( key.data() ), key.size() ) );
		}
	};
	std::unordered_map<std::vector<uint8_t>, VkPipeline, PipelineKeyHashVulkan> m_pipelinesByKey;
};

#endif
