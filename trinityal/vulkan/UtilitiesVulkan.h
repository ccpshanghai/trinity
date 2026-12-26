// Copyright © 2026 CCP ehf.

#pragma once

#include "VkResult.h"
#include "../Tr2RenderContextEnum.h"
#include "Tr2MemoryBlocksVulkan.h"

class Tr2PrimaryRenderContextAL;
struct Tr2MsaaDesc;

namespace TrinityALImpl
{

	// VK_INCOMPLETE means the array was too small and only partly filled. It is a Vulkan
	// *success* code, so Vk2Al maps it to S_FALSE and CR_RETURN_HR would carry on with a
	// truncated vector -- which is why the fill calls below test for VK_SUCCESS exactly
	// rather than going through Vk2Al. It happens when the count changes between the two
	// calls, which for physical devices or present modes is unlikely but not impossible.
	inline ALResult ExactSuccess( VkResult result )
	{
		return result == VK_SUCCESS ? ALResult( S_OK ) : ALResult( E_FAIL );
	}

	template <typename Func, typename A1, typename Result>
	ALResult QueryArray( Func func, A1 a1, std::vector<Result>& result )
	{
		result.clear();
		uint32_t count = 0;
		CR_RETURN_HR( Vk2Al( ( *func )( a1, &count, nullptr ) ) );
		if( count )
		{
			result.resize( count );
			CR_RETURN_HR( ExactSuccess( ( *func )( a1, &count, &result[0] ) ) );
		}
		return S_OK;
	}

	template <typename Func, typename A1, typename A2, typename Result>
	ALResult QueryArray( Func func, A1 a1, A2 a2, std::vector<Result>& result )
	{
		result.clear();
		uint32_t count = 0;
		CR_RETURN_HR( Vk2Al( ( *func )( a1, a2, &count, nullptr ) ) );
		if( count )
		{
			result.resize( count );
			CR_RETURN_HR( ExactSuccess( ( *func )( a1, a2, &count, &result[0] ) ) );
		}
		return S_OK;
	}

	template <typename Func, typename A1, typename Result>
	void QueryArrayNoFail( Func func, A1 a1, std::vector<Result>& result )
	{
		result.clear();
		uint32_t count = 0;
		( *func )( a1, &count, nullptr );
		if( count )
		{
			result.resize( count );
			( *func )( a1, &count, &result[0] );
		}
	}

	template <typename Func, typename A1, typename Result>
	ALResult QueryArrayNotEmpty( Func func, A1 a1, std::vector<Result>& result )
	{
		FORWARD_HR( QueryArray( func, a1, result ) );
		if( result.empty() )
		{
			return E_FAIL;
		}
		return S_OK;
	}

	template <typename Func, typename A1, typename A2, typename Result>
	ALResult QueryArrayNotEmpty( Func func, A1 a1, A2 a2, std::vector<Result>& result )
	{
		FORWARD_HR( QueryArray( func, a1, a2, result ) );
		if( result.empty() )
		{
			return E_FAIL;
		}
		return S_OK;
	}

	VkFormat GetVulkanFormat( Tr2RenderContextEnum::PixelFormat format );

	// The format an image of this AL format gets on this device: GetVulkanFormat's, but
	// D32_SFLOAT_S8_UINT for D24_UNORM_S8_UINT where the device cannot use that as a depth
	// attachment (AMD, some emulators). Vulkan guarantees one of the two. Images and their
	// views have to agree, so both ask here.
	VkFormat GetImageFormatVulkan( Tr2RenderContextEnum::PixelFormat format, VkPhysicalDevice physicalDevice );

	// The presentable formats, named back the other way. GetVulkanFormat is many-to-one --
	// TYPELESS and B8G8R8X8 collapse onto the same VkFormat -- so it has no inverse, and
	// this is not one: it covers only the formats a surface can actually hand back, and
	// returns PIXEL_FORMAT_UNKNOWN for anything else. Callers must check.
	Tr2RenderContextEnum::PixelFormat GetAlPixelFormat( VkFormat format );

	// The sRGB sibling of a format, or VK_FORMAT_UNDEFINED where there is none.
	//
	// Deliberately keyed on VkFormat rather than routing through the AL's
	// Tr2RenderContextEnum::MakeSrgb, because a view format has to be *compatible* with the
	// image format -- same texel block size -- not merely different, and MakeSrgb does not
	// promise that. PIXEL_FORMAT_B8G8R8X8_TYPELESS is the counterexample: it maps to
	// VK_FORMAT_B8G8R8_UNORM at 3 bytes a texel, while MakeSrgb of it maps to
	// VK_FORMAT_B8G8R8A8_SRGB at 4. Every pair below is same-class by construction.
	VkFormat GetSrgbCounterpartVulkan( VkFormat format );

	// allocateFlags non-zero chains a VkMemoryAllocateFlagsInfo; CreateBuffer passes
	// DEVICE_ADDRESS for a buffer with SHADER_DEVICE_ADDRESS usage and 0 otherwise.
	ALResult AllocateMemory( VkDeviceMemory& memory, const VkMemoryRequirements& memoryRequirements, VkMemoryPropertyFlagBits memoryProperty, Tr2PrimaryRenderContextAL& renderContext, VkMemoryAllocateFlags allocateFlags = 0 );
	ALResult CreateBuffer( VkBuffer& buffer, VkDeviceMemory& memory, size_t size, VkBufferUsageFlags usage, VkMemoryPropertyFlagBits memoryProperty, Tr2PrimaryRenderContextAL& renderContext );
	// A buffer whose memory comes from the render context's block pools (Tr2MemoryBlocksVulkan),
	// bound at the range's offset. `memoryUsage` only decides where the memory statistics count it.
	// On failure both handles come back empty. Release with DestroyLaterVulkan( buffer ) and then
	// FreeMemoryRangeLaterVulkan( range ), or at teardown, with the device idle, with
	// vkDestroyBuffer and then Tr2MemoryBlocksVulkan::Free.
	ALResult CreatePooledBufferVulkan( VkBuffer& buffer, MemoryRangeVulkan& range, VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags memoryProperty, MemoryUsageVulkan memoryUsage, Tr2PrimaryRenderContextAL& renderContext );
	ALResult CreateImage( VkImage& image, VkDeviceMemory& memory, const Tr2BitmapDimensions& desc, const Tr2MsaaDesc& msaa, VkImageUsageFlags usage, VkImageCreateFlags flags, VkMemoryPropertyFlagBits memoryProperty, Tr2PrimaryRenderContextAL& renderContext );

	// The pipeline stage and access mask that go with an image layout. Every barrier in
	// this backend used to spell both out by hand at the call site, which is how the
	// backend ended up transitioning some images and simply not others: there was no one
	// place that knew what a layout implies. Callers now name only the layout they want.
	//
	// These are the conservative pairings, not the tightest ones. A tighter srcStage for
	// a known producer would be faster; getting it wrong is a data race that validation
	// cannot always see, so the wide mask is the right default until something measures.
	// TRINITY_DRAW_LOG=1, read once. The render context prints its per-scene tally under it;
	// the texture prints its layout discards and copies under the same switch, so one variable
	// turns on everything that answers "what did this frame actually do".
	bool DrawLogEnabledVulkan();
	// TRINITY_BINDING_STATS=<frames>, read once: the window of frames the primary render context
	// summarises the descriptor-set binding cost over, or 0 when the stats are off. The bindings
	// time their set writes only while it is non-zero.
	uint32_t BindingStatsWindowVulkan();

	// A 64-bit hash of `size` bytes, for keys that are also compared in full: equal hashes do
	// not prove equal keys.
	uint64_t HashBytesVulkan( const void* data, size_t size );
	// A number no earlier call in this process returned, never 0. Names an object in the key of a
	// cache that outlives the object: its address would name the next object made there too.
	uint64_t NewObjectIdVulkan();
	const char* LayoutNameVulkan( VkImageLayout layout );

	// TRINITY_DRAW_LOG=1 only. A 32x32 box at the centre of `image` is copied into a probe
	// buffer NOW (the image must be in TRANSFER_SRC_OPTIMAL), and its contents are read back
	// and logged from a later frame, once the GPU has rendered this one -- so it costs no
	// stall. One probe in flight at a time; a request while one is pending is dropped.
	// `name` is only for the log line.
	void RecordProbeVulkan( Tr2PrimaryRenderContextAL& owner, VkCommandBuffer commandBuffer, VkImage image, VkImageAspectFlags aspect, uint32_t width, uint32_t height, const char* name );
	void ReadPendingProbeVulkan( Tr2PrimaryRenderContextAL& owner );
	void CountDispatchVulkan();
	uint32_t TakeDispatchCountVulkan();
	// A synchronized MapForWriting / UpdateBuffer landed its copy: how many bytes, and whether
	// recording it had to close a render pass that was open (a store and a reload on a tiler).
	void NoteSyncMapVulkan( uint64_t bytes, bool brokePass );
	void TakeSyncMapStatsVulkan( uint32_t& maps, uint64_t& bytes, uint32_t& passBreaks );

	void GetLayoutStageAccessVulkan( VkImageLayout layout, VkPipelineStageFlags2& stage, VkAccessFlags2& access );

	// Colour formats get the colour aspect, depth formats get depth (plus stencil where
	// the format has one). Barriers and image views both need this and both used to
	// hardcode VK_IMAGE_ASPECT_COLOR_BIT, which is why nothing depth-shaped worked.
	VkImageAspectFlags GetAspectMaskVulkan( VkFormat format );

	// The texel extent of one mip, for `VkBufferImageCopy::imageExtent`.
	//
	// NOT BitmapDimensions::GetMipWidth/GetMipHeight, which is the trap this exists to close.
	// Those round a compressed mip UP to a whole block, because they answer the *storage*
	// question -- a 2x2 BC2 mip really does occupy one whole 4x4 block, and DX12 wants exactly
	// that number in D3D12_SUBRESOURCE_FOOTPRINT. Vulkan wants the other number: imageExtent is
	// counted in texels of the destination subresource and must fit inside it
	// (VUID-vkCmdCopyBufferToImage-imageSubresource-07971/07972). A copy region is allowed to
	// end on a partial block precisely when it ends at the mip's edge, which is the case here.
	//
	// Passing the block-rounded value cost 168 validation errors in a single shippreview frame
	// -- every one of them on the 2x2 and 1x1 tail mips of the scene's BC2 cube maps, which is
	// why nothing smaller than a cube map with a full mip chain ever showed it.
	//
	// Depth comes straight from GetMipDepth: it is never block-aligned (no 3D block format is
	// mapped here) and is 1 for everything that is not TEX_TYPE_3D.
	//
	// Returns a zero extent for a level past the chain, keeping GetMipWidth's own convention.
	VkExtent3D GetCopyTexelExtentVulkan( const Tr2BitmapDimensions& desc, uint32_t level );

}