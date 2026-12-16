// Copyright © 2026 CCP ehf.

#pragma once


#if TRINITY_PLATFORM == TRINITY_VULKAN

#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

#include "../Tr2HalHelperStructures.h"
#include "../Tr2RenderContextEnum.h"
#include "../Tr2DrawUPHelper.h"
#include "../include/Tr2ConstantBufferAL.h"
#include "Tr2ResourceBindingsVulkan.h"
#include "../include/Tr2TextureAL.h"
#include "../include/Tr2VertexLayoutAL.h"
#include "../include/Tr2ShaderProgramAL.h"
#include "../include/Tr2RtPipelineStateAL.h"
#include "../include/Tr2RenderPassAL.h"
#include "../include/upscaling/Tr2UpscalingAL.h"


// True (default): the draw path skips work whose result it already has. A draw binds its pipeline
// only after a state that is part of the pipeline changed, the pipeline is found by its full key, a
// descriptor set with the same contents as one written earlier in the frame is bound again instead
// of a new one, the command buffer's pool is reset once per frame, and a material uploads its
// constants only when they changed. False restores doing all of it on every draw, for A/B runs; the
// rendered image is the same either way. Read at every draw, so a change applies from the next one.
// trinity exposes it as the setting vulkanBindingCache.
extern bool g_bindingCacheVulkan;

// True (default): descriptor set 0, the constant buffers, is declared UNIFORM_BUFFER_DYNAMIC for
// every program that can take it (Tr2ShaderProgramAL::Create), so one set per program layout and
// buffers serves every slot of those buffers, and a Lock moves only the dynamic offset. False keeps
// set 0 UNIFORM_BUFFER for every program. Read once, when the device is created: a program's layouts
// are fixed when it is created. TRINITY_VULKAN_DYNAMIC_CONSTANTS=0 or 1 overrides it for the device
// being created. trinity exposes it as the setting vulkanDynamicConstants.
extern bool g_dynamicConstantsVulkan;

class Tr2ConstantBufferAL;
class Tr2VertexLayoutAL;
struct ITr2RenderContextEvents;

class Tr2ShaderAL;
class Tr2SamplerStateAL;
class Tr2BufferAL;
struct Tr2Viewport;
class Tr2RtPipelineStateAL;
class Tr2RtShaderTableAL;
class Tr2RtTopLevelAccelerationStructureAL;


// The engine declares members of this type unconditionally (Tr2Material, Tr2RaytracingGeometry,
// ITr2EffectValue::AddUsedTexture), so every backend has to name it. This backend has no
// bindless descriptor path, so -- exactly as on dx11 and on the stub -- the type exists and
// does nothing. It is not a placeholder for a Vulkan implementation; when one arrives it
// gains members, as on dx12.
class Tr2BindlessResourcesAL
{
public:
	void Add( const Tr2TextureAL& )
	{
	}
	void Add( const Tr2BufferAL& )
	{
	}
	void Add( const Tr2BindlessResourcesAL& )
	{
	}
	void Clear()
	{
	}
};


// -------------------------------------------------------------
// Description:
//   See http://carbon/wiki/Tr2RenderContext
// -------------------------------------------------------------
class Tr2RenderContextAL
{
public:
	Tr2RenderContextAL() throw( );
	~Tr2RenderContextAL() throw( );

	void Destroy() throw( );
	bool IsValid() const throw( );

	// A no-op, as it is on dx12: every render context already knows its owning device, so
	// there is nothing for the caller to tell it. The tests call it, which is why it
	// exists at all.
	static void SetPrimaryRenderContext( Tr2PrimaryRenderContextAL* )
	{

	}

	// These were returning a null reference and a null pointer. Dereferencing the first is
	// undefined behaviour at the call site, not at the return -- it happened to survive
	// only because nothing had called it yet.
	Tr2PrimaryRenderContextAL& GetPrimaryRenderContext()
	{
		return *m_owner;
	}
	Tr2PrimaryRenderContextAL* GetPrimaryRenderContextPointer()
	{
		return m_owner;
	}

	ALResult BeginScene() throw( );
	ALResult EndScene();


	void ReleaseDeviceResources() throw( )
	{

	}


	ALResult SetStreamSource( uint32_t stream, const Tr2BufferAL & buffer, uint32_t offset, uint32_t stride ) throw( );
	ALResult SetIndices( const Tr2BufferAL & buffer ) throw( );
	ALResult SetIndices( const Tr2BufferAL & buffer, uint32_t stride ) throw( );

	// vkCmdFillBuffer writes one 32-bit value over a range, which covers the single-
	// component typed buffer these are used for. A buffer whose format has more than one
	// component would need the pattern repeated, and nothing asks for that yet -- so this
	// takes values[0] and says so rather than pretending to handle four.
	ALResult ClearUav( const Tr2BufferAL& buffer, const float values[4] ) throw( );
	ALResult ClearUav( const Tr2BufferAL& buffer, const uint32_t values[4] ) throw( );

	// A GPU copy ordered in the command buffer, as the buffers' own staging copies are
	// (Tr2BufferALVulkan.cpp RecordStagingCopyVulkan). Tr2SuballocatedBuffer::Expand needs it
	// to keep a grown buffer's contents.
	ALResult CopySubBuffer(
		Tr2BufferAL& dest,
		uint32_t destOffset,
		Tr2BufferAL& src,
		uint32_t offset,
		uint32_t length );

	ALResult SetTopology( Tr2RenderContextEnum::Topology topology ) throw( );
	ALResult SetVertexLayout( const Tr2VertexLayoutAL& layout ) throw( );
	ALResult SetShaderProgram( const Tr2ShaderProgramAL& shader ) throw( );

	ALResult ClearUav( const Tr2TextureAL& rt, uint32_t mip, const float values[4] ) throw( );
	ALResult ClearUav( const Tr2TextureAL& rt, uint32_t mip, const uint32_t values[4] ) throw( );

	// Upstream #90's direct binding model (Tr2ResourceBindingsVulkan). Resources are held by
	// register slot of the current program and written into descriptor set 1 when a draw or
	// dispatch commits them. There is no bindless path on this backend
	// (SupportsBindlessTextures() is false), so the heap views are E_INVALIDCALL, as on dx11.
	ALResult SetSrv( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2BufferAL& buffer ) throw();
	ALResult SetSrv( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2TextureAL& texture, Tr2RenderContextEnum::ColorSpace colorSpace = Tr2RenderContextEnum::COLOR_SPACE_LINEAR ) throw();
	ALResult SetUav( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2BufferAL& buffer ) throw();
	ALResult SetUav( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2TextureAL& texture, uint32_t mip = 0 ) throw();
	ALResult SetSrvHeapView( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex ) throw();
	ALResult SetUavHeapView( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex ) throw();
	ALResult SetSamplerHeapView( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex ) throw();
	ALResult SetSampler( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2SamplerStateAL& sampler ) throw();
	ALResult ResetResourceBindings() throw();

	// The direct model's CPU cost since the last call (sets and descriptors written, sets
	// reused, time spent writing), for M2's descriptor-overhead measurement.
	Tr2ResourceBindings::Stats TakeResourceBindingStatsVulkan() throw()
	{
		return m_bindings.TakeStats();
	}
	
	ALResult DrawIndexedPrimitive(
		uint32_t numVertices,
		uint32_t startIndex,
		uint32_t primitiveCount,
		uint32_t minimumIndex = 0 ) throw( );
	ALResult DrawPrimitive( uint32_t startVertex, uint32_t primitiveCount ) throw( );

	ALResult DrawIndexedInstanced(
		uint32_t numVertices,
		uint32_t startIndex,
		uint32_t primitiveCount,
		uint32_t numInstances ) throw( );

	// The direct forms. The overload above counts primitives and derives the index count
	// from the topology; these two take the counts the caller already has, which is what
	// Tr2RenderContext::RenderBatch and the DrawUP helper hand over. Every other backend
	// carries both, and on Vulkan they are the vkCmdDrawIndexed/vkCmdDraw argument lists
	// verbatim -- no derivation, so nothing to get wrong.
	ALResult DrawIndexedInstanced(
		uint32_t indexCountPerInstance,
		uint32_t instanceCount,
		uint32_t startIndexLocation,
		int32_t baseVertexLocation,
		uint32_t startInstanceLocation ) throw( );
	ALResult DrawInstanced(
		uint32_t vertexCountPerInstance,
		uint32_t instanceCount,
		uint32_t startVertexLocation,
		uint32_t startInstanceLocation ) throw( );

	ALResult DrawIndexedInstancedIndirect( Tr2BufferAL& params, uint32_t offset ) throw( );
	ALResult DrawInstancedIndirect( Tr2BufferAL& params, uint32_t offset ) throw( );

	// The DrawXxxUP family is a DX9 shape -- geometry passed by pointer with no buffer --
	// and Tr2DrawUPHelper already emulates it on top of SetStreamSource, SetIndices and
	// the ordinary draws, entirely in terms of the AL. dx12 uses the same helper, so
	// nothing here is Vulkan-specific and all three are one line.
	ALResult DrawIndexedPrimitiveUP(
		uint32_t numVertices,
		uint32_t primitiveCount,
		const uint32_t* indexData,
		const void* vertexStreamZeroData,
		uint32_t vertexStreamZeroStride ) throw( );

	ALResult DrawIndexedPrimitiveUP(
		uint32_t numVertices,
		uint32_t primitiveCount,
		const uint16_t* indexData,
		const void* vertexStreamZeroData,
		uint32_t vertexStreamZeroStride ) throw( );

	ALResult DrawPrimitiveUP(
		uint32_t primitiveCount,
		const void* vertexStreamZeroData,
		uint32_t VertexStreamZeroStride ) throw( );

	ALResult RunComputeShader( unsigned groupDimX, unsigned groupDimY, unsigned groupDimZ ) throw( );
	ALResult RunComputeShaderIndirect( Tr2BufferAL& indirectParams, unsigned offset ) throw( )
	{
		return E_NOTIMPL;
	}

	// vkCmdTraceRaysKHR, with the global inputs the engine bound after SetRtPipelineState
	// (SetConstants / SetSrv / SetUav / SetSampler on COMPUTE_SHADER) committed at the ray
	// tracing bind point against the pipeline's layout. Synchronized like RunComputeShader: any
	// open rendering scope ends, the bound images move to their layouts, and a barrier on each
	// side orders the trace against what came before and what reads it after. The bindings go
	// back to the shader program afterwards, as on DX12. E_FAIL without ray tracing.
	ALResult DispatchRays( Tr2RtPipelineStateAL& pipeline, Tr2RtShaderTableAL& shaderTable, const wchar_t* rayGenShader, uint32_t width, uint32_t height, uint32_t depth );

	// Upstream #123: select the ray tracing pipeline the following resource bindings are for,
	// as SetShaderProgram does for draws and dispatches -- the direct bindings take the
	// pipeline's global program (Tr2RtPipelineStateALVulkan). E_FAIL without ray tracing.
	ALResult SetRtPipelineState( Tr2RtPipelineStateAL& pipeline, const wchar_t* rayGenShader );

	ALResult SetRenderState( Tr2RenderContextEnum::RenderState state, uint32_t value ) throw( );
	ALResult SetRenderStates( const uint32_t* stateValuePairs, uint32_t count ) throw( );

	ALResult SetConstants(
		const Tr2ConstantBufferAL& buffer,
		Tr2RenderContextEnum::ShaderType constantType,
		uint32_t registerIndex,
		uint32_t unusedArgument = 0 ) throw( );

	ALResult SetDepthStencil( const Tr2TextureAL& depthStencil ) throw( );
	// Real, not the stub it was: with this set the depth attachment is bound in
	// DEPTH_STENCIL_READ_ONLY_OPTIMAL, which is what lets the same depth buffer be
	// sampled by the very draw that is depth-testing against it -- the only reason a
	// caller sets this.
	void SetReadOnlyDepth( bool enable ) throw( )
	{
		if( m_readOnlyDepth != enable )
		{
			m_readOnlyDepth = enable;
			m_dirtyPass = true;
		}
	}
	bool GetReadOnlyDepth() const
	{
		return m_readOnlyDepth;
	}
	ALResult SetRenderTarget( const Tr2TextureAL& renderTarget, uint32_t slot = 0, uint32_t slice = 0 ) throw();

	void RenderPassHint( const Tr2ColorAttachment& rt0, const Tr2DepthAttachment& depth );
	void RenderPassHint( const Tr2ColorAttachment& rt0, const Tr2ColorAttachment& rt1, const Tr2DepthAttachment& depth );

	static void DestroyMainThreadRenderContext()
	{

	}

	// Metal opens a render pass here, and so does this backend: with dynamic rendering a
	// Vulkan command buffer is always recording but a *rendering scope* is not, and only a
	// scope makes a vkCmdDraw legal. The comment this replaces said "every other backend has
	// an always-recording command list and there is nothing to do", which was true of dx11
	// and dx12 and never of Vulkan -- the step existed for Metal and quietly did nothing
	// here. Out-of-line because it calls SetPass (spec 5: the frame graph asks, getters
	// never drive -- GetNativeCommandBuffer also guarantees the scope, because a caller that
	// forgets the step is exactly who needs the guarantee).
	ALResult BeginRenderPass();

	ALResult Clear(
		uint32_t clearFlags,
		uint32_t color,
		float depth,
		uint32_t stencil = 0,
		uint32_t slot = 0 ) throw( );

	ALResult SetViewport( const Tr2Viewport& viewport ) throw( );
	ALResult GetViewport( Tr2Viewport& viewport ) throw( );

	// Save/restore of what is bound, nothing more -- the same shape as dx12's. Pop goes
	// back through SetRenderTarget rather than assigning m_boundRenderTargets directly,
	// so that the render pass source is marked dirty exactly as it would be on any other
	// rebind.
	ALResult PushRenderTarget( uint32_t slot = 0 ) throw( );
	ALResult PopRenderTarget( uint32_t slot = 0 ) throw( );
	ALResult PushDepthStencil() throw( );
	ALResult PopDepthStencil() throw( );

	ALResult GetRenderTargetSize( uint32_t& width, uint32_t& height, uint32_t slot = 0 ) throw( )
	{
		if( slot >= RENDER_TARGET_COUNT || !m_boundRenderTargets[slot].IsValid() )
		{
			return E_FAIL;
		}
		width = m_boundRenderTargets[slot].GetWidth();
		height = m_boundRenderTargets[slot].GetHeight();
		return S_OK;
	}

	Tr2RenderContextEnum::PixelFormat GetBackBufferFormat() const throw( )
	{
		return Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN;
	}
	
	static const uint32_t SHADER_TYPE_MASK = 
		( 1 << Tr2RenderContextEnum::VERTEX_SHADER ) |
		( 1 << Tr2RenderContextEnum::PIXEL_SHADER ) |
		( 1 << Tr2RenderContextEnum::COMPUTE_SHADER ) |
		( 1 << Tr2RenderContextEnum::GEOMETRY_SHADER ) |
		( 1 << Tr2RenderContextEnum::HULL_SHADER ) |
		( 1 << Tr2RenderContextEnum::DOMAIN_SHADER );

	// Debug helpers
	size_t GetStackSizeRT( uint32_t RT = 0 )	const { return 0; }
	size_t GetStackSizeDS()						const { return 0; }

	void	ResetCapturePlayback()
	{

	}

	// Set of variables that are the first thing we need in ApplyShadowState, keep them
	// close for the cache -- don't put renderstates, renderStateEmulation or m_esm
	// in between.

	void AddGpuMarker( const char* marker )
	{

	}
	void PushGpuMarker( const char* marker )
	{

	}

	void PopGpuMarker()
	{

	}
	ALResult GetGpuStateMarker( Tr2RenderContextEnum::RenderContextStatus& status, std::string& marker ) const
	{
		return E_NOTIMPL;
	}
	ALResult GetGpuPageFaultResource(
		Tr2RenderContextEnum::PixelFormat& format,
		uint64_t& size,
		uint32_t& width,
		uint32_t& height,
		uint32_t& depth,
		uint32_t& mips ) const
	{
		return E_NOTIMPL;
	}

	ALResult UseTextures( Tr2GpuUsage::Type usage, size_t count, Tr2TextureAL* textures );
    ALResult UseAccelerationStructure( Tr2RtTopLevelAccelerationStructureAL tlas );

	// The residency call for the bindless heap. There is no bindless heap on this backend
	// (see Tr2BindlessResourcesAL above), so there is nothing to make resident and S_OK is
	// the truthful answer -- the same answer dx11 gives, and for the same reason.
	ALResult UseResources( Tr2UseResourceDestination, Tr2GpuUsage::Type, const Tr2BindlessResourcesAL& )
	{
		return S_OK;
	}

	// Reported to the effect compiler as the BINDLESS_RENDERING option; false keeps the
	// shaders off the bindless path this backend cannot serve.
	bool SupportsBindlessTextures() const
	{
		return false;
	}

	// The native-handle accessors the Python exposure maps unconditionally, for hosting an
	// ImGui backend inside Trinity's frame. Two of the five DX12-shaped ones have a Vulkan
	// answer and now give it; the heaps and the command list do not exist here, and 0 is the
	// documented "not available" value -- exactly as on dx11, metal and the stub (spec D3: a
	// getter is named for what it returns).
	uint64_t GetNativeCommandList() const
	{
		return 0;
	}

	uint64_t GetNativeSrvHeap() const
	{
		return 0;
	}

	uint64_t GetNativeSamplerHeap() const
	{
		return 0;
	}

	// Out-of-line, for GetNativeBackBufferFormat's reason: they read the owner, which this
	// header cannot dereference.
	uint64_t GetNativeDevice() const;         // VkDevice
	uint64_t GetNativeCommandQueue() const;   // the graphics VkQueue

	// Vulkan-only, and 0 on every other backend. ImGui_ImplVulkan_InitInfo needs all three
	// beside the device and the queue, and none of them has a DX12 or Metal counterpart to
	// borrow a name from.
	uint64_t GetNativeInstance() const;       // VkInstance
	uint64_t GetNativePhysicalDevice() const; // VkPhysicalDevice
	uint64_t GetNativeQueueFamily() const;    // the graphics queue's family index

	// Metal's two names. The encoder never exists here.
	//
	// GetNativeCommandBuffer is NOT a read-only getter on this backend and is not const
	// (spec §7.4). Handing the recording buffer to something that will draw into it has two
	// consequences the AL has to own:
	//
	//   1. A rendering scope must be open. The AL opens one lazily -- SetPass does it, driven
	//      by m_dirtyPass -- so if the hosted UI is the first thing to draw after a Clear or
	//      a SetRenderTarget, its vkCmdDraw lands outside any scope. The validation layer
	//      says so at once, which is the good case; the bad case is a driver that tolerates
	//      it and a frame that differs between vendors.
	//   2. The AL's own pipeline and dynamic state are no longer what it believes. ImGui
	//      binds its own pipeline, viewport and scissor. Without marking both dirty the AL's
	//      next draw skips the rebind and renders with the UI's 1x1 scissor -- wrongly, and
	//      with ZERO validation errors, which is the failure class this codebase calls the
	//      green test that is the defect.
	//
	// Both are cheap and neither is optional. Re-opening the pass costs a store and a load on
	// a tiler; the attachments' loadOp/storeOp are LOAD/STORE, so nothing the UI drew is lost.
	uint64_t GetNativeCommandBuffer();

	uint64_t GetNativeRenderEncoder() const
	{
		return 0;
	}

	// The swapchain's VkFormat, or 0 (VK_FORMAT_UNDEFINED) with no device. Out-of-line for
	// dx12's reason: it reads the owner, which this header cannot dereference.
	uint64_t GetNativeBackBufferFormat() const;

private:
	ALResult SetPass();

	ALResult SetPipeline();
	ALResult CreatePipeline( VkPipeline& pipeline );
	// The device's pipeline for the current pipeline and attachment state, created and counted
	// when the device has none yet.
	// With g_bindingCacheVulkan on, `keyBuilt` says m_pipelineKey already holds the current key.
	ALResult FindOrCreatePipelineVulkan( VkPipeline& pipeline, bool keyBuilt = false );
	// SetPipeline in prepare-only mode: the pipeline is created if missing, and nothing is bound
	// or recorded.
	ALResult PreparePipelineVulkan();
	// Fills m_pipelineKey with the bytes that decide the graphics pipeline: the pipeline source
	// with the streams the vertex layout does not read zeroed, the attachments, and the sRGB
	// write mask.
	void BuildPipelineKeyVulkan();
	// Assigns `value` to a pipeline state field and marks the pipeline dirty when it differs,
	// or always with g_bindingCacheVulkan off.
	template <typename T>
	void SetPipelineFieldVulkan( T& field, T value )
	{
		if( !g_bindingCacheVulkan || !( field == value ) )
		{
			field = value;
			m_dirtyPso = true;
		}
	}

	// One bit per colour slot where sRGB write is on AND the bound texture can honour
	// it. SetPass picks the attachment view by it, CreatePipeline declares the
	// attachment format by it, and SetPipeline folds it into the pipeline key -- three
	// places that must agree, so it is one function.
	uint32_t SrgbWriteMaskVulkan() const;
	// Set 0 for `program`'s constant layout: the bound shader program's for draws and
	// dispatches, a ray tracing pipeline's global program for DispatchRays.
	ALResult BindConstantBuffers( VkPipelineBindPoint bindPoint, const TrinityALImpl::Tr2ShaderProgramAL* program );
	// The bindings back on the bound shader program, after a ray tracing pipeline had them.
	void RestoreProgramBindingsVulkan();

	// Four, matching Tr2VertexLayoutAL::m_streamRates. The two arrays are indexed by the
	// same stream number and CreatePipeline reads them together.
	static const uint32_t MAX_VERTEX_STREAMS = 4;

	struct PipelineSource
	{
		Tr2VertexLayoutAL m_layout;
		VkPrimitiveTopology m_topology;
		Tr2ShaderProgramAL m_shaderProgram;
		VkPipelineDepthStencilStateCreateInfo m_depthStencilState;
		VkPipelineRasterizationStateCreateInfo m_rasterizationState;

		VkPipelineColorBlendStateCreateInfo m_colorBlendState;
		VkPipelineColorBlendAttachmentState m_attachmentBlend[4];

		VkVertexInputBindingDescription m_streams[MAX_VERTEX_STREAMS];

		size_t GetHash() const;
	} m_pipelineSource;

	// What vkCmdBindVertexBuffers / vkCmdBindIndexBuffer were last given, and the buffer it
	// came from. A renaming Tr2BufferAL (Tr2BufferALVulkan.cpp) moves to a new slot -- or a
	// new allocation -- on every MapForWriting, and the effect state manager does not
	// re-apply a stream whose Tr2BufferAL handle has not changed, so SetPipeline compares
	// these against the buffer's current handle and offset and re-binds when they differ.
	// The shared_ptr keeps the implementation alive to be asked.
	struct BoundVertexStream
	{
		std::shared_ptr<TrinityALImpl::Tr2BufferAL> buffer;
		VkBuffer boundBuffer = VK_NULL_HANDLE;
		VkDeviceSize boundOffset = 0;
		uint32_t callerOffset = 0;
	};
	BoundVertexStream m_boundStreams[MAX_VERTEX_STREAMS];
	struct BoundIndexBuffer
	{
		std::shared_ptr<TrinityALImpl::Tr2BufferAL> buffer;
		VkBuffer boundBuffer = VK_NULL_HANDLE;
		VkDeviceSize boundOffset = 0;
		VkIndexType indexType = VK_INDEX_TYPE_UINT16;
	};
	BoundIndexBuffer m_boundIndices;
	void RebindMovedBuffersVulkan();

	// Still an array of VkAttachmentDescription even though no VkRenderPass is created
	// from it any more: the struct carries exactly the fields dynamic rendering needs
	// (format, samples, the four ops, the layouts), SetRenderTarget/SetDepthStencil
	// already fill it in, and its hash doubles as the attachment half of the pipeline
	// key. Slot 0 is the depth attachment, slots 1-4 the colour slots.
	struct RenderPassSource
	{
		VkAttachmentDescription m_rt[5]; //  0 - ds

		size_t GetHash() const;
	} m_renderPassSource;
	// BuildPipelineKeyVulkan's output, kept so a lookup allocates nothing.
	std::vector<uint8_t> m_pipelineKey;
	// The key of the graphics pipeline the command buffer has bound, with g_bindingCacheVulkan
	// on; empty when that is not known. A state that changes and changes back marks the
	// pipeline dirty without changing the key, and then the bound pipeline is kept.
	std::vector<uint8_t> m_boundPipelineKey;
	// The program and vertex layout the bound key names by address, held so that neither address
	// can be reused by another object while the key says it is bound.
	Tr2ShaderProgramAL m_boundPipelineProgram;
	Tr2VertexLayoutAL m_boundPipelineLayout;
	// Marks the pipeline dirty and the bound one unknown: something other than SetPipeline may
	// have bound another, or the command buffer is new.
	void ForgetBoundPipelineVulkan()
	{
		m_dirtyPso = true;
		m_boundPipelineKey.clear();
		m_boundPipelineProgram = Tr2ShaderProgramAL();
		m_boundPipelineLayout = Tr2VertexLayoutAL();
	}
	// The topology in the AL's own terms. m_pipelineSource.m_topology is the translated
	// VkPrimitiveTopology, and Tr2DrawUPHelper needs the untranslated one to work out how
	// many vertices a primitive count means.
	Tr2RenderContextEnum::Topology m_topology;
	TrinityALImpl::Tr2DrawUPHelper m_drawUPHelper;

	// Set once anything names an alpha blend factor or operation explicitly. Until then the
	// alpha channel follows the colour one, which is D3D9's rule and what the callers above
	// this layer expect.
	bool m_separateAlphaBlend;

	bool m_dirtyPso;
	bool m_dirtyPass;
	bool m_readOnlyDepth;

	// RS_SRGBWRITEENABLE. Which slots it actually takes effect on is a per-texture
	// question -- see SrgbWriteMaskVulkan.
	bool m_srgbWrite;
	std::pair<uint32_t, uint32_t> m_primitiveToVertexCount;

	Tr2ResourceBindings m_bindings;
	// The pipeline SetRtPipelineState gave the bindings, kept alive while they hold its global
	// program; null when they hold the shader program's. A pointer, so a render context that
	// never traces never constructs a pipeline wrapper.
	std::unique_ptr<Tr2RtPipelineStateAL> m_rtPipelineSource;

	// Constant-buffer bindings (descriptor set 0), keyed by binding number. Set
	// by SetConstants, written to a descriptor set and bound at SetPipeline time.
	// What SetConstants bound, per binding number, and what the current descriptor set was
	// last written with. The buffer is held live rather than as a VkBuffer handle because
	// its contents MOVE: every Lock takes a fresh slot (Tr2ConstantBufferALVulkan), so the
	// offset a descriptor has to carry is only known at bind time, and a slot that differs
	// from the one last written is what marks the set dirty.
	struct ConstantBinding
	{
		std::shared_ptr<TrinityALImpl::Tr2ConstantBufferAL> buffer;
		VkBuffer writtenBuffer = VK_NULL_HANDLE;
		VkDeviceSize writtenOffset = 0;
		VkDeviceSize writtenRange = 0;
	};
	std::map<uint32_t, ConstantBinding> m_constantBuffers;
	bool m_constantsDirty;
	// One constant descriptor pool's budget of sets: one per SetConstants (or per Lock of a
	// bound buffer) that changes something. 64 was enough while every object read the same
	// constants; with each object bound at its own slot the EVE scene needs a few hundred.
	static const uint32_t CONSTANT_SETS_PER_FRAME = 1024;

	// Constant descriptor pools per frame slot (Tr2PrimaryRenderContextAL::VIRTUAL_FRAMES, which
	// a static_assert there ties to this). A frame allocates only from its own slot's pools, and
	// BeginFrame resets that slot's pools right after waiting on the slot's fence, the one moment
	// nothing in flight can still name a set from them (VUID-vkResetDescriptorPool-descriptorPool-00313).
	// A slot whose pools run out gets one more, reset with the others from then on. One shared
	// pool, reset only once every frame that used it had rendered, was never reset with frames in
	// flight, and only survived by being thrown away and recreated on every program change.
public:
	static const uint32_t CONSTANT_POOL_SLOTS_VULKAN = 3;
private:
	// A constant set written from a slot's pools, and where its contents key is in the slot's
	// key store.
	struct CachedConstantSetVulkan
	{
		VkDescriptorSet set = VK_NULL_HANDLE;
		size_t keyOffset = 0;
		size_t keyLength = 0;
	};
	struct ConstantPoolSlotVulkan
	{
		std::vector<VkDescriptorPool> pools;
		size_t current = 0; // the pool new sets come from; earlier ones are full
		// The sets written from these pools since their reset, by contents (g_bindingCacheVulkan,
		// and always for a dynamic set 0).
		std::unordered_map<uint64_t, CachedConstantSetVulkan> sets;
		std::vector<uint64_t> keys;
	};
	ConstantPoolSlotVulkan m_constantPools[CONSTANT_POOL_SLOTS_VULKAN];
	// A set from the current slot's pools, against `layout`.
	ALResult AllocateConstantSetVulkan( VkDescriptorSetLayout layout, VkDescriptorSet& set );
	// One more constant descriptor pool, of CONSTANT_SETS_PER_FRAME sets, appended to `slot`.
	ALResult AddConstantPoolVulkan( ConstantPoolSlotVulkan& slot );
protected:
	// Gives every frame slot at least `pools` constant descriptor pools, so a frame that needs
	// that many does not create one while it records. Pools of a slot in flight are only added,
	// never reset, so this is safe while a frame records.
	ALResult ReserveConstantPoolsVulkan( uint32_t pools );
private:
	VkDescriptorSet m_constantSet;
	VkDescriptorSetLayout m_boundConstantLayout;
	// Set 0's writes for the bound program, kept between draws so writing a set allocates
	// nothing. The writes point into the buffer infos. m_constantKey is what identifies them:
	// the layout, then per binding its number, buffer, offset and range.
	std::vector<VkWriteDescriptorSet> m_constantWrites;
	std::vector<VkDescriptorBufferInfo> m_constantBufferInfos;
	std::vector<uint64_t> m_constantKey;
	// Fills the scratch writes and the key above for `program`'s constant bindings, for a set
	// not named yet, and records each binding's slot as written.
	void ResolveConstantSetVulkan( const TrinityALImpl::Tr2ShaderProgramAL& program, VkDescriptorSetLayout layout );
	// The same for a program whose set 0 is UNIFORM_BUFFER_DYNAMIC: every binding its layout
	// declares is written, a buffer from offset 0 over one slot's range, and a binding the caller
	// has not set gets the device's constant placeholder. The key is the layout, then per binding
	// its buffer and range; the slots are the dynamic offsets, which the key leaves out.
	void ResolveDynamicConstantSetVulkan( const TrinityALImpl::Tr2ShaderProgramAL& program, VkDescriptorSetLayout layout );
	// The dynamic offsets of `program`'s bindings in binding-number order, the order
	// vkCmdBindDescriptorSets takes them in: each set buffer's current slot, 0 for the placeholder.
	std::vector<uint32_t> m_constantDynamicOffsets;
	// A set of the recording slot written with the constants in m_constantKey, or VK_NULL_HANDLE.
	VkDescriptorSet FindCachedConstantSetVulkan( uint64_t keyHash ) const;

public:
	// If you need this, you're probably doing something wrong :P
	//Tr2TextureAL&			GetDefaultBackBuffer()
protected:
	static const uint32_t RENDER_TARGET_COUNT = 4;
	Tr2TextureAL m_boundRenderTargets[RENDER_TARGET_COUNT];
	// The array slice (cube face) SetRenderTarget named for each slot: the attachment view
	// and a target clear address that layer, as dx12's RTV and ClearRenderTargetView do.
	uint32_t m_boundRenderTargetSlices[RENDER_TARGET_COUNT] = {};
	std::vector<std::pair<Tr2TextureAL, uint32_t>> m_rtStack[RENDER_TARGET_COUNT];

	// Tracked even though binding one is still E_NOTIMPL, so that the push/pop pairing is
	// already correct when SetDepthStencil grows a real implementation.
	Tr2TextureAL m_boundDepthStencil;
	std::vector<Tr2TextureAL> m_dsStack;

	// The viewport last handed to SetViewport, in Trinity's coordinates: y down from the
	// top left, height positive. m_viewportSet distinguishes "the caller chose this" from
	// "nobody has asked", because the default has to track the render target's size and a
	// stored copy would go stale the moment the target changes.
	Tr2Viewport m_viewport;
	bool m_viewportSet;
	Tr2PrimaryRenderContextAL* m_owner;

	// True between vkCmdBeginRendering and vkCmdEndRendering. Dynamic rendering has no
	// handle to test the way the old VkRenderPass member doubled as one, so the state is
	// tracked explicitly.
	bool m_renderingActive;

	// SetPrepareOnlyVulkan.
	bool m_prepareOnly = false;

public:
	// Recycle the current frame slot's constant descriptor sets, and drop the bound one (it came
	// from another slot's pools, which a later BeginFrame resets while this frame may be in
	// flight). Only safe once the slot's fence has been waited on, which is why the primary
	// render context calls it from BeginFrame and nothing else calls it at all.
	void ResetConstantPoolVulkan();

	// Force the next draw to re-begin rendering. Needed when the images the attachments
	// referenced have been destroyed under it -- a swapchain rebuild is the only thing
	// that does that. With dynamic rendering nothing caches an image view between passes,
	// so all this has to do is mark the pass dirty; it exists as a named operation because
	// the rebuild's contract ("the next frame must not touch the old images") is easier to
	// see at the call site than a bare flag assignment.
	void InvalidateAttachmentsVulkan();

	// For a library that records its own commands into m_commandBuffer (Arm ASR). The caller ends
	// any open rendering scope first (EndRenderPassVulkan), hands each image over with
	// TransitionForExternalVulkan, records the library's commands, then reports the layout the
	// library left each image in with AdoptExternalLayoutVulkan and calls
	// InvalidateAfterExternalCommandsVulkan.
	// Moves the texture's current image to `layout` with a barrier and returns it.
	VkImage TransitionForExternalVulkan( const Tr2TextureAL& texture, VkImageLayout layout );
	// Records that the image is now in `layout`; records no barrier.
	void AdoptExternalLayoutVulkan( const Tr2TextureAL& texture, VkImageLayout layout );
	// The library bound its own pipelines, descriptor sets, viewport and scissor: the next draw
	// begins rendering again and binds all of trinity's.
	void InvalidateAfterExternalCommandsVulkan();

	// Close any rendering instance that is open, so that a command which is illegal
	// inside one can be recorded. vkCmdResetQueryPool is the case that needs it; the
	// clear path in Tr2RenderContextVulkan.cpp does the same thing inline for
	// vkCmdClearColorImage. Setting m_dirtyPass is what makes SetPipeline re-open the
	// pass before the next draw -- without it the draw records outside a pass and fails.
	//
	// On a tiler this is a resolve and a reload, so it is not free; it is here because
	// Vulkan 1.0 has no host-side vkResetQueryPool, which arrived in 1.2.
	//
	// Also closes an open acceleration structure build batch (m_asBatch): every command that is
	// not a build and is recorded outside a rendering scope calls this first, so it is the one
	// place that knows something other than a build came next.
	void EndRenderPassVulkan();

	// Acceleration structure builds recorded back to back share one "before" barrier
	// (RecordAccelerationStructureBuildVulkan, Tr2RtUtilitiesVulkan.cpp). Open from the first
	// build of a run until another command is recorded: EndRenderPassVulkan, the start of a
	// rendering scope and BeginFrame close it. Only ray tracing builds open it, so on a device
	// without the capability it is never open.
	struct AccelerationStructureBatchVulkan
	{
		bool open = false;
		// The scratch range the batch's builds have written since its last barrier, as device
		// addresses (one interval: the scratch arena hands out increasing ranges).
		VkDeviceAddress scratchLow = 0;
		VkDeviceAddress scratchHigh = 0;
		// The structures built since the last barrier, which a later build must not read
		// (a TLAS over them, or a refit of one) or write again without one.
		std::vector<VkAccelerationStructureKHR> written;
		// A TLAS was built since the last barrier. It read BLASes `written` does not name, so a
		// later build, which may rewrite one of them in place, waits for it.
		bool topLevelBuilt = false;
	};
	AccelerationStructureBatchVulkan m_asBatch;

	// Whether a dynamic rendering instance is open right now -- what EndRenderPassVulkan
	// would close. Tr2BufferAL asks, so the draw log can count the pass restarts its
	// synchronized copies cause.
	bool IsRenderingActiveVulkan() const { return m_renderingActive; }

	// Prepare-only mode, for creating pipelines ahead of their first real draw
	// (EveSpaceSceneRenderDriver.Prewarm). While it is on:
	// - draws create their graphics pipelines and dispatches their compute pipelines, against the
	//   formats and sample counts of the bound targets, exactly as a real draw keys them;
	// - nothing that renders is recorded: no rendering scope, clear, copy, resolve, mip generation,
	//   query, timer, draw, dispatch, ray trace or the barriers around them, and no external
	//   library gets the command buffer (GetNativeCommandBuffer returns 0);
	// - acceleration structure refits and top-level builds are not recorded and leave the
	//   structures as the last real frame built them;
	// - vertex and index buffer binds, resource uploads and the first build of a bottom-level
	//   acceleration structure still record. They are legal outside a rendering scope, their
	//   contents would be lost otherwise, and the effect state manager above the AL skips a bind it
	//   believes done.
	// Turning it on closes an open rendering scope. Turning it off marks the pass and the pipeline
	// dirty, so the next real draw begins rendering and binds its state. Main thread.
	void SetPrepareOnlyVulkan( bool prepareOnly );
	bool IsPrepareOnlyVulkan() const { return m_prepareOnly; }

	// TRINITY_DRAW_LOG=1 only: one draw's worth of the per-scene tally EndScene prints. A
	// member rather than free, so it can see whether a colour target is bound -- a draw with
	// none is the shape of a scene rendering into nothing, and telling that apart from a scene
	// issuing no draws at all is the whole point of the counter.
	void CountDrawForLogVulkan( uint64_t vertices );

	// SetRenderTarget and SetDepthStencil reopen the pass when the bound IMAGE changes, not
	// only when its attachment description does; this is the comparison they use.
	// SetRenderTarget also reopens it when the bound image stays and the slice changes.
	bool SameImageVulkan( const Tr2TextureAL& a, const Tr2TextureAL& b ) const;

	// SetRenderTarget and SetDepthStencil end here, as dx11 and dx12 do: the viewport becomes the
	// whole of render target 0, or of the depth buffer when no colour target is bound. Callers set
	// a smaller viewport after binding; the space driver's post-process relies on the reset when it
	// moves from the render-size scene targets to the display-size upscaled output.
	void ResetViewportToTargetsVulkan();

	VkCommandBuffer m_commandBuffer;

private:	

	Tr2RenderContextAL( const Tr2RenderContextAL& ) /* = delete */;
	Tr2RenderContextAL& operator=( const Tr2RenderContextAL& ) /* = delete */;

};

#endif
