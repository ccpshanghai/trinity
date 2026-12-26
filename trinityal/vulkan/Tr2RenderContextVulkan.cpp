// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "Tr2RenderContextVulkan.h"
#include "Tr2BufferALVulkan.h"
#include "Tr2ShaderProgramALVulkan.h"
#include "Tr2PrimaryRenderContextVulkan.h"
#include "Tr2VertexLayoutALVulkan.h"
#include "Tr2TextureALVulkan.h"
#include "Tr2ConstantBufferALVulkan.h"
#include "Tr2ShaderBindingABIVulkan.h"
#include "Tr2VideoAdapterInfoALVulkan.h"
#include "UtilitiesVulkan.h"
#include <algorithm>
#include "VkResult.h"
#include "ALLog.h"
#include "../ALTelemetry.h"
#include "../include/Tr2RtTopLevelAccelerationStructureAL.h"
#include "../include/Tr2RtShaderTableAL.h"
#include "Tr2RtPipelineStateALVulkan.h"
#include "Tr2RtShaderTableALVulkan.h"

bool g_gatherPipelineStatistics = false;

// The AL owns this counter on every backend -- dx11, dx12, metal and the stub all declare it
// in their render-context translation unit, while TriStepRenderFps.cpp and Tr2InstancedMesh.cpp
// say CCP_STATS_DECLARED_ELSEWHERE and read it. The engine does not link without a definition,
// so it is the AL's to provide. The draws below feed it: a declared counter nobody adds to
// reads a confident zero, which is worse than no counter at all.
CCP_STATS_DECLARE( vertexCount, "Trinity/AL/vertexCount", true, CST_COUNTER_HIGH, "Vertex count in DrawPrimitive calls." );
// The same name the other backends give their draw counter, so readers that look it up by name
// (TriStepRenderFps) find it here too. Indirect draws count once per call.
CCP_STATS_DECLARE( sceneDrawcallCount, "Trinity/AL/sceneDrawcallCount", true, CST_COUNTER_LOW, "Number of DrawPrimitive calls." );
CCP_STATS_DECLARE( pipelineLookups, "Trinity/AL/pipelineLookups", true, CST_COUNTER_LOW, "Graphics pipeline lookups (pipeline key hashed and searched) per frame." );
CCP_STATS_DECLARED_ELSEWHERE( descriptorSetsReused );
CCP_STATS_DECLARE( constantSetsAllocated, "Trinity/AL/constantSetsAllocated", true, CST_COUNTER_LOW, "Descriptor sets 0 (constant buffers) allocated per frame." );

// TRINITY_DRAW_LOG=1: one line per EndScene naming what was submitted since the last one.
//
// The stats counter above is the engine's own and is not reachable from Python, so a device run
// could say what was on the screen and not whether anything had been drawn -- which is the
// difference between "the scene issued no draws" and "the scene issued draws that produced
// nothing", and those want opposite investigations. Read once, because a getenv per frame is a
// getenv per frame; off unless asked for, because the answer is a line of log per scene.
namespace
{
bool DrawLogEnabled()
{
	return TrinityALImpl::DrawLogEnabledVulkan();
}

// TRINITY_CULL_OVERRIDE=none|front|back forces every pipeline's cull mode, ignoring what the
// engine asks for. It exists because face culling is the one stage that discards a whole scene
// with no error, no validation message and nothing a fragment-stage visualizer can show: the
// draws are issued, depth passes, and no triangle survives. Vulkan's clip space differs from
// D3D's in y and this backend answers that with a negative-height viewport, which also reverses
// the winding the rasterizer sees -- so cullMode and frontFace have to compose correctly, and
// every rendering test in this suite asks for CULLMODE_NONE and would pass either way.
// -1 means "leave it alone", which is the default.
int32_t CullOverride()
{
	static const int32_t mode = []{
		const char* value = getenv( "TRINITY_CULL_OVERRIDE" );
		if( !value )                          return int32_t( -1 );
		if( strcmp( value, "none" ) == 0 )    return int32_t( VK_CULL_MODE_NONE );
		if( strcmp( value, "front" ) == 0 )   return int32_t( VK_CULL_MODE_FRONT_BIT );
		if( strcmp( value, "back" ) == 0 )    return int32_t( VK_CULL_MODE_BACK_BIT );
		return int32_t( -1 );
	}();
	return mode;
}

// Not atomic: the render context these belong to is the one the frame is recorded on, and the
// numbers are a diagnostic rather than a measurement -- a torn count would still answer the
// question these exist to answer.
uint32_t g_drawLogDraws = 0;
uint64_t g_drawLogVertices = 0;
uint32_t g_drawLogWithoutTarget = 0;
uint32_t g_drawLogClears = 0;

// Which colour targets the draws went to, by extent. A scene that issues its draws against one
// size while the composite reads another is invisible for a reason no draw count can show, and
// the extent is the cheapest handle on target identity that survives a pooled texture being
// recycled. Eight is more than any frame here uses; a ninth is folded into the last.
struct DrawLogTarget
{
	VkImage image;
	VkCommandBuffer commandBuffer;
	const char* name;
	uint32_t width;
	uint32_t height;
	uint32_t draws;
};
DrawLogTarget g_drawLogTargets[16] = {};
uint32_t g_drawLogTargetCount = 0;

// Every SetRenderTarget( slot 0 ) the AL receives, by name, in order, deduplicated on repeats.
// Distinct from the targets list above, which only knows targets a draw reached: a target
// that is bound and never drawn into shows up here and not there, and that difference is
// the whole question when a composite goes missing.
std::string g_drawLogBinds;
uint32_t g_drawLogBindCount = 0;

// The depth state the colour draws ran under, and the value every depth clear asked for. EVE
// renders reversed-Z: the buffer is cleared to 0 and the comparison is GREATER_EQUAL. Get either
// half wrong and every scene draw fails depth while every screen-space pass, which disables the
// test outright, still works -- a whole-scene blackout that no draw count, no target extent and
// no fragment-stage visualizer can distinguish from a scene that draws nothing.
struct DrawLogDepth
{
	uint32_t test;
	uint32_t write;
	uint32_t compareOp;
	uint32_t cull;
	uint32_t blend;
	uint32_t mask;
	uint32_t draws;
};
DrawLogDepth g_drawLogDepth[8] = {};
uint32_t g_drawLogDepthCount = 0;
struct DrawLogDepthClear { float depth; const char* name; uint32_t width; uint32_t height; };
DrawLogDepthClear g_drawLogDepthClears[12] = {};
uint32_t g_drawLogDepthClearCount = 0;

void NoteDrawLogDepth( uint32_t test, uint32_t write, uint32_t compareOp, uint32_t cull,
					   uint32_t blend, uint32_t mask )
{
	for( uint32_t i = 0; i < g_drawLogDepthCount; ++i )
	{
		if( g_drawLogDepth[i].test == test && g_drawLogDepth[i].write == write
			&& g_drawLogDepth[i].compareOp == compareOp && g_drawLogDepth[i].cull == cull
			&& g_drawLogDepth[i].blend == blend && g_drawLogDepth[i].mask == mask )
		{
			++g_drawLogDepth[i].draws;
			return;
		}
	}
	if( g_drawLogDepthCount < 8 )
	{
		g_drawLogDepth[g_drawLogDepthCount++] = { test, write, compareOp, cull, blend, mask, 1 };
	}
}

// Keyed on the VkImage, not on the extent: a frame that renders its scene into one full-screen
// target and composites a different one of the same size is invisible, and an extent cannot tell
// those two apart. The handle is printed truncated because only its distinctness matters.
// Keyed on the image AND the command buffer the draw was recorded into. A draw that lands in
// the right image on a command buffer nobody submits -- or one submitted after the copy that
// reads the image -- counts like any other and paints nothing; the handle is how to tell.
void NoteDrawLogTarget( VkImage image, VkCommandBuffer commandBuffer, const char* name, uint32_t width, uint32_t height )
{
	for( uint32_t i = 0; i < g_drawLogTargetCount; ++i )
	{
		if( g_drawLogTargets[i].image == image && g_drawLogTargets[i].commandBuffer == commandBuffer )
		{
			++g_drawLogTargets[i].draws;
			return;
		}
	}
	if( g_drawLogTargetCount < 16 )
	{
		g_drawLogTargets[g_drawLogTargetCount++] = { image, commandBuffer, name, width, height, 1 };
	}
	else
	{
		++g_drawLogTargets[15].draws;
	}
}
}

namespace
{

	std::pair<uint32_t, uint32_t> s_primitiveToVertexCount[] = {
		std::make_pair( 0, 0 ),
		std::make_pair( 3, 0 ),
		std::make_pair( 1, 2 ),
		std::make_pair( 0, 0 ),
		std::make_pair( 2, 0 ),
		std::make_pair( 1, 1 ),
		std::make_pair( 1, 0 ),
	};

	// Trinity's viewport has y down from the top left; Vulkan's has y up, and this backend
	// flips it by giving the viewport a negative height and moving the origin to the bottom
	// edge -- which is what VK_KHR_MAINTENANCE1, in the device extension list, exists to
	// allow. One function because there are two places that need the flip and they must not
	// be able to disagree: SetPass, which opens a pass, and SetViewport, which changes the
	// dynamic state inside one already open.
	VkViewport FlippedViewport( float x, float y, float width, float height, float minZ, float maxZ )
	{
		VkViewport viewport = { x, y + height, width, -height, minZ, maxZ };
		return viewport;
	}

}

Tr2RenderContextAL::Tr2RenderContextAL() throw( )
	:m_dirtyPso( true ),
	m_dirtyPass( true ),
	m_owner( nullptr ),
	m_readOnlyDepth( false ),
	m_depthWriteRequested( false ),
	m_srgbWrite( false ),
	m_renderingActive( false ),
	m_commandBuffer( VK_NULL_HANDLE ),
	m_constantSet( VK_NULL_HANDLE ),
	m_constantSetFrame( 0 ),
	m_boundConstantLayout( VK_NULL_HANDLE ),
	m_constantsDirty( false ),
	m_primitiveToVertexCount( 0, 0 ),
	m_topology( Tr2RenderContextEnum::TOP_TRIANGLES ),
	m_separateAlphaBlend( false ),
	m_viewportSet( false )
{
	memset( &m_pipelineSource, 0, sizeof( m_pipelineSource ) );
	memset( &m_renderPassSource, 0, sizeof( m_renderPassSource ) );

	m_pipelineSource.m_depthStencilState.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
	// The memset above leaves depthCompareOp as VK_COMPARE_OP_NEVER, which discards every
	// fragment the moment depth testing is switched on. LESS_OR_EQUAL is what the D3D-
	// shaped AL above this defaults RS_ZFUNC to, so a caller that enables depth without
	// naming a function gets what it expects rather than a black screen.
	m_pipelineSource.m_depthStencilState.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
	m_pipelineSource.m_rasterizationState.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	m_pipelineSource.m_rasterizationState.lineWidth = 1;
	// Clockwise is the front face, because that is what the D3D-shaped AL above this means by
	// one: dx12 builds every pipeline from a rasterizer whose FrontCounterClockwise is FALSE
	// (PsoDescription.cpp s_defaultRasterizer), and *no render state on either backend ever
	// changes it* -- there is no RS_ for winding, so whatever is set here is what ships. The
	// memset above leaves VK_FRONT_FACE_COUNTER_CLOCKWISE, the opposite of it.
	//
	// What that cost, and why it was hard to see: RS_CULLMODE still arrived and was still
	// mapped correctly, so exactly one half of every mesh was culled -- the wrong half. A
	// closed mesh has the same silhouette whichever half survives, so the primitives cube
	// rendered at precisely the right size, place and perspective, matching the dx12 readback
	// in outline. Every visible face was a back face, its normal pointing away from the
	// camera, and SolidsWithZ shades with colour * saturate( dot( worldNormal, viewForward ) )
	// -- zero for all of them. A perfectly shaped black cube.
	//
	// CLOCKWISE is the value that reproduces dx12, verified against its readback rather than
	// reasoned about: this backend also flips the viewport in y (FlippedViewport), which
	// reverses the winding the rasterizer sees, so the two conventions compose and arguing
	// from either one alone gets the answer wrong half the time.
	m_pipelineSource.m_rasterizationState.frontFace = VK_FRONT_FACE_CLOCKWISE;

	VkPipelineColorBlendAttachmentState defaultAttachment = {
		VK_FALSE,                                                     // VkBool32                                       blendEnable
		VK_BLEND_FACTOR_ONE,                                          // VkBlendFactor                                  srcColorBlendFactor
		VK_BLEND_FACTOR_ZERO,                                         // VkBlendFactor                                  dstColorBlendFactor
		VK_BLEND_OP_ADD,                                              // VkBlendOp                                      colorBlendOp
		VK_BLEND_FACTOR_ONE,                                          // VkBlendFactor                                  srcAlphaBlendFactor
		VK_BLEND_FACTOR_ZERO,                                         // VkBlendFactor                                  dstAlphaBlendFactor
		VK_BLEND_OP_ADD,                                              // VkBlendOp                                      alphaBlendOp
		VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |         // VkColorComponentFlags                          colorWriteMask
		VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT
	};

	for( uint32_t i = 0; i < _countof( m_pipelineSource.m_attachmentBlend ); ++i )
	{
		m_pipelineSource.m_attachmentBlend[i] = defaultAttachment;
	}

	VkPipelineColorBlendStateCreateInfo defaultColorBlend = {
		VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,     // VkStructureType                                sType
		nullptr,                                                      // const void                                    *pNext
		0,                                                            // VkPipelineColorBlendStateCreateFlags           flags
		VK_FALSE,                                                     // VkBool32                                       logicOpEnable
		VK_LOGIC_OP_COPY,                                             // VkLogicOp                                      logicOp
		1,                                                            // uint32_t                                       attachmentCount
		m_pipelineSource.m_attachmentBlend,                                // const VkPipelineColorBlendAttachmentState     *pAttachments
		{ 0.0f, 0.0f, 0.0f, 0.0f }                                    // float                                          blendConstants[4]
	};
	m_pipelineSource.m_colorBlendState = defaultColorBlend;

}

Tr2RenderContextAL::~Tr2RenderContextAL() throw( )
{
	Destroy();
}

void Tr2RenderContextAL::Destroy() throw( )
{
	// Release device resources held by this render context while the device is
	// still live. m_pipelineSource.m_shaderProgram is a member destroyed by the
	// base-class destructor, which runs after Tr2PrimaryRenderContextAL::Destroy()
	// has already vkDestroyDevice'd -- and Tr2ShaderAL::Destroy() destroys its
	// VkShaderModule directly against m_owner->m_device, so leaving the program
	// for the destructor means destroying the module against a null device.
	// The bindings first: they hold references to textures and buffers and a raw pointer to
	// the program below, and their descriptor pools are device objects -- all of it has to go
	// while the device and the program are live, for the reason above.
	m_bindings.Discard();
	if( m_owner )
	{
		m_bindings.Release( *m_owner );
	}
	m_rtPipelineSource.reset();
	m_asBatch = AccelerationStructureBatchVulkan();
	ForgetBoundPipelineVulkan();
	m_pipelineSource.m_shaderProgram = Tr2ShaderProgramAL();
	m_drawUPHelper.Destroy();

	// The bound attachments and the push/pop stacks hold texture references too, and for
	// the same reason they have to be let go here rather than in the destructor. A test
	// that fails between SetDepthStencil and PopDepthStencil -- an ASSERT returning early
	// is enough -- leaves its depth buffer bound to a render context that outlives it, and
	// four of those turned up at vkDestroyDevice as twelve leaked objects the moment
	// binding a depth stencil started working.
	for( uint32_t i = 0; i < RENDER_TARGET_COUNT; ++i )
	{
		m_boundRenderTargets[i] = Tr2TextureAL();
		m_boundRenderTargetSlices[i] = 0;
		m_rtStack[i].clear();
	}
	m_boundDepthStencil = Tr2TextureAL();
	m_dsStack.clear();

	// The remembered vertex and index bindings are the same kind of reference, and are let go
	// here for the same reason: each holds a shared_ptr to a Tr2BufferAL implementation, and a
	// stream still bound when the context goes down would have that buffer's Destroy() run from
	// the base-class destructor -- after this class has drained pendingDestroys and called
	// vkDestroyDevice. Its DestroyLaterVulkan then queues onto a list nothing will drain again,
	// so the buffer and its memory turn up at vkDestroyDevice as VUID-vkDestroyDevice-device-05137.
	// One bound stream is one leaked VkBuffer and one leaked VkDeviceMemory.
	for( uint32_t stream = 0; stream < MAX_VERTEX_STREAMS; ++stream )
	{
		m_boundStreams[stream] = BoundVertexStream();
	}
	m_boundIndices = BoundIndexBuffer();

	if( m_owner )
	{
		m_constantPools.Release( *m_owner );
	}
	m_constantSet = VK_NULL_HANDLE;
	m_constantSetFrame = 0;
	m_boundConstantLayout = VK_NULL_HANDLE;
	m_constantBuffers.clear();
	m_constantsDirty = false;
}

bool Tr2RenderContextAL::IsValid() const throw( )
{
	return m_owner != nullptr;
}

ALResult Tr2RenderContextAL::BeginScene() throw( )
{
	return S_OK;
}

ALResult Tr2RenderContextAL::EndScene()
{
	if( DrawLogEnabled() )
	{
		if( m_owner )
		{
			TrinityALImpl::ReadPendingProbeVulkan( *m_owner );
		}
		std::string targets;
		for( uint32_t i = 0; i < g_drawLogTargetCount; ++i )
		{
			char one[128];
			// The pool's name where there is one, the handle's low bits where there is not (the
			// back buffer and anything created outside the pool). Both stay distinct per image.
			const char* name = g_drawLogTargets[i].name;
			if( name && name[0] )
			{
				snprintf( one, sizeof( one ), "%s%s@%ux%u/cb%04x:%u", targets.empty() ? "" : " ",
						  name, g_drawLogTargets[i].width, g_drawLogTargets[i].height,
						  unsigned( uintptr_t( g_drawLogTargets[i].commandBuffer ) & 0xffffu ),
						  g_drawLogTargets[i].draws );
			}
			else
			{
				snprintf( one, sizeof( one ), "%s%ux%u#%04x/cb%04x:%u", targets.empty() ? "" : " ",
						  g_drawLogTargets[i].width, g_drawLogTargets[i].height,
						  unsigned( uintptr_t( g_drawLogTargets[i].image ) & 0xffffu ),
						  unsigned( uintptr_t( g_drawLogTargets[i].commandBuffer ) & 0xffffu ),
						  g_drawLogTargets[i].draws );
			}
			targets += one;
		}
		std::string depths;
		for( uint32_t i = 0; i < g_drawLogDepthCount; ++i )
		{
			char one[80];
			snprintf( one, sizeof( one ), "%stest%u/write%u/op%u/cull%u/blend%u/mask%x:%u",
					  depths.empty() ? "" : " ",
					  g_drawLogDepth[i].test, g_drawLogDepth[i].write, g_drawLogDepth[i].compareOp,
					  g_drawLogDepth[i].cull, g_drawLogDepth[i].blend, g_drawLogDepth[i].mask,
					  g_drawLogDepth[i].draws );
			depths += one;
		}
		std::string depthClears;
		for( uint32_t i = 0; i < g_drawLogDepthClearCount; ++i )
		{
			char one[128];
			const char* name = g_drawLogDepthClears[i].name;
			snprintf( one, sizeof( one ), "%s%.3f@%s%s%ux%u", depthClears.empty() ? "" : " ",
					  g_drawLogDepthClears[i].depth, name ? name : "", ( name && name[0] ) ? "/" : "",
					  g_drawLogDepthClears[i].width, g_drawLogDepthClears[i].height );
			depthClears += one;
		}
		uint32_t syncMaps = 0, syncMapPassBreaks = 0;
		uint64_t syncMapBytes = 0;
		TrinityALImpl::TakeSyncMapStatsVulkan( syncMaps, syncMapBytes, syncMapPassBreaks );
		CCP_LOG( "draws: %u draw(s), %u dispatch(es), %llu vertices, %u clear(s), %u draw(s) with no colour target bound; "
				 "targets %s; depth %s; depth clears %s; sync maps %u (%llu bytes, %u closed an open pass)",
				 g_drawLogDraws, TrinityALImpl::TakeDispatchCountVulkan(), (unsigned long long)g_drawLogVertices, g_drawLogClears, g_drawLogWithoutTarget,
				 targets.empty() ? "(none)" : targets.c_str(),
				 depths.empty() ? "(none)" : depths.c_str(),
				 depthClears.empty() ? "(none)" : depthClears.c_str(),
				 syncMaps, (unsigned long long)syncMapBytes, syncMapPassBreaks );
		// Its own line: logcat truncates long lines, and the END of this sequence -- where a
		// composite binds the back buffer, or fails to -- is the part worth reading.
		CCP_LOG( "binds(%u) on cb%04x: %s", g_drawLogBindCount, unsigned( uintptr_t( m_commandBuffer ) & 0xffffu ),
				 g_drawLogBinds.empty() ? "(none)" : g_drawLogBinds.c_str() );
		g_drawLogBinds.clear();
		g_drawLogBindCount = 0;
		g_drawLogDraws = 0;
		g_drawLogVertices = 0;
		g_drawLogWithoutTarget = 0;
		g_drawLogClears = 0;
		g_drawLogTargetCount = 0;
		g_drawLogDepthCount = 0;
		g_drawLogDepthClearCount = 0;
	}
	return S_OK;
}

void Tr2RenderContextAL::CountDrawForLogVulkan( uint64_t vertices )
{
	if( !DrawLogEnabled() )
	{
		return;
	}
	++g_drawLogDraws;
	g_drawLogVertices += vertices;
	if( !m_boundRenderTargets[0].IsValid() )
	{
		++g_drawLogWithoutTarget;
		return;
	}
	NoteDrawLogTarget( m_boundRenderTargets[0].m_texture->GetImageVulkan(), m_commandBuffer,
					   m_boundRenderTargets[0].m_texture->GetName(),
					   m_boundRenderTargets[0].GetWidth(), m_boundRenderTargets[0].GetHeight() );
	NoteDrawLogDepth( m_pipelineSource.m_depthStencilState.depthTestEnable,
					  m_pipelineSource.m_depthStencilState.depthWriteEnable,
					  uint32_t( m_pipelineSource.m_depthStencilState.depthCompareOp ),
					  uint32_t( m_pipelineSource.m_rasterizationState.cullMode ),
					  uint32_t( m_pipelineSource.m_attachmentBlend[0].blendEnable ),
					  uint32_t( m_pipelineSource.m_attachmentBlend[0].colorWriteMask ) );
}

ALResult Tr2RenderContextAL::Clear(
	uint32_t clearFlags,
	uint32_t color,
	float depth,
	uint32_t stencil,
	uint32_t slot ) throw( )
{
	if( m_prepareOnly )
	{
		return S_OK;
	}
	if( m_owner )
	{
		// Records into the frame: see Tr2PrimaryRenderContextAL::m_frameRecordedWork.
		m_owner->NoteFrameWorkVulkan( __FUNCTION__ );
	}
	if( DrawLogEnabled() )
	{
		++g_drawLogClears;
		if( ( clearFlags & Tr2RenderContextEnum::CLEARFLAGS_ZBUFFER )
			&& g_drawLogDepthClearCount < 12 )
		{
			g_drawLogDepthClears[g_drawLogDepthClearCount++] = {
				depth,
				m_boundDepthStencil.IsValid() ? m_boundDepthStencil.m_texture->GetName() : "",
				m_boundDepthStencil.IsValid() ? m_boundDepthStencil.GetWidth() : 0,
				m_boundDepthStencil.IsValid() ? m_boundDepthStencil.GetHeight() : 0 };
		}
	}
	if( clearFlags & Tr2RenderContextEnum::CLEARFLAGS_TARGET )
	{
		if( m_boundRenderTargets[slot].IsValid() )
		{
			float f = 1.0f / 255.0f;
			VkClearColorValue clearColor = {
				{
					f * (float)(uint8_t)( color >> 16 ),
					f * (float)(uint8_t)( color >> 8 ),
					f * (float)(uint8_t)( color >> 0 ),
					f * (float)(uint8_t)( color >> 24 )
				} 
			};

			// vkCmdClearColorImage is a transfer command, so it needs the image in a
			// transfer layout and needs to be outside any render pass. The barrier that
			// used to be spelled out here assumed the image was in
			// COLOR_ATTACHMENT_OPTIMAL, which was only true if a pass had just been open;
			// the tracker knows where it actually is.
			EndRenderPassVulkan();
			m_boundRenderTargets[slot].m_texture->TransitionForTransferWriteVulkan( m_commandBuffer, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL );

			// Only the bound slice: a cube face render clears its own face.
			VkImageSubresourceRange subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, m_boundRenderTargetSlices[slot], 1 };
			vkCmdClearColorImage( m_commandBuffer, m_boundRenderTargets[slot].m_texture->GetImageVulkan(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &clearColor, 1, &subresourceRange );

			m_dirtyPass = true;
		}
		else
		{
			return E_INVALIDCALL;
		}
	}
	if( clearFlags & ( Tr2RenderContextEnum::CLEARFLAGS_ZBUFFER | Tr2RenderContextEnum::CLEARFLAGS_STENCIL ) )
	{
		if( !m_boundDepthStencil.IsValid() )
		{
			return E_INVALIDCALL;
		}

		// One vkCmdClearDepthStencilImage for both flags rather than two calls: the aspect
		// mask is what selects them, and clearing the same image twice in a row is a
		// write-after-write hazard the sync validator would rightly complain about.
		//
		// The requested aspects are intersected with what the format actually has, because
		// asking to clear the stencil of a depth-only image is a VUID, and callers pass
		// CLEARFLAGS_ZBUFFER | CLEARFLAGS_STENCIL habitually.
		const VkImageAspectFlags available = TrinityALImpl::GetAspectMaskVulkan( m_boundDepthStencil.m_texture->m_format );
		VkImageAspectFlags aspect = 0;
		if( clearFlags & Tr2RenderContextEnum::CLEARFLAGS_ZBUFFER )
		{
			aspect |= VK_IMAGE_ASPECT_DEPTH_BIT;
		}
		if( clearFlags & Tr2RenderContextEnum::CLEARFLAGS_STENCIL )
		{
			aspect |= VK_IMAGE_ASPECT_STENCIL_BIT;
		}
		aspect &= available;
		if( aspect == 0 )
		{
			return E_INVALIDARG;
		}

		EndRenderPassVulkan();
		m_boundDepthStencil.m_texture->TransitionForTransferWriteVulkan( m_commandBuffer, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL );

		VkClearDepthStencilValue clearValue = { depth, stencil };
		VkImageSubresourceRange subresourceRange = { aspect, 0, 1, 0, 1 };
		vkCmdClearDepthStencilImage( m_commandBuffer, m_boundDepthStencil.m_texture->GetImageVulkan(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &clearValue, 1, &subresourceRange );

		m_dirtyPass = true;
	}

	return S_OK;
}

ALResult Tr2RenderContextAL::SetStreamSource( uint32_t stream, const Tr2BufferAL & buffer, uint32_t offset, uint32_t stride ) throw( )
{
	VkDeviceSize deviceOffset = offset;
	if( !buffer.IsValid() )
	{
		auto buf = m_owner->GetZeroBufferVulkan();
		vkCmdBindVertexBuffers( m_commandBuffer, stream, 1, &buf, &deviceOffset );
		m_boundStreams[stream] = BoundVertexStream();
		return S_OK;
	}
	// The stride is part of the pipeline: a stream bound with another stride needs another one.
	SetPipelineFieldVulkan( m_pipelineSource.m_streams[stream].stride, stride );
	// Plus the slot the buffer's contents are in now -- 0 for a buffer that does not rename.
	deviceOffset += buffer.m_buffer->GetOffsetVulkan();
	vkCmdBindVertexBuffers( m_commandBuffer, stream, 1, &buffer.m_buffer->m_buffer, &deviceOffset );
	m_boundStreams[stream].buffer = buffer.m_buffer;
	m_boundStreams[stream].boundBuffer = buffer.m_buffer->m_buffer;
	m_boundStreams[stream].boundOffset = deviceOffset;
	m_boundStreams[stream].callerOffset = offset;
	return S_OK;
}

ALResult Tr2RenderContextAL::SetIndices( const Tr2BufferAL & buffer ) throw( )
{
	return SetIndices( buffer, buffer.IsValid() ? buffer.GetDesc().stride : 2u );
}

// The caller-supplied-stride form. The overload above reads the stride out of the buffer
// description; Tr2EffectStateManager tracks index stride separately and passes it, which
// matters for a buffer bound with a stride other than the one it was created with.
ALResult Tr2RenderContextAL::SetIndices( const Tr2BufferAL & buffer, uint32_t stride ) throw( )
{
	if( !buffer.IsValid() )
	{
		vkCmdBindIndexBuffer( m_commandBuffer, m_owner->GetZeroBufferVulkan(), 0, VK_INDEX_TYPE_UINT16 );
		m_boundIndices = BoundIndexBuffer();
		return S_OK;
	}
	const VkIndexType indexType = stride == 2 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
	const VkDeviceSize deviceOffset = buffer.m_buffer->GetOffsetVulkan();
	vkCmdBindIndexBuffer( m_commandBuffer, buffer.m_buffer->m_buffer, deviceOffset, indexType );
	m_boundIndices.buffer = buffer.m_buffer;
	m_boundIndices.boundBuffer = buffer.m_buffer->m_buffer;
	m_boundIndices.boundOffset = deviceOffset;
	m_boundIndices.indexType = indexType;
	return S_OK;
}

void Tr2RenderContextAL::RebindMovedBuffersVulkan()
{
	for( uint32_t stream = 0; stream < MAX_VERTEX_STREAMS; ++stream )
	{
		BoundVertexStream& bound = m_boundStreams[stream];
		if( !bound.buffer || !bound.buffer->IsValid() )
		{
			continue;
		}
		const VkBuffer now = bound.buffer->GetBufferVulkan();
		const VkDeviceSize offset = bound.buffer->GetOffsetVulkan() + bound.callerOffset;
		if( now != bound.boundBuffer || offset != bound.boundOffset )
		{
			vkCmdBindVertexBuffers( m_commandBuffer, stream, 1, &now, &offset );
			bound.boundBuffer = now;
			bound.boundOffset = offset;
		}
	}
	BoundIndexBuffer& indices = m_boundIndices;
	if( indices.buffer && indices.buffer->IsValid() )
	{
		const VkBuffer now = indices.buffer->GetBufferVulkan();
		const VkDeviceSize offset = indices.buffer->GetOffsetVulkan();
		if( now != indices.boundBuffer || offset != indices.boundOffset )
		{
			vkCmdBindIndexBuffer( m_commandBuffer, now, offset, indices.indexType );
			indices.boundBuffer = now;
			indices.boundOffset = offset;
		}
	}
}


ALResult Tr2RenderContextAL::SetVertexLayout( const Tr2VertexLayoutAL& layout ) throw( )
{
	if( !( m_pipelineSource.m_layout == layout ) )
	{
		m_pipelineSource.m_layout = layout;
		m_dirtyPso = true;
	}
	return S_OK;
}

namespace
{
	VkPrimitiveTopology s_topologyMap[] = {
		VK_PRIMITIVE_TOPOLOGY_MAX_ENUM,
		VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
		VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,
		VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN,
		VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
		VK_PRIMITIVE_TOPOLOGY_LINE_STRIP,
		VK_PRIMITIVE_TOPOLOGY_POINT_LIST,
	};
}

ALResult Tr2RenderContextAL::SetTopology( Tr2RenderContextEnum::Topology topology ) throw( )
{
	m_topology = topology;
	auto top = s_topologyMap[topology];
	if( top != m_pipelineSource.m_topology )
	{
		m_primitiveToVertexCount = s_primitiveToVertexCount[topology];
		m_pipelineSource.m_topology = top;
		m_dirtyPso = true;
	}
	return S_OK;
}

ALResult Tr2RenderContextAL::SetShaderProgram( const Tr2ShaderProgramAL& shader ) throw( )
{
	// The bindings are slots of the program's register map; a different program drops them.
	// First, while m_pipelineSource still holds the old program: dropping its slots reads its
	// register map, and the assignment below may release the last reference to it.
	m_bindings.SetProgram( shader.IsValid() ? shader.TrinityALImpl_GetObject() : nullptr );
	if( m_rtPipelineSource )
	{
		// The bindings held a ray tracing pipeline's global program until the line above.
		m_rtPipelineSource.reset();
	}
	if( !( m_pipelineSource.m_shaderProgram == shader ) )
	{
		// The constant descriptor set was allocated against the old program's layout, which
		// is destroyed when the program is released (and the driver may reuse the
		// handle). Invalidate it so the next bind allocates against the new program's
		// layout rather than comparing stale layout handles. Only the set: the pools are
		// not tied to a layout and stay (m_constantPools).
		m_constantSet = VK_NULL_HANDLE;
		m_boundConstantLayout = VK_NULL_HANDLE;
		m_constantsDirty = true;

		m_pipelineSource.m_shaderProgram = shader;
		m_dirtyPso = true;
	}
	return S_OK;
}

ALResult Tr2RenderContextAL::SetSrv( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2BufferAL& buffer ) throw()
{
	return m_bindings.SetSrv( stage, registerIndex, buffer );
}

ALResult Tr2RenderContextAL::SetSrv( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2TextureAL& texture, Tr2RenderContextEnum::ColorSpace colorSpace ) throw()
{
	return m_bindings.SetSrv( stage, registerIndex, texture, colorSpace );
}

ALResult Tr2RenderContextAL::SetUav( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2BufferAL& buffer ) throw()
{
	return m_bindings.SetUav( stage, registerIndex, buffer );
}

ALResult Tr2RenderContextAL::SetUav( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2TextureAL& texture, uint32_t mip ) throw()
{
	return m_bindings.SetUav( stage, registerIndex, texture, mip );
}

ALResult Tr2RenderContextAL::SetSrvHeapView( Tr2RenderContextEnum::ShaderType, uint32_t ) throw()
{
	return E_INVALIDCALL;
}

ALResult Tr2RenderContextAL::SetUavHeapView( Tr2RenderContextEnum::ShaderType, uint32_t ) throw()
{
	return E_INVALIDCALL;
}

ALResult Tr2RenderContextAL::SetSamplerHeapView( Tr2RenderContextEnum::ShaderType, uint32_t ) throw()
{
	return E_INVALIDCALL;
}

ALResult Tr2RenderContextAL::SetSampler( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2SamplerStateAL& sampler ) throw()
{
	return m_bindings.SetSampler( stage, registerIndex, sampler );
}

ALResult Tr2RenderContextAL::ResetResourceBindings() throw()
{
	return m_bindings.Reset();
}

ALResult Tr2RenderContextAL::SetConstants( const Tr2ConstantBufferAL& buffer, Tr2RenderContextEnum::ShaderType constantType, uint32_t registerIndex, uint32_t ) throw( )
{
	if( !m_owner )
	{
		return E_INVALIDCALL;
	}

	const uint32_t binding = Tr2VulkanBindingABI::BindingNumber( Tr2ShaderRegisterAL::CONSTANT_BUFFER, registerIndex, constantType );

	if( !buffer.IsValid() )
	{
		if( m_constantBuffers.erase( binding ) || !g_bindingCacheVulkan )
		{
			m_constantsDirty = true;
		}
		return S_OK;
	}
	ConstantBinding& bound = m_constantBuffers[binding];
	if( g_bindingCacheVulkan && bound.buffer == buffer.m_buffer )
	{
		return S_OK;
	}
	bound.buffer = buffer.m_buffer;
	// With the binding cache on, BindConstantBuffers compares where the contents are with what the
	// set names, so another buffer in the same block of constant memory needs no other set.
	if( !g_bindingCacheVulkan )
	{
		m_constantsDirty = true;
	}
	return S_OK;
}


namespace
{
	// Tr2RenderContextEnum::BlendMode is D3D9's D3DBLEND, numbered from 1. dx12 stores it
	// into D3D12_BLEND unchanged because the two enumerations happen to agree;
	// VkBlendFactor does not agree with either, so it needs a real table. Index 0 is unused
	// and maps to ZERO so that a zero-initialised state is at least defined.
	const VkBlendFactor s_blendFactorMap[] = {
		VK_BLEND_FACTOR_ZERO,                        // (unused, BlendMode starts at 1)
		VK_BLEND_FACTOR_ZERO,                        // BM_ZERO
		VK_BLEND_FACTOR_ONE,                         // BM_ONE
		VK_BLEND_FACTOR_SRC_COLOR,                   // BM_SRCCOLOR
		VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,         // BM_INVSRCCOLOR
		VK_BLEND_FACTOR_SRC_ALPHA,                   // BM_SRCALPHA
		VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,         // BM_INVSRCALPHA
		VK_BLEND_FACTOR_DST_ALPHA,                   // BM_DESTALPHA
		VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,         // BM_INVDESTALPHA
		VK_BLEND_FACTOR_DST_COLOR,                   // BM_DESTCOLOR
		VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR,         // BM_INVDESTCOLOR
		VK_BLEND_FACTOR_SRC_ALPHA_SATURATE,          // BM_SRCALPHASAT
		VK_BLEND_FACTOR_SRC_ALPHA,                   // BM_BOTHSRCALPHA, a D3D9 legacy pair
		VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,         // BM_BOTHINVSRCALPHA, likewise
		VK_BLEND_FACTOR_CONSTANT_COLOR,              // BM_BLENDFACTOR
		VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR     // BM_INVBLENDFACTOR
	};

	// What a colour factor becomes when it is applied to the alpha channel. D3D9 derives
	// the alpha factors from the colour ones unless separate alpha blending is switched
	// on, and dx12 does the same remap in GetPipelineState; this is that table, in
	// VkBlendFactor terms.
	VkBlendFactor AlphaFactorFor( VkBlendFactor colorFactor )
	{
		switch( colorFactor )
		{
		case VK_BLEND_FACTOR_SRC_COLOR:               return VK_BLEND_FACTOR_SRC_ALPHA;
		case VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR:     return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		case VK_BLEND_FACTOR_DST_COLOR:               return VK_BLEND_FACTOR_DST_ALPHA;
		case VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR:     return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
		case VK_BLEND_FACTOR_CONSTANT_COLOR:          return VK_BLEND_FACTOR_CONSTANT_ALPHA;
		case VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR:return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
		default:                                      return colorFactor;
		}
	}

	// BO_DISABLE is 0 and has no Vulkan equivalent -- disabling is blendEnable, not an
	// operation -- so it maps to ADD, which is what a disabled attachment ignores anyway.
	const VkBlendOp s_blendOpMap[] = {
		VK_BLEND_OP_ADD,                             // BO_DISABLE
		VK_BLEND_OP_ADD,                             // BO_ADD
		VK_BLEND_OP_SUBTRACT,                        // BO_SUBTRACT
		VK_BLEND_OP_REVERSE_SUBTRACT,                // BO_REVSUBTRACT
		VK_BLEND_OP_MIN,                             // BO_MIN
		VK_BLEND_OP_MAX                              // BO_MAX
	};
}

ALResult Tr2RenderContextAL::SetRenderState( Tr2RenderContextEnum::RenderState state, uint32_t value ) throw( )
{
	switch( state )
	{
	case Tr2RenderContextEnum::RS_ZENABLE:
		SetPipelineFieldVulkan( m_pipelineSource.m_depthStencilState.depthTestEnable, VkBool32( value != 0 ) );
		return S_OK;
	case Tr2RenderContextEnum::RS_ZWRITEENABLE:
		m_depthWriteRequested = value != 0;
		SetPipelineFieldVulkan( m_pipelineSource.m_depthStencilState.depthWriteEnable, VkBool32( m_depthWriteRequested && !m_readOnlyDepth ) );
		return S_OK;
	case Tr2RenderContextEnum::RS_ZFUNC:
		// Tr2RenderContextEnum's comparisons are the D3D ones, numbered from 1;
		// VkCompareOp is the same order numbered from 0. Same off-by-one the cullMode
		// case above relies on.
		if( value < Tr2RenderContextEnum::CMP_NEVER || value > Tr2RenderContextEnum::CMP_ALWAYS )
		{
			return E_INVALIDARG;
		}
		SetPipelineFieldVulkan( m_pipelineSource.m_depthStencilState.depthCompareOp, VkCompareOp( value - 1 ) );
		return S_OK;
	case Tr2RenderContextEnum::RS_CULLMODE:
		SetPipelineFieldVulkan( m_pipelineSource.m_rasterizationState.cullMode,
			CullOverride() >= 0 ? VkCullModeFlags( CullOverride() ) : VkCullModeFlags( value - 1 ) );
		return S_OK;
	case Tr2RenderContextEnum::RS_ALPHABLENDENABLE:
		for( uint32_t i = 0; i < RENDER_TARGET_COUNT; ++i )
		{
			SetPipelineFieldVulkan( m_pipelineSource.m_attachmentBlend[i].blendEnable, VkBool32( value != 0 ) );
		}
		return S_OK;

	// The blend factors and the operation apply to every attachment, which is what
	// RS_ALPHABLENDENABLE above already assumes. Per-attachment blending would need the
	// RS_COLORWRITEENABLE1..3 family, and nothing asks for it yet.
	case Tr2RenderContextEnum::RS_SRCBLEND:
	case Tr2RenderContextEnum::RS_DESTBLEND:
	case Tr2RenderContextEnum::RS_SRCBLENDALPHA:
	case Tr2RenderContextEnum::RS_DESTBLENDALPHA:
	{
		if( value >= _countof( s_blendFactorMap ) )
		{
			return E_INVALIDARG;
		}
		const VkBlendFactor factor = s_blendFactorMap[value];
		const bool isAlphaState = ( state == Tr2RenderContextEnum::RS_SRCBLENDALPHA ) ||
								  ( state == Tr2RenderContextEnum::RS_DESTBLENDALPHA );
		const bool isSource = ( state == Tr2RenderContextEnum::RS_SRCBLEND ) ||
							  ( state == Tr2RenderContextEnum::RS_SRCBLENDALPHA );
		if( isAlphaState )
		{
			// An explicit alpha factor means the caller wants the two channels to differ,
			// so stop deriving one from the other. dx12 tracks the same thing.
			m_separateAlphaBlend = true;
		}
		for( uint32_t i = 0; i < RENDER_TARGET_COUNT; ++i )
		{
			VkPipelineColorBlendAttachmentState& blend = m_pipelineSource.m_attachmentBlend[i];
			if( isAlphaState )
			{
				SetPipelineFieldVulkan( isSource ? blend.srcAlphaBlendFactor : blend.dstAlphaBlendFactor, factor );
			}
			else
			{
				SetPipelineFieldVulkan( isSource ? blend.srcColorBlendFactor : blend.dstColorBlendFactor, factor );
				if( !m_separateAlphaBlend )
				{
					SetPipelineFieldVulkan( isSource ? blend.srcAlphaBlendFactor : blend.dstAlphaBlendFactor, AlphaFactorFor( factor ) );
				}
			}
		}
		return S_OK;
	}

	case Tr2RenderContextEnum::RS_BLENDOP:
	case Tr2RenderContextEnum::RS_BLENDOPALPHA:
	{
		if( value >= _countof( s_blendOpMap ) )
		{
			return E_INVALIDARG;
		}
		const VkBlendOp op = s_blendOpMap[value];
		const bool isAlphaState = ( state == Tr2RenderContextEnum::RS_BLENDOPALPHA );
		for( uint32_t i = 0; i < RENDER_TARGET_COUNT; ++i )
		{
			VkPipelineColorBlendAttachmentState& blend = m_pipelineSource.m_attachmentBlend[i];
			if( isAlphaState )
			{
				SetPipelineFieldVulkan( blend.alphaBlendOp, op );
			}
			else
			{
				SetPipelineFieldVulkan( blend.colorBlendOp, op );
				if( !m_separateAlphaBlend )
				{
					SetPipelineFieldVulkan( blend.alphaBlendOp, op );
				}
			}
		}
		return S_OK;
	}

	case Tr2RenderContextEnum::RS_COLORWRITEENABLE:
		// D3D's channel bits are R=1, G=2, B=4, A=8, and VkColorComponentFlagBits uses the
		// same values, so the mask carries over unchanged. dx12 masks with 0xf for the same
		// reason.
		for( uint32_t i = 0; i < RENDER_TARGET_COUNT; ++i )
		{
			SetPipelineFieldVulkan( m_pipelineSource.m_attachmentBlend[i].colorWriteMask, VkColorComponentFlags( value & 0xf ) );
		}
		return S_OK;
	case Tr2RenderContextEnum::RS_SRGBWRITEENABLE:
		// Honest degradation, not a stub (section 24e): without
		// VK_KHR_swapchain_mutable_format the default back buffer has no sRGB view to
		// write through, and there is no second implementation to fall back to.
		if( value != 0 && ( !m_owner || !m_owner->m_swapChainMutableFormat ) )
		{
			return E_NOTIMPL;
		}
		if( m_srgbWrite != ( value != 0 ) )
		{
			m_srgbWrite = value != 0;
			m_dirtyPass = true;
			m_dirtyPso = true;
		}
		return S_OK;
	default:
		return E_NOTIMPL;
	}
}

uint32_t Tr2RenderContextAL::SrgbWriteMaskVulkan() const
{
	if( !m_srgbWrite )
	{
		return 0;
	}
	uint32_t mask = 0;
	for( uint32_t i = 0; i < RENDER_TARGET_COUNT; ++i )
	{
		if( m_boundRenderTargets[i].IsValid() && m_boundRenderTargets[i].m_texture->HasSrgbAttachmentViewVulkan() )
		{
			mask |= 1u << i;
		}
	}
	return mask;
}

ALResult Tr2RenderContextAL::SetRenderStates( const uint32_t* stateValuePairs, uint32_t count ) throw( )
{
	// Two locals, deliberately. Both increments used to sit in one call as
	// `SetRenderState( RenderState( *p++ ), *p++ )`, and the order in which a function's
	// arguments are evaluated is unspecified -- MSVC evaluates right to left, so every
	// pair arrived with the state and the value swapped. Rendering.CanUseViewport failed
	// on E_NOTIMPL for a state it had not asked for, while the same two states set
	// individually worked. dx12's version has always used locals.
	while( count-- )
	{
		const uint32_t state = *stateValuePairs++;
		const uint32_t value = *stateValuePairs++;
		// Deliberately not FORWARD_HR, and dx12 is the reference for that: its SetRenderStates
		// calls SetRenderState and discards the result. A state block is applied best-effort, so
		// one state this backend has no case for must not drop the states after it. It used to,
		// and the cost was the whole primitives frame. SolidsWithZ sends CULLMODE FILLMODE
		// ALPHABLENDENABLE ALPHATESTENABLE ZENABLE ZWRITEENABLE ZFUNC COLORWRITEENABLE DEPTHBIAS
		// SLOPESCALEDEPTHBIAS SEPARATEALPHABLENDENABLE; FILLMODE is the second entry and is
		// E_NOTIMPL here, so the nine after it never arrived. ZFUNC was among them -- the
		// inverted-depth override had just mapped it to GREATEREQUAL -- so the pipeline kept its
		// LESS_OR_EQUAL default and every fragment failed against a depth buffer cleared to the
		// reversed-Z far plane of 0. A blank frame, from a state nobody asked about.
		//
		// Five states in that one block are still E_NOTIMPL here: FILLMODE, ALPHATESTENABLE,
		// DEPTHBIAS, SLOPESCALEDEPTHBIAS and SEPARATEALPHABLENDENABLE. Each is asked for with the
		// value this backend already defaults to, which is why skipping them is right and not
		// merely survivable. Implementing them is AL work, and it is not what this fixes.
		SetRenderState( Tr2RenderContextEnum::RenderState( state ), value );
	}
	return S_OK;
}

// Whether two bindings name the same image. The Tr2TextureAL wrapper's own equality is not
// enough for the back buffer: it is one wrapper over several swap-chain images, and
// GetImageVulkan() follows the acquired index, so a new frame's image reads as new here. A
// member because m_texture is private to the wrapper and this class is its friend.
bool Tr2RenderContextAL::SameImageVulkan( const Tr2TextureAL& a, const Tr2TextureAL& b ) const
{
	if( a.IsValid() != b.IsValid() )
	{
		return false;
	}
	return !a.IsValid() || a.m_texture->GetImageVulkan() == b.m_texture->GetImageVulkan();
}

ALResult Tr2RenderContextAL::SetRenderTarget( const Tr2TextureAL& renderTarget, uint32_t slot, uint32_t slice ) throw()
{
	// The slice becomes the base array layer of the attachment view and of a target clear, so
	// it must name a layer the image has. A cube has six. A 3D image has one layer: it is
	// created without 2D_ARRAY_COMPATIBLE, so its depth slices cannot be bound here the way
	// dx11 and dx12 bind them through FirstWSlice. A refused slice leaves the binding as it was.
	if( renderTarget.IsValid() )
	{
		if( renderTarget.GetType() == Tr2RenderContextEnum::TEX_TYPE_3D && slice > 0 )
		{
			static bool logged = false;
			if( !logged )
			{
				logged = true;
				CCP_AL_LOGERR( "Tr2RenderContextAL::SetRenderTarget: slice %u of a 3D texture refused; a depth slice cannot be a render target on Vulkan", slice );
			}
			return E_INVALIDARG;
		}
		if( slice >= renderTarget.GetArraySize() )
		{
			static bool logged = false;
			if( !logged )
			{
				logged = true;
				CCP_AL_LOGERR( "Tr2RenderContextAL::SetRenderTarget: slice %u refused; the texture has %u layers", slice, renderTarget.GetArraySize() );
			}
			return E_INVALIDARG;
		}
	}
	const uint32_t boundSlice = renderTarget.IsValid() ? slice : 0;

	// The pass has to reopen when the IMAGE changes, or the slice, not only when its
	// description does. The description below carries format, sample count, load/store ops
	// and layouts, and two render targets of one format are byte-identical in it -- so a
	// rebind from one to the other used to leave the pass open on the first, and every draw
	// meant for the second landed on the first. Tr2PostProcessRenderer builds "Final Result"
	// in the back buffer's own format, tonemaps into it, then binds the back buffer and
	// draws it across: that draw went into Final Result, and an EVE scene of 43 draws a
	// frame put nothing on the swap chain. dx12 compares the texture itself here
	// (Tr2RenderContextDx12.cpp:985); this is that comparison, on the image rather than the
	// wrapper for the back buffer's sake.
	if( !SameImageVulkan( renderTarget, m_boundRenderTargets[slot] ) || boundSlice != m_boundRenderTargetSlices[slot] )
	{
		m_dirtyPass = true;
	}
	if( DrawLogEnabled() && slot == 0 )
	{
		const char* name = renderTarget.IsValid() ? renderTarget.m_texture->GetName() : "(null)";
		if( !name || !name[0] ) name = "(unnamed)";
		if( g_drawLogBinds.size() < 2500 )
		{
			g_drawLogBinds += g_drawLogBinds.empty() ? "" : " > ";
			g_drawLogBinds += name;
		}
		++g_drawLogBindCount;
	}
	m_boundRenderTargets[slot] = renderTarget;
	m_boundRenderTargetSlices[slot] = boundSlice;

	if( renderTarget.IsValid() )
	{
		VkAttachmentDescription attachment = {
			0,
			renderTarget.m_texture->m_format,
			VkSampleCountFlagBits( renderTarget.GetMsaaDesc().samples ),
			VK_ATTACHMENT_LOAD_OP_LOAD,
			VK_ATTACHMENT_STORE_OP_STORE,
			VK_ATTACHMENT_LOAD_OP_DONT_CARE,
			VK_ATTACHMENT_STORE_OP_DONT_CARE,
			// COLOR_ATTACHMENT_OPTIMAL both ends. It used to be UNDEFINED in and
			// TRANSFER_DST_OPTIMAL out, which was wrong twice: an initialLayout of
			// UNDEFINED discards the contents the LOAD_OP_LOAD above is asking to keep
			// (VUID-VkAttachmentDescription-format-06699), and a finalLayout of
			// TRANSFER_DST_OPTIMAL left every render target resting in a transfer layout,
			// so sampling one contradicted its own descriptor
			// (VUID-vkCmdDraw-imageLayout-00344). SetPass now transitions the attachment
			// into this layout before the pass opens, so declaring it is truthful.
			VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		};
		if( memcmp( &m_renderPassSource.m_rt[slot + 1], &attachment, sizeof( attachment ) ) != 0 )
		{
			m_renderPassSource.m_rt[slot + 1] = attachment;
			m_dirtyPass = true;
		}
	}
	else
	{
		VkAttachmentDescription attachment = {
			0,
			VK_FORMAT_UNDEFINED,
			VK_SAMPLE_COUNT_1_BIT,
			VK_ATTACHMENT_LOAD_OP_LOAD,
			VK_ATTACHMENT_STORE_OP_STORE,
			VK_ATTACHMENT_LOAD_OP_DONT_CARE,
			VK_ATTACHMENT_STORE_OP_DONT_CARE,
			VK_IMAGE_LAYOUT_UNDEFINED,
			VK_IMAGE_LAYOUT_UNDEFINED,
		};
		if( memcmp( &m_renderPassSource.m_rt[slot + 1], &attachment, sizeof( attachment ) ) != 0 )
		{
			m_renderPassSource.m_rt[slot + 1] = attachment;
			m_dirtyPass = true;
		}
	}
	ResetViewportToTargetsVulkan();
	return S_OK;
}

ALResult Tr2RenderContextAL::SetDepthStencil( const Tr2TextureAL& depthStencil ) throw()
{
	// Same rule as SetRenderTarget, for the same reason: two depth buffers of one format
	// have the same description, and a pass left open on the old one tests and writes depth
	// against a buffer the caller has moved away from.
	if( !SameImageVulkan( depthStencil, m_boundDepthStencil ) )
	{
		m_dirtyPass = true;
	}
	m_boundDepthStencil = depthStencil;

	// Slot 0 of the render pass source is the depth attachment; CreateRenderPass has
	// always read it that way and nothing ever wrote it, which is why binding a depth
	// buffer was E_NOTIMPL rather than wrong.
	VkAttachmentDescription attachment = {};
	if( depthStencil.IsValid() )
	{
		attachment.format = depthStencil.m_texture->m_format;
		attachment.samples = VkSampleCountFlagBits( depthStencil.GetMsaaDesc().samples );
		attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
		attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		// Spelled out rather than left DONT_CARE: for a combined format the stencil ops
		// are what govern the stencil aspect, and DONT_CARE there would discard it on
		// every pass while the depth aspect survived.
		attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
		attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
		attachment.initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		attachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	}
	else
	{
		attachment.format = VK_FORMAT_UNDEFINED;
		attachment.samples = VK_SAMPLE_COUNT_1_BIT;
		attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		attachment.finalLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	}

	if( memcmp( &m_renderPassSource.m_rt[0], &attachment, sizeof( attachment ) ) != 0 )
	{
		m_renderPassSource.m_rt[0] = attachment;
		m_dirtyPass = true;
	}
	ResetViewportToTargetsVulkan();
	return S_OK;
}

void Tr2RenderContextAL::ResetViewportToTargetsVulkan()
{
	if( m_boundRenderTargets[0].IsValid() )
	{
		SetViewport( Tr2Viewport( m_boundRenderTargets[0].GetWidth(), m_boundRenderTargets[0].GetHeight() ) );
	}
	else if( m_boundDepthStencil.IsValid() )
	{
		SetViewport( Tr2Viewport( m_boundDepthStencil.GetWidth(), m_boundDepthStencil.GetHeight() ) );
	}
}

ALResult Tr2RenderContextAL::PushRenderTarget( uint32_t slot ) throw()
{
	if( slot >= RENDER_TARGET_COUNT )
	{
		return E_INVALIDARG;
	}
	m_rtStack[slot].push_back( { m_boundRenderTargets[slot], m_boundRenderTargetSlices[slot] } );
	return S_OK;
}

ALResult Tr2RenderContextAL::PopRenderTarget( uint32_t slot ) throw()
{
	if( slot >= RENDER_TARGET_COUNT )
	{
		return E_INVALIDARG;
	}
	if( m_rtStack[slot].empty() )
	{
		return E_INVALIDCALL;
	}
	auto [rt, slice] = m_rtStack[slot].back();
	m_rtStack[slot].pop_back();
	return SetRenderTarget( rt, slot, slice );
}

ALResult Tr2RenderContextAL::PushDepthStencil() throw()
{
	m_dsStack.push_back( m_boundDepthStencil );
	return S_OK;
}

ALResult Tr2RenderContextAL::PopDepthStencil() throw()
{
	if( m_dsStack.empty() )
	{
		return E_INVALIDCALL;
	}
	Tr2TextureAL ds = m_dsStack.back();
	m_dsStack.pop_back();
	return SetDepthStencil( ds );
}

ALResult Tr2RenderContextAL::SetViewport( const Tr2Viewport& viewport ) throw()
{
	m_viewport = viewport;

	// A degenerate rectangle is not a viewport. TriDevice::Render pushes mViewport on every
	// frame (TriDevice.cpp:1165), and mViewport is 0x0 for the whole life of a device created
	// as CreateWindowedDevice( hwnd, 0, 0 ) -- "render to the entire window area" -- because
	// mWidth/mHeight are set from the *arguments* (TriDevice.cpp:286) and nothing back-fills
	// them from the swap chain. DX11 and DX12 hand that straight to the API, which accepts a
	// zero-extent viewport and simply draws nothing; Vulkan rejects it outright
	// (VUID-VkViewport-width-01770). So it is read here as "no viewport chosen", which is the
	// state the context starts in and whose fallback is the whole render target.
	m_viewportSet = viewport.m_width > 0.0f && viewport.m_height > 0.0f;

	// Recorded here *as well as* in SetPass, and that is not a duplicate. The viewport is
	// dynamic state, so a change made while a pass is open has to be recorded into that pass:
	// SetPass returns early when !m_dirtyPass, so without this the value the pass opened with
	// stands for every draw inside it. That is what the primitives sample hit -- the pass
	// opened with the 0x0 viewport above, Tr2EffectStateManager set the real one immediately
	// afterwards, and nothing ever reached the command buffer. Keeping it in SetPass too is
	// what survives a pass restart, which the clear path and the query pools both cause.
	if( m_renderingActive && m_viewportSet )
	{
		VkViewport vp = FlippedViewport( m_viewport.m_x, m_viewport.m_y, m_viewport.m_width,
			m_viewport.m_height, m_viewport.m_minZ, m_viewport.m_maxZ );
		vkCmdSetViewport( m_commandBuffer, 0, 1, &vp );
	}
	return S_OK;
}

ALResult Tr2RenderContextAL::GetViewport( Tr2Viewport& viewport ) throw()
{
	if( m_viewportSet )
	{
		viewport = m_viewport;
		return S_OK;
	}

	// Nobody has set one, so report the default: the whole of render target 0. Returning a
	// stored copy instead would be wrong the moment the render target changed size.
	if( !m_boundRenderTargets[0].IsValid() )
	{
		return E_FAIL;
	}
	viewport = Tr2Viewport( m_boundRenderTargets[0].GetWidth(), m_boundRenderTargets[0].GetHeight() );
	return S_OK;
}

ALResult Tr2RenderContextAL::DrawIndexedPrimitive(
	uint32_t numVertices,
	uint32_t startIndex,
	uint32_t primitiveCount,
	uint32_t minimumIndex ) throw( )
{
	SetPipeline();
	if( m_prepareOnly )
	{
		return S_OK;
	}

	auto vc = m_primitiveToVertexCount.first * primitiveCount + m_primitiveToVertexCount.second;
	CCP_STATS_ADD( vertexCount, vc );
	CCP_STATS_INC( sceneDrawcallCount );
	CountDrawForLogVulkan( vc );

	// startIndex is firstIndex and minimumIndex is vertexOffset. Both were passed as zero here,
	// which drew the first primitiveCount triangles of whatever the index buffer begins with.
	// dx12 spells the mapping out -- DrawIndexedInstanced( vc, 1, startIndex, minimumIndex, 0 )
	// -- and dx11 names its fourth parameter baseVertexLocation outright, which is what
	// minimumIndex is for despite the name it inherited from D3D9.
	//
	// This is only reachable through a suballocated buffer: TriGeometryRes::Draw binds the whole
	// shared buffer through ApplyStreamSource and expresses the allocation's place in it as
	// startIndex (indices.GetStartIndex() + area.m_firstIndex). Until READ | WRITE stopped being
	// rejected there was no shared buffer, so nothing ever arrived here with a startIndex to
	// drop -- the zeros were harmless for exactly as long as the buffer was impossible.
	//
	// numVertices is deliberately unused, as it is on dx11 and dx12: it is D3D9's NumVertices
	// hint and Vulkan has nowhere to put it.
	vkCmdDrawIndexed( m_commandBuffer, vc, 1, startIndex, int32_t( minimumIndex ), 0 );
	return S_OK;
}

ALResult Tr2RenderContextAL::DrawPrimitive( uint32_t startVertex, uint32_t primitiveCount ) throw( )
{
	SetPipeline();
	if( m_prepareOnly )
	{
		return S_OK;
	}

	auto vc = m_primitiveToVertexCount.first * primitiveCount + m_primitiveToVertexCount.second;
	CCP_STATS_ADD( vertexCount, vc );
	CCP_STATS_INC( sceneDrawcallCount );
	CountDrawForLogVulkan( vc );

	// firstVertex, for the same reason as startIndex above; dx12 passes it to DrawInstanced.
	vkCmdDraw( m_commandBuffer, vc, 1, startVertex, 0 );
	return S_OK;
}

ALResult Tr2RenderContextAL::DrawIndexedInstanced(
	uint32_t numVertices,
	uint32_t startIndex,
	uint32_t primitiveCount,
	uint32_t numInstances ) throw( )
{
	SetPipeline();
	if( m_prepareOnly )
	{
		return S_OK;
	}

	auto vc = m_primitiveToVertexCount.first * primitiveCount + m_primitiveToVertexCount.second;
	CCP_STATS_ADD( vertexCount, vc * numInstances );
	CCP_STATS_INC( sceneDrawcallCount );
	CountDrawForLogVulkan( vc * numInstances );

	vkCmdDrawIndexed(
		m_commandBuffer,
		vc,
		numInstances,
		startIndex,
		0,
		0 );
	return S_OK;
}

ALResult Tr2RenderContextAL::DrawIndexedInstanced(
	uint32_t indexCountPerInstance,
	uint32_t instanceCount,
	uint32_t startIndexLocation,
	int32_t baseVertexLocation,
	uint32_t startInstanceLocation ) throw( )
{
	SetPipeline();
	if( m_prepareOnly )
	{
		return S_OK;
	}

	CCP_STATS_ADD( vertexCount, indexCountPerInstance * instanceCount );
	CCP_STATS_INC( sceneDrawcallCount );
	CountDrawForLogVulkan( uint64_t( indexCountPerInstance ) * instanceCount );

	vkCmdDrawIndexed(
		m_commandBuffer,
		indexCountPerInstance,
		instanceCount,
		startIndexLocation,
		baseVertexLocation,
		startInstanceLocation );
	return S_OK;
}

ALResult Tr2RenderContextAL::DrawInstanced(
	uint32_t vertexCountPerInstance,
	uint32_t instanceCount,
	uint32_t startVertexLocation,
	uint32_t startInstanceLocation ) throw( )
{
	SetPipeline();
	if( m_prepareOnly )
	{
		return S_OK;
	}

	CCP_STATS_ADD( vertexCount, vertexCountPerInstance * instanceCount );
	CCP_STATS_INC( sceneDrawcallCount );
	CountDrawForLogVulkan( uint64_t( vertexCountPerInstance ) * instanceCount );

	vkCmdDraw(
		m_commandBuffer,
		vertexCountPerInstance,
		instanceCount,
		startVertexLocation,
		startInstanceLocation );
	return S_OK;
}

ALResult Tr2RenderContextAL::DrawInstancedIndirect( Tr2BufferAL& params, uint32_t offset ) throw( )
{
	if( !params.IsValid() )
	{
		return E_INVALIDARG;
	}
	SetPipeline();
	if( m_prepareOnly )
	{
		return S_OK;
	}

	// drawCount 1, so the stride is never read; passing 0 for it is the documented way of
	// saying so rather than an oversight.
	CCP_STATS_INC( sceneDrawcallCount );
	vkCmdDrawIndirect( m_commandBuffer, params.m_buffer->GetBufferVulkan(), offset, 1, 0 );
	return S_OK;
}

ALResult Tr2RenderContextAL::DrawIndexedInstancedIndirect( Tr2BufferAL& params, uint32_t offset ) throw( )
{
	if( !params.IsValid() )
	{
		return E_INVALIDARG;
	}
	SetPipeline();
	if( m_prepareOnly )
	{
		return S_OK;
	}

	CCP_STATS_INC( sceneDrawcallCount );
	vkCmdDrawIndexedIndirect( m_commandBuffer, params.m_buffer->GetBufferVulkan(), offset, 1, 0 );
	return S_OK;
}

ALResult Tr2RenderContextAL::DrawIndexedPrimitiveUP(
	uint32_t numVertices,
	uint32_t primitiveCount,
	const uint32_t* indexData,
	const void* vertexStreamZeroData,
	uint32_t vertexStreamZeroStride ) throw( )
{
	return m_drawUPHelper.DrawIndexedPrimitiveUP( m_topology, numVertices, primitiveCount, indexData, vertexStreamZeroData, vertexStreamZeroStride, *this, *m_owner );
}

ALResult Tr2RenderContextAL::DrawIndexedPrimitiveUP(
	uint32_t numVertices,
	uint32_t primitiveCount,
	const uint16_t* indexData,
	const void* vertexStreamZeroData,
	uint32_t vertexStreamZeroStride ) throw( )
{
	return m_drawUPHelper.DrawIndexedPrimitiveUP( m_topology, numVertices, primitiveCount, indexData, vertexStreamZeroData, vertexStreamZeroStride, *this, *m_owner );
}

ALResult Tr2RenderContextAL::DrawPrimitiveUP(
	uint32_t primitiveCount,
	const void* vertexStreamZeroData,
	uint32_t VertexStreamZeroStride ) throw( )
{
	return m_drawUPHelper.DrawPrimitiveUP( m_topology, primitiveCount, vertexStreamZeroData, VertexStreamZeroStride, *this, *m_owner );
}

namespace
{
	// A UAV is bound to its descriptor as VK_IMAGE_LAYOUT_GENERAL, and GENERAL is one of
	// the layouts vkCmdClearColorImage accepts, so clearing there avoids a transition out
	// and straight back again for an image that is about to be written by a shader.
	const VkImageLayout UAV_CLEAR_LAYOUT = VK_IMAGE_LAYOUT_GENERAL;
}

ALResult Tr2RenderContextAL::ClearUav( const Tr2TextureAL& rt, uint32_t mip, const float values[4] ) throw( )
{
	if( !rt.IsValid() )
	{
		return E_INVALIDARG;
	}
	if( m_prepareOnly )
	{
		return S_OK;
	}
	if( m_owner )
	{
		// Records into the frame: see Tr2PrimaryRenderContextAL::m_frameRecordedWork.
		m_owner->NoteFrameWorkVulkan( __FUNCTION__ );
	}
	VkClearColorValue clearColor;
	memcpy( clearColor.float32, values, sizeof( clearColor.float32 ) );

	EndRenderPassVulkan();
	rt.m_texture->TransitionForTransferWriteVulkan( m_commandBuffer, UAV_CLEAR_LAYOUT );

	VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, mip, 1, 0, VK_REMAINING_ARRAY_LAYERS };
	vkCmdClearColorImage( m_commandBuffer, rt.m_texture->GetImageVulkan(), UAV_CLEAR_LAYOUT, &clearColor, 1, &range );
	return S_OK;
}

ALResult Tr2RenderContextAL::ClearUav( const Tr2TextureAL& rt, uint32_t mip, const uint32_t values[4] ) throw( )
{
	if( !rt.IsValid() )
	{
		return E_INVALIDARG;
	}
	if( m_prepareOnly )
	{
		return S_OK;
	}
	if( m_owner )
	{
		// Records into the frame: see Tr2PrimaryRenderContextAL::m_frameRecordedWork.
		m_owner->NoteFrameWorkVulkan( __FUNCTION__ );
	}
	VkClearColorValue clearColor;
	memcpy( clearColor.uint32, values, sizeof( clearColor.uint32 ) );

	EndRenderPassVulkan();
	rt.m_texture->TransitionForTransferWriteVulkan( m_commandBuffer, UAV_CLEAR_LAYOUT );

	VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, mip, 1, 0, VK_REMAINING_ARRAY_LAYERS };
	vkCmdClearColorImage( m_commandBuffer, rt.m_texture->GetImageVulkan(), UAV_CLEAR_LAYOUT, &clearColor, 1, &range );
	return S_OK;
}

ALResult Tr2RenderContextAL::ClearUav( const Tr2BufferAL& buffer, const float values[4] ) throw( )
{
	if( !buffer.IsValid() )
	{
		return E_INVALIDARG;
	}
	if( m_prepareOnly )
	{
		return S_OK;
	}
	if( m_owner )
	{
		// Records into the frame: see Tr2PrimaryRenderContextAL::m_frameRecordedWork.
		m_owner->NoteFrameWorkVulkan( __FUNCTION__ );
	}
	uint32_t bits;
	memcpy( &bits, &values[0], sizeof( bits ) );

	EndRenderPassVulkan();
	vkCmdFillBuffer( m_commandBuffer, buffer.m_buffer->GetBufferVulkan(), 0, VK_WHOLE_SIZE, bits );
	return S_OK;
}

ALResult Tr2RenderContextAL::ClearUav( const Tr2BufferAL& buffer, const uint32_t values[4] ) throw( )
{
	if( !buffer.IsValid() )
	{
		return E_INVALIDARG;
	}
	if( m_prepareOnly )
	{
		return S_OK;
	}
	if( m_owner )
	{
		// Records into the frame: see Tr2PrimaryRenderContextAL::m_frameRecordedWork.
		m_owner->NoteFrameWorkVulkan( __FUNCTION__ );
	}

	EndRenderPassVulkan();
	vkCmdFillBuffer( m_commandBuffer, buffer.m_buffer->GetBufferVulkan(), 0, VK_WHOLE_SIZE, values[0] );
	return S_OK;
}

// The copy Tr2SuballocatedBuffer::Expand grows a buffer with -- the shared buffer every
// TriGeometryRes vertex and index range lives in -- and EveOccluder grows its own with. This
// returned E_NOTIMPL until 2026-12, and neither caller checked the result, so on Vulkan every
// growth kept the new, larger buffer and silently dropped the old contents: each mesh loaded
// before the last growth drew from a range that was never written. The Upwell hangar grows the
// shared buffer from 32 to 192 MB while it loads and showed little but the ship, which happened
// to load after the last growth (task prototype-android-shaders).
//
// Recorded into the frame's command buffer like every other transfer here, so it is ordered
// after the uploads already recorded into the source (UpdateBuffer's staging copies, Create's
// initial data) and before anything recorded later that reads the destination. The source may
// be released by the caller straight after -- Expand drops the old buffer at once -- which is
// safe because Tr2BufferAL::Destroy hands its VkBuffer and memory to DestroyLaterVulkan.
ALResult Tr2RenderContextAL::CopySubBuffer( Tr2BufferAL& dest, uint32_t destOffset, Tr2BufferAL& src, uint32_t offset, uint32_t length )
{
	if( m_prepareOnly )
	{
		return S_OK;
	}
	if( m_owner )
	{
		// Records into the frame: see Tr2PrimaryRenderContextAL::m_frameRecordedWork.
		m_owner->NoteFrameWorkVulkan( __FUNCTION__ );
	}
	if( !dest.IsValid() || !src.IsValid() )
	{
		return E_INVALIDARG;
	}
	// As UpdateBuffer: the copy would read or overwrite bytes a caller still holds a pointer to.
	if( dest.m_buffer->m_mapped || src.m_buffer->m_mapped )
	{
		return E_INVALIDCALL;
	}
	if( length == 0 )
	{
		return S_OK;
	}
	if( uint64_t( destOffset ) + length > dest.GetSize() || uint64_t( offset ) + length > src.GetSize() )
	{
		return E_INVALIDARG;
	}
	// vkCmdCopyBuffer leaves overlapping source and destination regions undefined
	// (VUID-vkCmdCopyBuffer-pRegions-00117).
	if( dest.m_buffer == src.m_buffer && destOffset < offset + length && offset < destOffset + length )
	{
		return E_INVALIDARG;
	}

	// Transfer commands and barriers are illegal inside a render pass; SetPass reopens it.
	EndRenderPassVulkan();

	const VkBuffer srcBuffer = src.m_buffer->GetBufferVulkan();
	const VkBuffer dstBuffer = dest.m_buffer->GetBufferVulkan();
	// Plus the slot a renaming buffer's contents are in now; 0 for every other buffer.
	const VkDeviceSize srcStart = src.m_buffer->GetOffsetVulkan() + offset;
	const VkDeviceSize dstStart = dest.m_buffer->GetOffsetVulkan() + destOffset;

	// Every stage a buffer created by this backend can be read or written at, as in
	// Tr2BufferAL::RecordStagingCopyVulkan, plus the copy stage itself.
	const VkPipelineStageFlags2 users =
		VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT |
		VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	const VkAccessFlags2 writes = VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;

	// Before: what was written into the source is visible to the copy's read, and the copy's
	// write into the destination waits for what still reads or writes that range.
	VkBufferMemoryBarrier2 before[2] = { { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2 }, { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2 } };
	before[0].srcStageMask = users;
	before[0].srcAccessMask = writes;
	before[0].dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
	before[0].dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
	before[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	before[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	before[0].buffer = srcBuffer;
	before[0].offset = srcStart;
	before[0].size = length;
	before[1] = before[0];
	before[1].dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
	before[1].buffer = dstBuffer;
	before[1].offset = dstStart;
	VkDependencyInfo beforeInfo = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	beforeInfo.bufferMemoryBarrierCount = 2;
	beforeInfo.pBufferMemoryBarriers = before;
	m_owner->CmdPipelineBarrier2Vulkan( m_commandBuffer, &beforeInfo );

	const VkBufferCopy region = { srcStart, dstStart, length };
	vkCmdCopyBuffer( m_commandBuffer, srcBuffer, dstBuffer, 1, &region );

	// After: the copied range is visible to every later reader, and later copies into or out of
	// it are ordered after this one.
	VkBufferMemoryBarrier2 after = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2 };
	after.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
	after.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
	after.dstStageMask = users;
	after.dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT |
		VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_SHADER_READ_BIT |
		VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
	after.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	after.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	after.buffer = dstBuffer;
	after.offset = dstStart;
	after.size = length;
	VkDependencyInfo afterInfo = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	afterInfo.bufferMemoryBarrierCount = 1;
	afterInfo.pBufferMemoryBarriers = &after;
	m_owner->CmdPipelineBarrier2Vulkan( m_commandBuffer, &afterInfo );

	return S_OK;
}

ALResult Tr2RenderContextAL::SetPass()
{
	if( !m_dirtyPass )
	{
		return S_OK;
	}
	if( m_owner )
	{
		// Records into the frame: see Tr2PrimaryRenderContextAL::m_frameRecordedWork.
		m_owner->NoteFrameWorkVulkan( __FUNCTION__ );
	}

	// A pass can still be open: SetRenderTarget and SetViewport only mark the source
	// dirty, they do not close anything. vkCmdBeginRenderPass inside an active pass is
	// VUID-vkCmdBeginRenderPass-renderpass, and it only became reachable once a second
	// render target could be bound. Closing here rather than at the rebind keeps the
	// pass open for as long as possible, which is what a tiler wants.
	EndRenderPassVulkan();

	// Everything the pass is about to touch has to be in the layout the pass declares,
	// and the barriers that get it there are illegal once the pass is open -- so this is
	// the only place they can go. A texture that is already in the right layout costs
	// nothing here; TransitionVulkan emits no barrier in that case.
	// Resource set first, attachments second, and the order is load-bearing. A texture can
	// appear in both -- a depth buffer sampled in one pass and rendered into the next --
	// and whichever runs last decides the layout the pass actually begins in. The pass
	// declares its attachment layouts, so the attachments have to win, or
	// vkCmdBeginRenderPass finds SHADER_READ_ONLY_OPTIMAL where it promised
	// DEPTH_STENCIL_ATTACHMENT_OPTIMAL (VUID-vkCmdBeginRenderPass-initialLayout-00900).
	m_bindings.TransitionImages( m_commandBuffer );
	if( m_boundDepthStencil.IsValid() )
	{
		m_boundDepthStencil.m_texture->TransitionVulkan( m_commandBuffer, m_readOnlyDepth
			? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
			: VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL );
	}
	for( uint32_t i = 0; i < RENDER_TARGET_COUNT; ++i )
	{
		if( m_boundRenderTargets[i].IsValid() )
		{
			m_boundRenderTargets[i].m_texture->TransitionVulkan( m_commandBuffer, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL );
		}
	}

	// Dynamic rendering: the attachments are named directly, no VkRenderPass or
	// VkFramebuffer objects and no cache keyed on either. Slot 0 of the source is depth,
	// slots 1-4 the colour slots; colorAttachmentCount is the highest bound slot plus one,
	// with any gap below it declared as an unused attachment (null imageView, format
	// UNDEFINED in the pipeline), because a fragment shader's output locations index this
	// array positionally.
	//
	// The loadOp/storeOp discipline is unchanged from the render-pass version -- LOAD and
	// STORE, taken from the same attachment descriptions SetRenderTarget and
	// SetDepthStencil have always written, except that read-only depth is not stored. On a
	// tiler those ops are where bandwidth goes, and 1.3 relocates them into
	// VkRenderingAttachmentInfo without changing what they mean.
	const uint32_t srgbMask = SrgbWriteMaskVulkan();
	VkRenderingAttachmentInfo colorAttachments[RENDER_TARGET_COUNT];
	uint32_t colorAttachmentCount = 0;
	uint32_t width = 0;
	uint32_t height = 0;
	for( uint32_t i = 0; i < RENDER_TARGET_COUNT; ++i )
	{
		VkRenderingAttachmentInfo attachment = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
		attachment.resolveMode = VK_RESOLVE_MODE_NONE;
		if( m_renderPassSource.m_rt[i + 1].format != VK_FORMAT_UNDEFINED && m_boundRenderTargets[i].IsValid() )
		{
			// Mip 0 (nothing in the AL binds a render target at another level yet), at the
			// slice SetRenderTarget named: a reflection probe renders each cube face this way.
			attachment.imageView = m_boundRenderTargets[i].m_texture->GetAttachmentViewVulkan( 0, m_boundRenderTargetSlices[i], ( srgbMask & ( 1u << i ) ) != 0 );
			attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			attachment.loadOp = m_renderPassSource.m_rt[i + 1].loadOp;
			attachment.storeOp = m_renderPassSource.m_rt[i + 1].storeOp;
			colorAttachmentCount = i + 1;
			if( width == 0 )
			{
				width = m_boundRenderTargets[i].GetWidth();
				height = m_boundRenderTargets[i].GetHeight();
			}
		}
		colorAttachments[i] = attachment;
	}

	VkRenderingAttachmentInfo depthAttachment = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
	depthAttachment.resolveMode = VK_RESOLVE_MODE_NONE;
	VkRenderingAttachmentInfo stencilAttachment = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
	stencilAttachment.resolveMode = VK_RESOLVE_MODE_NONE;
	bool haveDepth = false;
	bool haveStencil = false;
	if( m_renderPassSource.m_rt[0].format != VK_FORMAT_UNDEFINED && m_boundDepthStencil.IsValid() )
	{
		const VkImageAspectFlags aspect = TrinityALImpl::GetAspectMaskVulkan( m_renderPassSource.m_rt[0].format );
		const VkImageLayout depthLayout = m_readOnlyDepth
			? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
			: VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		if( aspect & VK_IMAGE_ASPECT_DEPTH_BIT )
		{
			depthAttachment.imageView = m_boundDepthStencil.m_texture->GetAttachmentViewVulkan( 0, 0 );
			depthAttachment.imageLayout = depthLayout;
			depthAttachment.loadOp = m_renderPassSource.m_rt[0].loadOp;
			// Nothing to store from a read-only aspect, and STORE counts as a write at the end
			// of the pass: the next transition out of the read-only layout, which waits for
			// reads only, would race it (synchronization validation: WRITE_AFTER_WRITE).
			depthAttachment.storeOp = m_readOnlyDepth ? VK_ATTACHMENT_STORE_OP_NONE : m_renderPassSource.m_rt[0].storeOp;
			haveDepth = true;
		}
		if( aspect & VK_IMAGE_ASPECT_STENCIL_BIT )
		{
			// The stencil aspect is governed by the stencil ops, exactly as the
			// VkAttachmentDescription's stencilLoadOp/stencilStoreOp governed it before.
			stencilAttachment.imageView = m_boundDepthStencil.m_texture->GetAttachmentViewVulkan( 0, 0 );
			stencilAttachment.imageLayout = depthLayout;
			stencilAttachment.loadOp = m_renderPassSource.m_rt[0].stencilLoadOp;
			stencilAttachment.storeOp = m_readOnlyDepth ? VK_ATTACHMENT_STORE_OP_NONE : m_renderPassSource.m_rt[0].stencilStoreOp;
			haveStencil = true;
		}
		if( width == 0 )
		{
			width = m_boundDepthStencil.GetWidth();
			height = m_boundDepthStencil.GetHeight();
		}
	}

	if( colorAttachmentCount == 0 && !haveDepth && !haveStencil )
	{
		// Nothing bound at all. The render-pass version reached vkCmdBeginRenderPass with a
		// null framebuffer here, which no draw survives either; saying so is strictly
		// better than recording an invalid begin.
		return E_INVALIDCALL;
	}

	VkRenderingInfo renderingInfo = { VK_STRUCTURE_TYPE_RENDERING_INFO };
	renderingInfo.renderArea = { { 0, 0 }, { width, height } };
	renderingInfo.layerCount = 1;
	renderingInfo.colorAttachmentCount = colorAttachmentCount;
	renderingInfo.pColorAttachments = colorAttachmentCount ? colorAttachments : nullptr;
	renderingInfo.pDepthAttachment = haveDepth ? &depthAttachment : nullptr;
	renderingInfo.pStencilAttachment = haveStencil ? &stencilAttachment : nullptr;

	m_owner->m_vkCmdBeginRendering( m_commandBuffer, &renderingInfo );
	m_renderingActive = true;
	m_asBatch.open = false;

	// FlippedViewport applies the y flip; only the source of the rectangle differs. m_viewportSet
	// is false both before any SetViewport and after one with a degenerate rectangle, and the
	// fallback for both is the whole render target.
	const bool haveViewport = m_viewportSet;
	VkViewport viewport = haveViewport
		? FlippedViewport( m_viewport.m_x, m_viewport.m_y, m_viewport.m_width,
			m_viewport.m_height, m_viewport.m_minZ, m_viewport.m_maxZ )
		: FlippedViewport( 0.0f, 0.0f, float( width ), float( height ), 0.0f, 1.0f );

	VkRect2D scissor = {
		{ 0, 0 },
		{ width, height }
	};

	vkCmdSetViewport( m_commandBuffer, 0, 1, &viewport );
	vkCmdSetScissor( m_commandBuffer, 0, 1, &scissor );
	m_dirtyPass = false;
	m_dirtyPso = true;
	return S_OK;
}

ALResult Tr2RenderContextAL::SetPipeline()
{
	// A draw after SetRtPipelineState with no DispatchRays: the bindings are the program's again.
	if( m_rtPipelineSource )
	{
		RestoreProgramBindingsVulkan();
	}
	if( m_prepareOnly )
	{
		return PreparePipelineVulkan();
	}
	// Checked before the m_dirtyPass test rather than folded into SetPass, because a
	// resource set can change without the pass source changing at all. Asking the set
	// first means a pass only restarts when an image genuinely has to move -- marking the
	// pass dirty on every Set* of a binding would restart it on almost every draw.
	if( m_bindings.NeedsTransition() )
	{
		EndRenderPassVulkan();
	}

	// On every draw, whether or not the pipeline is bound again: a buffer can move without
	// anything else changing.
	RebindMovedBuffersVulkan();

	if( m_dirtyPass )
	{
		SetPass();
	}
	// With g_bindingCacheVulkan off the flag is never cleared, so every draw looks its pipeline up.
	if( m_dirtyPso && g_bindingCacheVulkan )
	{
		BuildPipelineKeyVulkan();
		if( m_pipelineKey == m_boundPipelineKey )
		{
			m_dirtyPso = false;
		}
	}
	if( m_dirtyPso )
	{
		TRINITYAL_ZONE( "SetPipeline" );

		// The attachments are part of the key, not just the pipeline state. A pipeline is
		// created against specific attachment formats -- VkPipelineRenderingCreateInfo under
		// dynamic rendering (VUID-vkCmdDraw-dynamicRenderingUnusedAttachments-08911 and
		// friends) exactly as VkRenderPass compatibility was before -- and PipelineSource does
		// not describe the attachments at all. Without this, the first pipeline built for a
		// colour-only pass was handed straight back for a pass that also had depth.
		VkPipeline pipeline;
		FORWARD_HR( FindOrCreatePipelineVulkan( pipeline, g_bindingCacheVulkan ) );
		vkCmdBindPipeline( m_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline );
		if( g_bindingCacheVulkan )
		{
			m_boundPipelineKey = m_pipelineKey;
			m_dirtyPso = false;
		}
	}

	// Descriptor set 1: whatever SetSrv/SetUav/SetSampler put in the current program's slots,
	// written into a fresh set if anything changed since the last draw. Unbound 2D texture and
	// sampler slots read the dummies, which is what the old default resource set was for.
	if( m_bindings.GetProgram() )
	{
		FORWARD_HR( m_bindings.Commit( *m_owner, m_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS ) );
	}

	FORWARD_HR( BindConstantBuffers( VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineSource.m_shaderProgram.m_program.get() ) );
	return S_OK;
}

void Tr2RenderContextAL::BuildPipelineKeyVulkan()
{
	const uint32_t usedStreams = m_pipelineSource.m_layout.m_layout ? m_pipelineSource.m_layout.m_layout->m_streamCount : 0;
	const uint32_t srgbMask = SrgbWriteMaskVulkan();
	m_pipelineKey.resize( sizeof( PipelineSource ) + sizeof( RenderPassSource ) + sizeof( srgbMask ) );
	uint8_t* key = m_pipelineKey.data();
	memcpy( key, &m_pipelineSource, sizeof( PipelineSource ) );
	const uint8_t* const sourceBytes = reinterpret_cast<const uint8_t*>( &m_pipelineSource );
	// The program and the vertex layout go in by id, not by address. A pipeline stays in the
	// device's cache after its program is gone, and a new program at the same address was handed
	// the old one's pipeline: another shader, against another descriptor set layout.
	const auto nameById = [&]( const auto& reference, uint64_t id ) {
		uint8_t* const bytes = key + size_t( reinterpret_cast<const uint8_t*>( &reference ) - sourceBytes );
		memset( bytes, 0, sizeof( reference ) );
		memcpy( bytes, &id, sizeof( id ) );
	};
	const auto* const program = m_pipelineSource.m_shaderProgram.m_program.get();
	const auto* const layout = m_pipelineSource.m_layout.m_layout.get();
	nameById( m_pipelineSource.m_shaderProgram, program ? program->m_id : 0 );
	nameById( m_pipelineSource.m_layout, layout ? layout->m_id : 0 );
	// A stream the vertex layout does not read keeps the stride of whatever draw bound it last,
	// and CreatePipeline ignores it. Left in the key, it gave one pipeline several keys depending
	// on the draws before it, so a pipeline created ahead of time was not found by the real draw.
	for( uint32_t i = usedStreams; i < MAX_VERTEX_STREAMS; ++i )
	{
		const size_t offset = size_t( reinterpret_cast<const uint8_t*>( &m_pipelineSource.m_streams[i] ) - sourceBytes );
		memset( key + offset, 0, sizeof( VkVertexInputBindingDescription ) );
	}
	memcpy( key + sizeof( PipelineSource ), &m_renderPassSource, sizeof( RenderPassSource ) );
	memcpy( key + sizeof( PipelineSource ) + sizeof( RenderPassSource ), &srgbMask, sizeof( srgbMask ) );
}

ALResult Tr2RenderContextAL::FindOrCreatePipelineVulkan( VkPipeline& pipeline, bool keyBuilt )
{
	CCP_STATS_INC( pipelineLookups );
	Tr2TelemetryZoneAL keyZone( "PipelineKey", __FILE__, __LINE__ );
	if( !keyBuilt )
	{
		BuildPipelineKeyVulkan();
	}
	if( g_bindingCacheVulkan )
	{
		auto found = m_owner->m_pipelinesByKey.find( m_pipelineKey );
		if( found != m_owner->m_pipelinesByKey.end() )
		{
			pipeline = found->second;
			return S_OK;
		}
		keyZone.End();
		FORWARD_HR( CreatePipeline( pipeline ) );
		m_owner->m_pipelinesByKey.emplace( m_pipelineKey, pipeline );
		m_owner->CountPipelineCreationVulkan( Tr2PrimaryRenderContextAL::PIPELINE_GRAPHICS, m_prepareOnly );
		return S_OK;
	}
	const size_t hash = Tr2PrimaryRenderContextAL::PipelineKeyHashVulkan()( m_pipelineKey );
	auto found = m_owner->m_pipelines.find( hash );
	if( found != m_owner->m_pipelines.end() )
	{
		pipeline = found->second;
		return S_OK;
	}
	// The key zone ends here: a pipeline creation is a cost of its own, not the lookup's.
	keyZone.End();
	FORWARD_HR( CreatePipeline( pipeline ) );
	m_owner->m_pipelines[hash] = pipeline;
	m_owner->CountPipelineCreationVulkan( Tr2PrimaryRenderContextAL::PIPELINE_GRAPHICS, m_prepareOnly );
	return S_OK;
}

ALResult Tr2RenderContextAL::PreparePipelineVulkan()
{
	// No SetPass: the key's attachment half comes from SetRenderTarget and SetDepthStencil, so
	// the pipeline is the one a real draw would build without a rendering scope being opened.
	// No bind either, and m_dirtyPso stays as it is: what the command buffer has bound is still
	// what that flag describes.
	if( m_rtPipelineSource )
	{
		RestoreProgramBindingsVulkan();
	}
	if( !m_pipelineSource.m_shaderProgram.m_program || !m_pipelineSource.m_layout.m_layout )
	{
		return E_INVALIDCALL;
	}
	VkPipeline pipeline;
	return FindOrCreatePipelineVulkan( pipeline );
}

void Tr2RenderContextAL::SetPrepareOnlyVulkan( bool prepareOnly )
{
	if( prepareOnly == m_prepareOnly )
	{
		return;
	}
	if( prepareOnly )
	{
		EndRenderPassVulkan();
	}
	else
	{
		m_dirtyPass = true;
		ForgetBoundPipelineVulkan();
	}
	m_prepareOnly = prepareOnly;
}

void Tr2RenderContextAL::InvalidateAttachmentsVulkan()
{
	m_dirtyPass = true;
}

VkImage Tr2RenderContextAL::TransitionForExternalVulkan( const Tr2TextureAL& texture, VkImageLayout layout )
{
	if( !texture.IsValid() || m_prepareOnly )
	{
		return VK_NULL_HANDLE;
	}
	// The library's commands follow, and a texture already in `layout` records no barrier to
	// mark them. See Tr2PrimaryRenderContextAL::m_frameRecordedWork.
	m_owner->NoteFrameWorkVulkan( __FUNCTION__ );
	texture.m_texture->TransitionVulkan( m_commandBuffer, layout );
	return texture.m_texture->GetImageVulkan();
}

void Tr2RenderContextAL::AdoptExternalLayoutVulkan( const Tr2TextureAL& texture, VkImageLayout layout )
{
	if( texture.IsValid() )
	{
		texture.m_texture->SetLayoutVulkan( layout );
	}
}

void Tr2RenderContextAL::InvalidateAfterExternalCommandsVulkan()
{
	m_dirtyPass = true;
	ForgetBoundPipelineVulkan();
}

void Tr2RenderContextAL::EndRenderPassVulkan()
{
	m_asBatch.open = false;
	if( m_renderingActive )
	{
		m_owner->m_vkCmdEndRendering( m_commandBuffer );
		m_renderingActive = false;
		m_dirtyPass = true;
	}
}

void Tr2RenderContextAL::BeginFrameConstantsVulkan()
{
	m_constantSet = VK_NULL_HANDLE;
	m_constantsDirty = true;
}

const Tr2DescriptorPoolGroups::PoolShape& Tr2RenderContextAL::GetConstantPoolShapeVulkan()
{
	// Either descriptor type gets the full budget, because one frame may draw programs of both.
	static const VkDescriptorPoolSize sizes[] = {
		{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, CONSTANT_SETS_PER_POOL * 4 },
		{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, CONSTANT_SETS_PER_POOL * 4 },
	};
	static const Tr2DescriptorPoolGroups::PoolShape shape = { CONSTANT_SETS_PER_POOL, sizes, uint32_t( sizeof( sizes ) / sizeof( sizes[0] ) ) };
	return shape;
}

ALResult Tr2RenderContextAL::ReserveConstantPoolsVulkan( uint32_t pools )
{
	if( !m_owner )
	{
		return E_INVALIDCALL;
	}
	return m_constantPools.Reserve( *m_owner, GetConstantPoolShapeVulkan(), Tr2PrimaryRenderContextAL::VIRTUAL_FRAMES, pools );
}

void Tr2RenderContextAL::ResolveConstantSetVulkan( const std::vector<CommittedConstantVulkan>& constants, VkDescriptorSetLayout layout )
{
	// Every write keeps a pointer into the buffer infos, so they are reserved up front: a
	// reallocation would move them under a live pointer.
	m_constantWrites.clear();
	m_constantBufferInfos.clear();
	m_constantWrites.reserve( constants.size() );
	m_constantBufferInfos.reserve( constants.size() );
	m_constantKey.clear();
	m_constantKey.push_back( uint64_t( layout ) );
	for( const CommittedConstantVulkan& constant : constants )
	{
		if( constant.placement.buffer == VK_NULL_HANDLE )
		{
			continue;
		}
		VkDescriptorBufferInfo bufferInfo = { constant.placement.buffer, constant.placement.offset, constant.range };
		m_constantBufferInfos.push_back( bufferInfo );
		VkWriteDescriptorSet write = {
			VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			nullptr,
			VK_NULL_HANDLE, // named once the set is known
			constant.number,
			0,
			1,
			VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			nullptr,
			&m_constantBufferInfos.back(),
			nullptr
		};
		m_constantWrites.push_back( write );
		m_constantKey.push_back( constant.number );
		m_constantKey.push_back( uint64_t( bufferInfo.buffer ) );
		m_constantKey.push_back( uint64_t( bufferInfo.offset ) );
		m_constantKey.push_back( uint64_t( bufferInfo.range ) );
	}
}

void Tr2RenderContextAL::ResolveDynamicConstantSetVulkan( const std::vector<CommittedConstantVulkan>& constants, VkDescriptorSetLayout layout )
{
	// Reserved up front for the same reason as in ResolveConstantSetVulkan.
	m_constantWrites.clear();
	m_constantBufferInfos.clear();
	m_constantWrites.reserve( constants.size() );
	m_constantBufferInfos.reserve( constants.size() );
	m_constantKey.clear();
	m_constantKey.push_back( uint64_t( layout ) );
	// A dynamic binding needs its offset at every bind whether or not a shader reads it, so the
	// set leaves none undefined. The placeholder stands in for a buffer the caller has not set.
	const VkDescriptorBufferInfo placeholder = { m_owner->GetConstantPlaceholderVulkan(), 0, m_owner->GetConstantPlaceholderRangeVulkan() };
	for( const CommittedConstantVulkan& constant : constants )
	{
		VkDescriptorBufferInfo bufferInfo = placeholder;
		if( constant.placement.buffer != VK_NULL_HANDLE )
		{
			// From the start of the block; the place in it is the dynamic offset.
			bufferInfo = { constant.placement.buffer, 0, constant.range };
		}
		m_constantBufferInfos.push_back( bufferInfo );
		VkWriteDescriptorSet write = {
			VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			nullptr,
			VK_NULL_HANDLE, // named once the set is known
			constant.number,
			0,
			1,
			VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
			nullptr,
			&m_constantBufferInfos.back(),
			nullptr
		};
		m_constantWrites.push_back( write );
		m_constantKey.push_back( uint64_t( bufferInfo.buffer ) );
		m_constantKey.push_back( uint64_t( bufferInfo.range ) );
	}
}

ALResult Tr2RenderContextAL::CommitConstantsVulkan( const TrinityALImpl::Tr2ShaderProgramAL& program )
{
	const VkDeviceSize maxRange = m_owner->m_physicalDeviceProperties.limits.maxUniformBufferRange;
	TrinityALImpl::Tr2FrameConstantsVulkan& frameConstants = m_owner->GetFrameConstantsVulkan();
	m_committedConstants.clear();
	// Only the bindings this program declares. m_constantBuffers holds whatever the caller has set,
	// which outlives any one shader program; copying the rest would be wasted, and writing a
	// descriptor to a binding the layout does not have is VUID-VkWriteDescriptorSet-dstBinding-00315.
	for( uint32_t number : program.m_constantBindings )
	{
		CommittedConstantVulkan constant;
		constant.number = number;
		auto found = m_constantBuffers.find( number );
		if( found != m_constantBuffers.end() )
		{
			constant.bound = &found->second;
			const TrinityALImpl::Tr2ConstantBufferAL& buffer = *found->second.buffer;
			// DestroyDeviceResources destroys buffers that are still bound. Such a binding counts
			// as not set.
			if( buffer.IsValid() )
			{
				FORWARD_HR( frameConstants.Commit( buffer, constant.placement, *m_owner ) );
				constant.range = buffer.GetSize();
				if( constant.range > maxRange )
				{
					constant.range = maxRange;
					static std::atomic<bool> logged( false );
					if( !logged.exchange( true ) )
					{
						CCP_AL_LOGWARN( "vulkan: a constant buffer of %u bytes is larger than the device's maxUniformBufferRange; shaders read only its first %u bytes. Logged once.", buffer.GetSize(), unsigned( maxRange ) );
					}
				}
			}
		}
		m_committedConstants.push_back( constant );
	}
	return S_OK;
}

ALResult Tr2RenderContextAL::BindConstantBuffers( VkPipelineBindPoint bindPoint, const TrinityALImpl::Tr2ShaderProgramAL* program )
{
	if( !program || !program->m_constantLayout || m_constantBuffers.empty() )
	{
		return S_OK;
	}
	TRINITYAL_ZONE( "BindConstantBuffers" );
	const VkDescriptorSetLayout constantLayout = program->m_constantLayout;
	const bool dynamic = program->m_dynamicConstants;
	// A dynamic set is looked up by its buffers whatever g_bindingCacheVulkan says: finding it
	// again is the point of declaring it dynamic.
	const bool cacheSets = g_bindingCacheVulkan || dynamic;
	if( m_boundConstantLayout != constantLayout )
	{
		// A set is only legal with its own layout; the pools serve any constant layout.
		m_boundConstantLayout = constantLayout;
		m_constantSet = VK_NULL_HANDLE;
	}
	if( m_constantSet && m_constantSetFrame != m_owner->GetRecordingFrameNumber() )
	{
		// Written in an earlier frame: its group may be reset while this frame is in flight.
		m_constantSet = VK_NULL_HANDLE;
	}
	if( !m_constantSet )
	{
		m_constantsDirty = true;
	}

	// All of them before the set is looked at: a commit that fails must leave the set and the
	// record of what it was written with in step.
	const ALResult committed = CommitConstantsVulkan( *program );
	if( FAILED( committed ) )
	{
		m_constantsDirty = true;
		return committed;
	}

	// The set is outdated when a buffer's contents are where it does not say. That covers a buffer
	// that was locked since the last draw without another SetConstants, as well as another buffer.
	// A dynamic set names only the block, so new contents in the same block leave it as it is.
	if( !m_constantsDirty )
	{
		for( const CommittedConstantVulkan& constant : m_committedConstants )
		{
			if( constant.bound &&
				( constant.bound->writtenBuffer != constant.placement.buffer ||
				  constant.bound->writtenRange != constant.range ||
				  ( !dynamic && constant.bound->writtenOffset != constant.placement.offset ) ) )
			{
				m_constantsDirty = true;
				break;
			}
		}
	}

	if( m_constantsDirty )
	{
		if( dynamic )
		{
			ResolveDynamicConstantSetVulkan( m_committedConstants, constantLayout );
		}
		else
		{
			ResolveConstantSetVulkan( m_committedConstants, constantLayout );
		}
		uint64_t keyHash = 0;
		VkDescriptorSet cached = VK_NULL_HANDLE;
		if( cacheSets )
		{
			keyHash = TrinityALImpl::HashBytesVulkan( m_constantKey.data(), m_constantKey.size() * sizeof( uint64_t ) );
			cached = m_constantPools.Find( *m_owner, m_constantKey, keyHash );
		}
		if( cached != VK_NULL_HANDLE )
		{
			// Written earlier in this frame with the same buffers, offsets and ranges; never
			// written again.
			CCP_STATS_INC( descriptorSetsReused );
			m_constantSet = cached;
		}
		else
		{
			// A fresh set rather than a rewrite of the bound one. vkUpdateDescriptorSets on a
			// set that a command buffer has already bound invalidates that command buffer --
			// "destroyed or updated without UPDATE_AFTER_BIND" -- and every command recorded
			// afterwards is rejected, and earlier draws would read this draw's constants.
			// The pools grow by another CONSTANT_SETS_PER_POOL whenever the frame's group runs
			// out, so this fails only when creating a pool or allocating from a fresh one does.
			// The draw fails with it, and the set stays dirty for the next one.
			VkDescriptorSet fresh = VK_NULL_HANDLE;
			HRESULT allocated;
			{
				TRINITYAL_ZONE( "AllocateConstantSet" );
				allocated = m_constantPools.Allocate( *m_owner, constantLayout, GetConstantPoolShapeVulkan(), nullptr, fresh );
			}
			if( FAILED( allocated ) )
			{
				static std::atomic<bool> logged( false );
				if( !logged.exchange( true ) )
				{
					CCP_AL_LOGERR( "vulkan: constant descriptor set allocation failed (0x%08x); draws and dispatches that need a new set fail. Logged once.", unsigned( allocated ) );
				}
				return allocated;
			}
			CCP_STATS_INC( constantSetsAllocated );

			TRINITYAL_ZONE( "WriteConstantSet" );
			for( auto& write : m_constantWrites )
			{
				write.dstSet = fresh;
			}
			vkUpdateDescriptorSets( m_owner->m_device, uint32_t( m_constantWrites.size() ), m_constantWrites.data(), 0, nullptr );
			m_constantSet = fresh;

			if( cacheSets )
			{
				m_constantPools.Remember( m_constantKey, keyHash, fresh );
			}
		}
		m_constantSetFrame = m_owner->GetRecordingFrameNumber();

		for( const CommittedConstantVulkan& constant : m_committedConstants )
		{
			if( constant.bound )
			{
				constant.bound->writtenBuffer = constant.placement.buffer;
				constant.bound->writtenOffset = dynamic ? 0 : constant.placement.offset;
				constant.bound->writtenRange = constant.range;
			}
		}
		m_constantsDirty = false;
	}

	m_constantDynamicOffsets.clear();
	if( dynamic )
	{
		for( const CommittedConstantVulkan& constant : m_committedConstants )
		{
			m_constantDynamicOffsets.push_back( uint32_t( constant.placement.offset ) );
		}
	}
	vkCmdBindDescriptorSets(
		m_commandBuffer,
		bindPoint,
		program->m_pipelineLayout,
		0,
		1,
		&m_constantSet,
		uint32_t( m_constantDynamicOffsets.size() ),
		m_constantDynamicOffsets.empty() ? nullptr : m_constantDynamicOffsets.data() );
	return S_OK;
}

ALResult Tr2RenderContextAL::RunComputeShader( unsigned groupDimX, unsigned groupDimY, unsigned groupDimZ ) throw( )
{
	auto* program = m_pipelineSource.m_shaderProgram.m_program.get();
	if( !program || !program->m_pipelineLayout || program->m_shaderInfo.empty() )
	{
		// Every failure of this function is reported here and below, also in release:
		// Tr2Renderer::RunComputeShader turns it into a bare `false` (CR_RETURN_VAL logs only
		// in debug), and a multi-pass compute effect then stops at the failing pass without a
		// trace -- the GPU particle Clear.fx on the S23 (2026-11-28, prototype-android-shaders).
		CCP_AL_LOGWARN_LIMITED( "Vulkan: dispatch %ux%ux%u failed: no program (%p), pipeline layout or compute stage",
								groupDimX, groupDimY, groupDimZ, static_cast<const void*>( program ) );
		return E_INVALIDCALL;
	}
	// A dispatch after SetRtPipelineState with no DispatchRays: the bindings are the program's again.
	if( m_rtPipelineSource )
	{
		RestoreProgramBindingsVulkan();
	}

	VkPipeline pipeline = VK_NULL_HANDLE;
	bool created = false;
	const HRESULT pipelineResult = program->GetComputePipelineVulkan( pipeline, &created );
	if( FAILED( pipelineResult ) )
	{
		CCP_AL_LOGWARN_LIMITED( "Vulkan: dispatch %ux%ux%u failed: no compute pipeline, 0x%08x (program %p)",
								groupDimX, groupDimY, groupDimZ, unsigned( pipelineResult ), static_cast<const void*>( program ) );
		return pipelineResult;
	}
	if( created )
	{
		m_owner->CountPipelineCreationVulkan( Tr2PrimaryRenderContextAL::PIPELINE_COMPUTE, m_prepareOnly );
	}
	if( m_prepareOnly )
	{
		return S_OK;
	}
	if( m_owner )
	{
		// Records into the frame: see Tr2PrimaryRenderContextAL::m_frameRecordedWork.
		m_owner->NoteFrameWorkVulkan( __FUNCTION__ );
	}

	// The draw path moves the resource set's images into the layouts its descriptors
	// declare in SetPass; a dispatch has no pass, and so it bound the set with its images
	// wherever the last command had left them -- a texture just uploaded still in
	// TRANSFER_DST_OPTIMAL read as SHADER_READ_ONLY_OPTIMAL, a storage image never taken out
	// of UNDEFINED where GENERAL was promised: VUID-vkCmdDispatch-None-08114 x20,
	// VkDescriptorImageInfo-imageLayout-00344 x20 and vkCmdDraw-None-09600 x10 in every
	// shippreview frame on the S23 (2026-09-10). A barrier cannot be recorded inside a render
	// pass, so an open pass ends first, exactly as SetPass does it.
	EndRenderPassVulkan();
	m_bindings.TransitionImages( m_commandBuffer );

	// Memory ordering around the dispatch, for everything the layout transitions above do
	// not cover: a buffer written by this shader through a UAV and read by the next draw's
	// pixel shader (a histogram, an exposure), or written by a draw and read here. Layout
	// transitions carry that for images; buffers have no layout and no barrier was ever
	// recorded for them, so the reader was free to see the buffer as it was before the
	// dispatch -- a hazard a tiler serves consistently rather than occasionally. One global
	// barrier on each side of the dispatch, every stage to every stage: compute is a handful
	// of dispatches per frame in this engine, and correctness first.
	VkMemoryBarrier2 memoryBarrier = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
	memoryBarrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	memoryBarrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
	memoryBarrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	memoryBarrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
	VkDependencyInfo dependencyInfo = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	dependencyInfo.memoryBarrierCount = 1;
	dependencyInfo.pMemoryBarriers = &memoryBarrier;
	m_owner->CmdPipelineBarrier2Vulkan( m_commandBuffer, &dependencyInfo );

	vkCmdBindPipeline( m_commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline );

	if( m_bindings.GetProgram() )
	{
		const HRESULT committed = m_bindings.Commit( *m_owner, m_commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE );
		if( FAILED( committed ) )
		{
			CCP_AL_LOGWARN_LIMITED( "Vulkan: dispatch %ux%ux%u failed: resource bindings commit returned 0x%08x (program %p)",
									groupDimX, groupDimY, groupDimZ, unsigned( committed ), static_cast<const void*>( program ) );
			return committed;
		}
	}

	const HRESULT constants = BindConstantBuffers( VK_PIPELINE_BIND_POINT_COMPUTE, program );
	if( FAILED( constants ) )
	{
		CCP_AL_LOGWARN_LIMITED( "Vulkan: dispatch %ux%ux%u failed: constant buffer binding returned 0x%08x (program %p)",
								groupDimX, groupDimY, groupDimZ, unsigned( constants ), static_cast<const void*>( program ) );
		return constants;
	}

	if( DrawLogEnabled() ) { TrinityALImpl::CountDispatchVulkan(); }
	vkCmdDispatch( m_commandBuffer, groupDimX, groupDimY, groupDimZ );

	// And the other side: what this dispatch wrote is visible to whatever comes next.
	m_owner->CmdPipelineBarrier2Vulkan( m_commandBuffer, &dependencyInfo );

	return S_OK;
}

void Tr2RenderContextAL::RestoreProgramBindingsVulkan()
{
	// SetProgram first, while m_rtPipelineSource still keeps the global program it drops alive.
	m_bindings.SetProgram( m_pipelineSource.m_shaderProgram.IsValid() ? m_pipelineSource.m_shaderProgram.TrinityALImpl_GetObject() : nullptr );
	m_rtPipelineSource.reset();
}

ALResult Tr2RenderContextAL::SetRtPipelineState( Tr2RtPipelineStateAL& pipeline, const wchar_t* )
{
	if( !m_owner || !m_owner->GetCaps().SupportsRaytracing() )
	{
		return E_FAIL;
	}
	if( !pipeline.IsValid() )
	{
		return E_INVALIDARG;
	}
	// The global program's slots take the SetSrv / SetUav / SetSampler that follow, as DX12's
	// bindings take the global root signature. Before the assignment: dropping the previous
	// program's slots reads its register map, and the assignment may release the last reference
	// to a previous ray tracing pipeline.
	m_bindings.SetProgram( &pipeline.TrinityALImpl_GetObject()->GetGlobalProgramVulkan() );
	m_rtPipelineSource.reset( new Tr2RtPipelineStateAL( pipeline ) );
	return S_OK;
}

ALResult Tr2RenderContextAL::DispatchRays( Tr2RtPipelineStateAL& pipeline, Tr2RtShaderTableAL& shaderTable, const wchar_t* rayGenShader, uint32_t width, uint32_t height, uint32_t depth )
{
	if( !m_owner || !m_owner->GetCaps().SupportsRaytracing() )
	{
		return E_FAIL;
	}
	auto* rt = pipeline.TrinityALImpl_GetObject();
	auto* table = shaderTable.TrinityALImpl_GetObject();
	if( !rt || !rt->IsValid() || !table || !table->IsValid() )
	{
		return E_INVALIDARG;
	}
	if( m_prepareOnly )
	{
		return S_OK;
	}
	// The globals were bound for this pipeline: SetRtPipelineState selected it, as DX12 checks
	// its root signature. Anything else would commit another layout's slots at set 1.
	if( m_bindings.GetProgram() != &rt->GetGlobalProgramVulkan() )
	{
		static char s_notSelectedSite;
		if( CCP::LogOnceAL( &s_notSelectedSite, uint64_t( rt->m_pipeline ) ) )
		{
			CCP_AL_LOGERR( "Tr2RenderContextAL::DispatchRays: trace skipped on pipeline %p, SetRtPipelineState did not select it", (void*)rt->m_pipeline );
		}
		return E_INVALIDCALL;
	}
	// Whatever happens below, the bindings are the shader program's again afterwards.
	ON_BLOCK_EXIT( [this] { RestoreProgramBindingsVulkan(); } );

	// A table's records are in the upload memory of the frame that wrote them, which another
	// frame reuses once that one has rendered: only that frame may trace with it.
	if( table->GetFrameVulkan() != m_owner->GetRecordingFrameNumber() )
	{
		static char s_staleTableSite;
		if( CCP::LogOnceAL( &s_staleTableSite, uint64_t( rt->m_pipeline ) ) )
		{
			CCP_AL_LOGERR( "Tr2RenderContextAL::DispatchRays: trace skipped on pipeline %p, the shader table was written in frame %llu and this is frame %llu; a table is good for the frame that created or updated it",
						   (void*)rt->m_pipeline,
						   (unsigned long long)table->GetFrameVulkan(),
						   (unsigned long long)m_owner->GetRecordingFrameNumber() );
		}
		return E_INVALIDCALL;
	}
	VkStridedDeviceAddressRegionKHR rayGen;
	if( !table->GetRayGenRegionVulkan( rayGenShader, rayGen ) )
	{
		return E_INVALIDARG;
	}
	const VkStridedDeviceAddressRegionKHR callable = {};

	// As RunComputeShader: no rendering scope (which also closes an acceleration structure
	// build batch) and the bound images in the layouts their descriptors claim.
	EndRenderPassVulkan();
	m_bindings.TransitionImages( m_commandBuffer );
	// Memory ordered on both sides, but only the trace waits, and only its readers wait on it.
	// Before: every earlier write, whatever wrote it, is what the trace may read or overwrite --
	// the builds of the batch just closed (they record no barrier after themselves), the UAV
	// ClearUav cleared with no barrier after it, a transition into a read layout whose own
	// destination scope has no ray tracing stage (GetLayoutStageAccessVulkan), constant uploads.
	// The source stays ALL_COMMANDS for that reason (and for WAR on the UAV); the destination is
	// the ray tracing stage alone, so draws recorded after the trace no longer wait on all of
	// the above. AS_READ may only name the ray tracing stage without rayQuery
	// (VUID-VkMemoryBarrier2-dstAccessMask-06256), and that stage only exists with
	// rayTracingPipeline (-07946), which DispatchRays requires. The shader binding table is
	// written by the host before submission, which needs no barrier.
	VkMemoryBarrier2 before = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
	before.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	before.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
	before.dstStageMask = VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR;
	before.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_UNIFORM_READ_BIT | VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;
	VkDependencyInfo dependencyInfo = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	dependencyInfo.memoryBarrierCount = 1;
	dependencyInfo.pMemoryBarriers = &before;
	m_owner->CmdPipelineBarrier2Vulkan( m_commandBuffer, &dependencyInfo );

	vkCmdBindPipeline( m_commandBuffer, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, rt->m_pipeline );
	// Set 1: what was set since SetRtPipelineState, written into a fresh set against this
	// pipeline's layout. Set 0: the constant buffers, against the same layout.
	FORWARD_HR( m_bindings.Commit( *m_owner, m_commandBuffer, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR ) );
	FORWARD_HR( BindConstantBuffers( VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, &rt->GetGlobalProgramVulkan() ) );

	m_owner->m_raytracing.cmdTraceRays( m_commandBuffer, &rayGen, &table->GetMissRegionVulkan(), &table->GetHitRegionVulkan(), &callable, width, height, depth );
	// Once per pipeline: the shadow pass and the froxel fog each build their own, so each says
	// once that it traced, and with what record stride (a local constant buffer's bytes
	// travel inside the raygen and miss records).
	static char s_firstTraceSite;
	if( CCP::LogOnceAL( &s_firstTraceSite, uint64_t( rt->m_pipeline ) ) )
	{
		CCP_AL_LOG( "vulkan: first DispatchRays on pipeline %p: %ux%ux%u, raygen record stride %u, %u miss (stride %u), %u hit group records",
					(void*)rt->m_pipeline,
					width,
					height,
					depth,
					uint32_t( rayGen.stride ),
					uint32_t( table->GetMissRegionVulkan().stride ? table->GetMissRegionVulkan().size / table->GetMissRegionVulkan().stride : 0 ),
					uint32_t( table->GetMissRegionVulkan().stride ),
					uint32_t( table->GetHitRegionVulkan().stride ? table->GetHitRegionVulkan().size / table->GetHitRegionVulkan().stride : 0 ) );
	}

	// After: what the trace wrote (its UAV) to the stages that read it next -- the denoiser's and
	// the lighting pass's draws (any shader stage of a draw: PRE_RASTERIZATION_SHADERS names only
	// the supported ones), the froxel filter and raymarch dispatches, a clear or copy of the
	// target. An image leaving GENERAL for another layout is ordered by its own transition,
	// whose source scope for GENERAL is ALL_COMMANDS; a later trace or build has its own
	// "before" over ALL_COMMANDS.
	VkMemoryBarrier2 after = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
	after.srcStageMask = VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR;
	after.srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT;
	after.dstStageMask = VK_PIPELINE_STAGE_2_PRE_RASTERIZATION_SHADERS_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
	after.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
	dependencyInfo.pMemoryBarriers = &after;
	m_owner->CmdPipelineBarrier2Vulkan( m_commandBuffer, &dependencyInfo );
	return S_OK;
}

ALResult Tr2RenderContextAL::CreatePipeline( VkPipeline& pipeline )
{
	std::vector<VkVertexInputAttributeDescription> layout;
	m_pipelineSource.m_layout.m_layout->PopulateInputLayoutVulkan( layout, m_pipelineSource.m_shaderProgram.m_program->m_shaderInputs );

	// m_pipelineSource.m_streams carries only the stride, because SetStreamSource is the
	// only thing that writes it and a stride is all it knows. binding and inputRate were
	// left at whatever the memset put there, which is 0 -- so with two streams bound both
	// descriptions claimed binding 0 and nothing described binding 1
	// (VUID-VkPipelineVertexInputStateCreateInfo-pVertexBindingDescriptions-00616 and
	// -binding-00615). The vertex layout has computed the per-stream input rate since
	// before anything read it; instanced data was being fetched per vertex.
	const uint32_t streamCount = m_pipelineSource.m_layout.m_layout->m_streamCount;
	VkVertexInputBindingDescription bindings[MAX_VERTEX_STREAMS];
	for( uint32_t i = 0; i < streamCount && i < MAX_VERTEX_STREAMS; ++i )
	{
		bindings[i].binding = i;
		bindings[i].stride = m_pipelineSource.m_streams[i].stride;
		bindings[i].inputRate = m_pipelineSource.m_layout.m_layout->m_streamRates[i];
	}

	VkPipelineVertexInputStateCreateInfo vertexInput = {
		VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
		nullptr,
		0,
		streamCount < MAX_VERTEX_STREAMS ? streamCount : MAX_VERTEX_STREAMS,
		bindings,
		uint32_t( layout.size() ),
		layout.data()
	};

	VkPipelineInputAssemblyStateCreateInfo inputAssembly = {
		VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
		nullptr,
		0,
		m_pipelineSource.m_topology,
		VK_FALSE
	};

	VkPipelineViewportStateCreateInfo viewport = {
		VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
		nullptr,
		0,
		1,
		nullptr,
		1,
		nullptr
	};

	// The pipeline's sample count has to match the attachments the render pass declares.
	// It was hardcoded to one, so any pipeline used with a multisampled render target was
	// VUID-VkGraphicsPipelineCreateInfo-multisampledRenderToSingleSampled-06853. The count
	// comes from the same place the attachment description takes it from, so the two
	// cannot disagree.
	VkSampleCountFlagBits sampleCount = VK_SAMPLE_COUNT_1_BIT;
	if( m_boundRenderTargets[0].IsValid() && m_boundRenderTargets[0].GetMsaaDesc().samples > 1 )
	{
		sampleCount = VkSampleCountFlagBits( m_boundRenderTargets[0].GetMsaaDesc().samples );
	}

	VkPipelineMultisampleStateCreateInfo msaa = {
		VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
		nullptr,
		0,
		sampleCount,
		VK_FALSE,
		1.0f,
		nullptr,
		VK_FALSE,
		VK_FALSE
	};

	VkDynamicState dynamicStates[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, };

	VkPipelineDynamicStateCreateInfo dynamicInfo = {
		VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
		nullptr,
		0,
		2,
		dynamicStates
	};

	// Dynamic rendering: the pipeline is created against attachment formats, not a
	// VkRenderPass. The formats come from the same attachment descriptions SetPass builds
	// its VkRenderingAttachmentInfo from, so the two cannot disagree; the array is
	// positional with UNDEFINED marking an unbound slot, matching SetPass's unused
	// attachments. The stencil format is set only when the depth format actually has a
	// stencil aspect (VUID-VkGraphicsPipelineCreateInfo-renderPass-06054's dynamic-
	// rendering counterpart works per aspect).
	const uint32_t srgbMask = SrgbWriteMaskVulkan();
	VkFormat colorFormats[RENDER_TARGET_COUNT];
	uint32_t colorAttachmentCount = 0;
	for( uint32_t i = 0; i < RENDER_TARGET_COUNT; ++i )
	{
		colorFormats[i] = m_renderPassSource.m_rt[i + 1].format;
		if( ( srgbMask & ( 1u << i ) ) != 0 )
		{
			// The same decision SetPass made when it picked the attachment view; the
			// pipeline must declare the view's format, not the image's.
			colorFormats[i] = TrinityALImpl::GetSrgbCounterpartVulkan( colorFormats[i] );
		}
		if( colorFormats[i] != VK_FORMAT_UNDEFINED )
		{
			colorAttachmentCount = i + 1;
		}
	}
	const VkFormat depthStencilFormat = m_renderPassSource.m_rt[0].format;
	const VkImageAspectFlags depthStencilAspect = depthStencilFormat != VK_FORMAT_UNDEFINED
		? TrinityALImpl::GetAspectMaskVulkan( depthStencilFormat )
		: 0;

	VkPipelineRenderingCreateInfo renderingCreateInfo = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
	renderingCreateInfo.viewMask = 0;
	renderingCreateInfo.colorAttachmentCount = colorAttachmentCount;
	renderingCreateInfo.pColorAttachmentFormats = colorAttachmentCount ? colorFormats : nullptr;
	renderingCreateInfo.depthAttachmentFormat = ( depthStencilAspect & VK_IMAGE_ASPECT_DEPTH_BIT ) ? depthStencilFormat : VK_FORMAT_UNDEFINED;
	renderingCreateInfo.stencilAttachmentFormat = ( depthStencilAspect & VK_IMAGE_ASPECT_STENCIL_BIT ) ? depthStencilFormat : VK_FORMAT_UNDEFINED;

	// The blend state's attachmentCount has to equal colorAttachmentCount under dynamic
	// rendering (VUID-VkGraphicsPipelineCreateInfo-renderPass-06060). The stored state is
	// written by SetRenderState with a fixed count of one, so it is corrected on a local
	// copy here rather than at every write site; pAttachments already points at all four
	// per-attachment blends.
	VkPipelineColorBlendStateCreateInfo colorBlendState = m_pipelineSource.m_colorBlendState;
	colorBlendState.attachmentCount = colorAttachmentCount;
	colorBlendState.pAttachments = m_pipelineSource.m_attachmentBlend;

	VkGraphicsPipelineCreateInfo pipelineCreateInfo = {
		VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
		&renderingCreateInfo,
		0,
		static_cast<uint32_t>( m_pipelineSource.m_shaderProgram.m_program->m_shaderInfo.size() ),
		m_pipelineSource.m_shaderProgram.m_program->m_shaderInfo.data(),
		&vertexInput,
		&inputAssembly,
		nullptr,
		&viewport,
		&m_pipelineSource.m_rasterizationState,
		&msaa,
		// pDepthStencilState was null unconditionally, which is legal only while no
		// pass has a depth attachment -- true for as long as SetDepthStencil could not
		// bind one. With one bound it is VUID-VkGraphicsPipelineCreateInfo-renderPass-09028.
		// The state itself has been carried in m_pipelineSource since before this backend
		// could use it; SetRenderState is what fills it in.
		m_renderPassSource.m_rt[0].format != VK_FORMAT_UNDEFINED ? &m_pipelineSource.m_depthStencilState : nullptr,
		&colorBlendState,
		&dynamicInfo,
		m_pipelineSource.m_shaderProgram.m_program->m_pipelineLayout,
		VK_NULL_HANDLE,
		0,
		VK_NULL_HANDLE,
		-1
	};
	return Vk2Al( vkCreateGraphicsPipelines( m_owner->m_device, m_owner->m_pipelineCache, 1, &pipelineCreateInfo, nullptr, &pipeline ) );
}

void Tr2RenderContextAL::RenderPassHint( const Tr2ColorAttachment&, const Tr2DepthAttachment& )
{
}

void Tr2RenderContextAL::RenderPassHint( const Tr2ColorAttachment&, const Tr2ColorAttachment&, const Tr2DepthAttachment& )
{
}

ALResult Tr2RenderContextAL::UseTextures( Tr2GpuUsage::Type, size_t, Tr2TextureAL* )
{
	return S_OK;
}

ALResult Tr2RenderContextAL::UseAccelerationStructure( Tr2RtTopLevelAccelerationStructureAL tlas )
{
    return S_OK;
}

uint64_t Tr2RenderContextAL::GetNativeDevice() const
{
	return m_owner ? static_cast<uint64_t>( reinterpret_cast<uintptr_t>( m_owner->m_device ) ) : 0;
}

uint64_t Tr2RenderContextAL::GetNativeCommandQueue() const
{
	// The graphics queue, not the present one. They are the same VkQueue on every device
	// this backend has run on -- FindPresentableQueues prefers one family that does both --
	// but where they differ, the queue a hosted UI submits its font upload on has to be the
	// one whose family index GetNativeQueueFamily reports, or the submit is invalid.
	return m_owner ? static_cast<uint64_t>( reinterpret_cast<uintptr_t>( m_owner->GetGraphicsQueueVulkan() ) ) : 0;
}

uint64_t Tr2RenderContextAL::GetNativeInstance() const
{
	// The instance is process-wide and outlives any device: Tr2VideoAdapterInfoALVulkan
	// creates it once, lazily, and every enumeration since has gone through it. Asked for
	// here rather than stored on the context because storing it would imply a second
	// lifetime for something that has exactly one.
	VkInstance instance = VK_NULL_HANDLE;
	if( FAILED( TrinityALImpl::GetVulkanInstance( instance ) ) )
	{
		return 0;
	}
	return static_cast<uint64_t>( reinterpret_cast<uintptr_t>( instance ) );
}

uint64_t Tr2RenderContextAL::GetNativePhysicalDevice() const
{
	return m_owner ? static_cast<uint64_t>( reinterpret_cast<uintptr_t>( m_owner->m_physicalDevice ) ) : 0;
}

uint64_t Tr2RenderContextAL::GetNativeQueueFamily() const
{
	// 0 with no device, like every other accessor here -- and 0 is also a legal family
	// index, which is why this one is worth reading beside GetNativeDevice rather than on
	// its own. The member's own "no device" value is 0xffffffff; it is not passed through,
	// because a caller checking accessors for 0 (spec D3) would take 0xffffffff for a
	// family and hand it to Vulkan.
	if( !m_owner || m_owner->m_graphicsQueueFamilyIndex == 0xffffffffu )
	{
		return 0;
	}
	return static_cast<uint64_t>( m_owner->m_graphicsQueueFamilyIndex );
}

uint64_t Tr2RenderContextAL::GetNativeCommandBuffer()
{
	// Not a read-only getter: see the header, and spec §7.4.
	if( !m_owner || m_commandBuffer == VK_NULL_HANDLE || m_prepareOnly )
	{
		return 0;
	}

	// (1) A rendering scope, so the caller's draws are legal. SetPass returns early when
	// the pass is already open, so the common case -- a TriStepBeginRenderPass ahead of the
	// callback, which is what the HUD job does -- costs one branch.
	SetPass();

	// (2) Everything the AL established in this buffer is now suspect. Marking the pass
	// dirty is what re-records the viewport and the scissor (SetPass owns both) and
	// marking the PSO dirty is what rebinds the pipeline; the AL's next draw goes through
	// SetPipeline, which acts on both. Ordered after SetPass on purpose: setting them
	// first would make the call above re-open a scope that is already open, for nothing.
	m_dirtyPass = true;
	ForgetBoundPipelineVulkan();

	return static_cast<uint64_t>( reinterpret_cast<uintptr_t>( m_commandBuffer ) );
}

ALResult Tr2RenderContextAL::BeginRenderPass()
{
	// The frame graph asking for a scope, ahead of a step that will record draws through
	// GetNativeCommandBuffer. SetPass is idempotent, so a caller that asks twice pays a
	// branch, and one that asks when nothing is bound gets SetPass's own answer.
	if( m_prepareOnly )
	{
		return S_OK;
	}
	return SetPass();
}

uint64_t Tr2RenderContextAL::GetNativeBackBufferFormat() const
{
	// 0 is VK_FORMAT_UNDEFINED and the stub's "no device, no format" alike, so a caller
	// checking for 0 is right on every backend (spec D3).
	if( !m_owner )
	{
		return 0;
	}
	const Tr2RenderContextEnum::PixelFormat format = m_owner->GetBackBufferFormat();
	if( format == Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN )
	{
		return 0;
	}
	return static_cast<uint64_t>( TrinityALImpl::GetVulkanFormat( format ) );
}


#endif
