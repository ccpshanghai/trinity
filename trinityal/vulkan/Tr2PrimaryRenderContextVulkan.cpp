// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#include <chrono>

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "Tr2PrimaryRenderContextVulkan.h"
#include "Tr2RtUtilitiesVulkan.h"
#include "Tr2VideoAdapterInfoALVulkan.h"
#include "ALLog.h"
#include "VkResult.h"
#include "ITr2RenderContextEvents.h"
#include "Tr2AdapterStructures.h"
#include "UtilitiesVulkan.h"
#include "Tr2TextureALVulkan.h"
#include "Tr2FramePacerVulkan.h"

#include <cstdio>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#ifndef _WIN32
// fopen_s is the spelling the rest of the codebase uses for file I/O, because MSVC
// deprecates fopen (C4996) and this target now compiles under -WX. It is Annex K,
// which MSVC has and bionic does not. carbon-core fills that gap for every non-MSVC
// build: CcpSecureCrt.h declares `int fopen_s( FILE**, const char*, const char* )`
// (and the other *_s spellings) and CcpCore, which this target links PUBLIC,
// defines them. A local static shim here collided with that declaration the first
// time this file met NDK clang (static-after-non-static, then ambiguous calls), so
// the header is the shim. Leaves *stream null on failure like the real one.
#include <CcpSecureCrt.h>
#endif

// getenv, for the pipeline cache's directory below. Named here rather than relied on from
// whatever StdAfx pulled in, because the one call site is a one-line helper and a build that
// lost the transitive include would fail on it rather than on anything that explains it.
#include <cstdlib>

// Defined in ALResult.cpp beside g_requestDeviceDebugLayer, and declared here the same
// way that one is: null means the pipeline cache is not persisted.
extern const char* g_pipelineCacheDirectory;

// Written by CreateDevice below, read by the round-trip test. Also in ALResult.cpp.
extern size_t g_pipelineCacheBytesLoaded;

uint32_t g_bufferRingSlotCapVulkan = 4096;
bool g_bufferRingNoOverwriteVulkan = true;
bool g_bindingCacheVulkan = true;
bool g_dynamicConstantsVulkan = true;

namespace
{
	// Ten seconds. Long enough that no amount of validation-layer overhead reaches it --
	// the old one-second budget did, which is what BeginFrame's comment is about -- and
	// bounded so that a hung GPU on a platform without a TDR still terminates.
	const uint64_t FRAME_FENCE_TIMEOUT_NS = 10000000000ull;

	bool FindPresentableQueues( VkPhysicalDevice device, VkSurfaceKHR surface, uint32_t& graphicsQueue, uint32_t& presentQueue )
	{
		graphicsQueue = 0xffffffff;
		presentQueue = 0xffffffff;

		std::vector<VkQueueFamilyProperties> queue_family_properties;
		TrinityALImpl::QueryArrayNoFail( &vkGetPhysicalDeviceQueueFamilyProperties, device, queue_family_properties );
		if( queue_family_properties.empty() )
		{
			return false;
		}

		std::vector<VkBool32> presentSupport( queue_family_properties.size() );

		for( uint32_t j = 0; j < uint32_t( queue_family_properties.size() ); ++j )
		{
			vkGetPhysicalDeviceSurfaceSupportKHR( device, j, surface, &presentSupport[j] );

			if( ( queue_family_properties[j].queueCount > 0 ) && ( queue_family_properties[j].queueFlags & VK_QUEUE_GRAPHICS_BIT ) )
			{
				if( graphicsQueue == 0xffffffff )
				{
					graphicsQueue = j;
				}
				if( presentSupport[j] )
				{
					graphicsQueue = j;
					presentQueue = j;
					return true;
				}
			}
		}
		if( graphicsQueue == 0xffffffff )
		{
			return false;
		}
		for( uint32_t i = 0; i < uint32_t( queue_family_properties.size() ); ++i )
		{
			if( presentSupport[i] )
			{
				presentQueue = i;
				return true;
			}
		}
		return false;
	}

	uint32_t GetSwapChainNumImages( VkSurfaceCapabilitiesKHR &surfaceCapabilities ) 
	{
		// Set of images defined in a swap chain may not always be available for application to render to:
		// One may be displayed and one may wait in a queue to be presented
		// If application wants to use more images at the same time it must ask for more images
		uint32_t count = surfaceCapabilities.minImageCount + 1;
		if( ( surfaceCapabilities.maxImageCount > 0 ) && ( count > surfaceCapabilities.maxImageCount ) ) 
		{
			count = surfaceCapabilities.maxImageCount;
		}
		return count;
	}

	// mode.format is the requested back buffer format, and dx11 honours it:
	// SafeConvertD3DBackBufferFormat feeds it straight into DXGI_SWAP_CHAIN_DESC and only
	// substitutes a default for UNKNOWN and B8G8R8X8.
	//
	// This used to ignore the request entirely and always prefer R8G8B8A8_UNORM, while
	// AssignFromSwapChainVulkan went on building the back buffer image views -- and
	// therefore the render pass attachment descriptions -- from mode.format, which the
	// tests leave at the B8G8R8A8_UNORM that GetAdapterDisplayMode reports. A
	// B8G8R8A8_UNORM view over an R8G8B8A8_UNORM image: 93 of the suite's 117 validation
	// errors were VUID-VkImageViewCreateInfo-image-01762, and every one of them was this
	// line. Undefined behaviour, and the shape it takes on a driver that lets it through is
	// red and blue swapped in every presented frame -- which no test here could catch,
	// because nothing on this backend compares back buffer pixels against a reference.
	VkSurfaceFormatKHR GetSwapChainFormat( const std::vector<VkSurfaceFormatKHR>& surfaceFormats, Tr2RenderContextEnum::PixelFormat requested )
	{
		const VkFormat requestedFormat = TrinityALImpl::GetVulkanFormat( requested );

		// A single VK_FORMAT_UNDEFINED entry means the surface has no preference and
		// anything goes, so the request wins outright.
		if( ( surfaceFormats.size() == 1 ) && ( surfaceFormats[0].format == VK_FORMAT_UNDEFINED ) )
		{
			VkSurfaceFormatKHR fmt = {
				requestedFormat != VK_FORMAT_UNDEFINED ? requestedFormat : VK_FORMAT_B8G8R8A8_UNORM,
				VK_COLOR_SPACE_SRGB_NONLINEAR_KHR
			};
			return fmt;
		}

		// What was asked for, then the two ubiquitous 8-bit orderings, then whatever the
		// surface listed first. Every fallback changes the format the back buffer reports,
		// which is why the caller sets out.mode.format from the answer and not the request.
		//
		// The colour space is pinned as well as the format. This surface lists
		// A2B10G10R10_UNORM_PACK32 twice, once for HDR10_ST2084 and once for
		// SRGB_NONLINEAR, and matching on format alone would take whichever came first.
		const VkFormat preferred[] = { requestedFormat, VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM };
		for( size_t p = 0; p < sizeof( preferred ) / sizeof( preferred[0] ); ++p )
		{
			if( preferred[p] == VK_FORMAT_UNDEFINED )
			{
				continue;
			}
			for( auto surfaceFormat = begin( surfaceFormats ); surfaceFormat != end( surfaceFormats ); ++surfaceFormat )
			{
				if( surfaceFormat->format == preferred[p] && surfaceFormat->colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR )
				{
					return *surfaceFormat;
				}
			}
		}

		return surfaceFormats[0];
	}

	VkExtent2D GetSwapChainExtent( VkSurfaceCapabilitiesKHR &surfaceCapabilities ) 
	{
		// Special value of surface extent is width == height == -1
		// If this is so we define the size by ourselves but it must fit within defined confines
		if( surfaceCapabilities.currentExtent.width == -1 ) 
		{
			VkExtent2D swap_chain_extent = { 640, 480 };
			if( swap_chain_extent.width < surfaceCapabilities.minImageExtent.width ) 
			{
				swap_chain_extent.width = surfaceCapabilities.minImageExtent.width;
			}
			if( swap_chain_extent.height < surfaceCapabilities.minImageExtent.height ) 
			{
				swap_chain_extent.height = surfaceCapabilities.minImageExtent.height;
			}
			if( swap_chain_extent.width > surfaceCapabilities.maxImageExtent.width ) 
			{
				swap_chain_extent.width = surfaceCapabilities.maxImageExtent.width;
			}
			if( swap_chain_extent.height > surfaceCapabilities.maxImageExtent.height ) 
			{
				swap_chain_extent.height = surfaceCapabilities.maxImageExtent.height;
			}
			return swap_chain_extent;
		}

		// Most of the cases we define size of the swap_chain images equal to current window's size
		return surfaceCapabilities.currentExtent;
	}

	VkImageUsageFlags GetSwapChainUsageFlags( VkSurfaceCapabilitiesKHR &surface_capabilities ) 
	{
		// Color attachment flag must always be supported
		// We can define other usage flags but we always need to check if they are supported
		if( surface_capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT ) 
		{
			VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
			// TRANSFER_SRC as well, when the surface offers it: reading the presented image back
			// is a vkCmdCopyImage with the back buffer as the *source*, and the back buffer is
			// a swap-chain image, whose usage comes from here rather than from
			// Tr2TextureAL::Create (which sets both transfer bits unconditionally). Without
			// this bit the read-back was VUID-vkCmdCopyImage-aspect-06662 for the copy and
			// VUID-VkImageMemoryBarrier2-oldLayout-01212 twice for the transition into and out
			// of TRANSFER_SRC_OPTIMAL -- three errors per capture, on a path that only
			// Tr2HostBitmap and the screenshot probes take, which is why it stayed hidden until
			// something was worth capturing.
			if( surface_capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT )
			{
				usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
			}
			return usage;
		}
		return static_cast<VkImageUsageFlags>( -1 );
	}

	VkSurfaceTransformFlagBitsKHR GetSwapChainTransform( VkSurfaceCapabilitiesKHR &surface_capabilities ) 
	{
		// Sometimes images must be transformed before they are presented (i.e. due to device's orienation
		// being other than default orientation)
		// If the specified transform is other than current transform, presentation engine will transform image
		// during presentation operation; this operation may hit performance on some platforms
		// Here we don't want any transformations to occur so if the identity transform is supported use it
		// otherwise just use the same transform as current transform
		//
		// 2026-09-11: TRINITY_SWAPCHAIN_TRANSFORM=current forces currentTransform, i.e. asks the
		// presentation engine to do nothing. On a portrait-natural device running a landscape
		// app this renders the content rotated, but it measures what the mismatched transform
		// costs -- docs/spikes/artifacts/m6-android-fps-rotation-20260911.txt.
		const char* forced = getenv( "TRINITY_SWAPCHAIN_TRANSFORM" );
		if( forced && strcmp( forced, "current" ) == 0 )
		{
			return surface_capabilities.currentTransform;
		}
		if( surface_capabilities.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR ) 
		{
			return VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
		}
		else 
		{
			return surface_capabilities.currentTransform;
		}
	}

	VkCompositeAlphaFlagBitsKHR GetSwapChainCompositeAlpha( VkSurfaceCapabilitiesKHR& surface_capabilities )
	{
		// OPAQUE is the meaning we want -- the AL never composites the window against
		// what is behind it -- but a surface is only required to support *some* bit,
		// not that one. Android surfaces commonly report INHERIT alone (the Adreno 740
		// does), where the compositor decides and an opaque window ends up opaque
		// anyway. Prefer OPAQUE, then INHERIT, then whatever the surface does support:
		// passing an unsupported bit is VUID-VkSwapchainCreateInfoKHR-compositeAlpha-01280.
		const VkCompositeAlphaFlagBitsKHR preferred[] = {
			VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
			VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
			VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
			VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
		};
		for( auto bit : preferred )
		{
			if( surface_capabilities.supportedCompositeAlpha & bit )
			{
				return bit;
			}
		}
		return VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	}

	VkPresentModeKHR GetSwapChainPresentMode( Tr2RenderContextEnum::PresentInterval interval, std::vector<VkPresentModeKHR> &present_modes ) 
	{
		if( interval == Tr2RenderContextEnum::PRESENT_INTERVAL_IMMEDIATE )
		{
			if( std::find( begin( present_modes ), end( present_modes ), VK_PRESENT_MODE_IMMEDIATE_KHR ) != end( present_modes ) )
			{
				return VK_PRESENT_MODE_IMMEDIATE_KHR;
			}
			if( std::find( begin( present_modes ), end( present_modes ), VK_PRESENT_MODE_MAILBOX_KHR ) != end( present_modes ) )
			{
				return VK_PRESENT_MODE_MAILBOX_KHR;
			}
		}
		if( std::find( begin( present_modes ), end( present_modes ), VK_PRESENT_MODE_FIFO_KHR ) != end( present_modes ) )
		{
			return VK_PRESENT_MODE_FIFO_KHR;
		}
		return static_cast<VkPresentModeKHR>( -1 );
	}

	struct SwapChainObjects
	{
		VkSwapchainKHR swapChain;
		std::vector<VkImage> backBuffers;
		std::vector<VkSemaphore> finishedRenderingSemaphores;

		// What was actually created, which is not necessarily what was asked for -- see the
		// extent note in BuildSwapChain.
		Tr2DisplayModeInfo mode;
		VkExtent2D extent;
		VkSurfaceTransformFlagBitsKHR transform;
		VkPresentModeKHR presentMode;

		SwapChainObjects() : swapChain( VK_NULL_HANDLE ), extent{ 0, 0 }, transform( VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR ), presentMode( VK_PRESENT_MODE_MAX_ENUM_KHR ) {}
	};

	// The extent comes from the surface, not from the parameters.
	//
	// When currentExtent is not the "application chooses" sentinel it is the *only*
	// legal imageExtent, and on Win32 and Android it is always the real client area.
	// This used to pass parameters.mode straight through, which asked for 1920x1080
	// against a 640x480 window: eighteen VUID-VkSwapchainCreateInfoKHR-imageExtent
	// violations across eight tests, two of which were green because the back buffer
	// reported the *request* rather than what exists.
	//
	// So the AL's mode is a request, not a guarantee. DXGI can honour it because a DXGI
	// swapchain's buffers are independent of the window and scale at present time;
	// Vulkan has no equivalent without VK_KHR_swapchain_maintenance1, and emulating it
	// means rendering offscreen and blitting. That is a separate decision, and until it
	// is taken the back buffer reports what was actually created.
	//
	// Shared by BuildSwapChain and SwapChainMatchesSurfaceVulkan so "what would we build"
	// and "what did we build" are answered by the same arithmetic.
	VkExtent2D ChooseSwapChainExtent( const VkSurfaceCapabilitiesKHR& surfaceCapabilities, const Tr2PresentParametersAL& parameters )
	{
		VkExtent2D desiredExtent = { parameters.mode.width, parameters.mode.height };
		if( surfaceCapabilities.currentExtent.width != 0xFFFFFFFF )
		{
			desiredExtent = surfaceCapabilities.currentExtent;
		}
		else
		{
			if( desiredExtent.width < surfaceCapabilities.minImageExtent.width )   desiredExtent.width = surfaceCapabilities.minImageExtent.width;
			if( desiredExtent.height < surfaceCapabilities.minImageExtent.height ) desiredExtent.height = surfaceCapabilities.minImageExtent.height;
			if( desiredExtent.width > surfaceCapabilities.maxImageExtent.width )   desiredExtent.width = surfaceCapabilities.maxImageExtent.width;
			if( desiredExtent.height > surfaceCapabilities.maxImageExtent.height ) desiredExtent.height = surfaceCapabilities.maxImageExtent.height;
		}
		return desiredExtent;
	}

	// The single place that decides swapchain parameters. CreateDevice and every rebuild go
	// through it, so the two cannot drift on format, image count or present mode.
	ALResult BuildSwapChain(
		VkDevice device,
		VkPhysicalDevice physicalDevice,
		VkSurfaceKHR surface,
		const Tr2PresentParametersAL& parameters,
		VkSwapchainKHR oldSwapChain,
		bool mutableFormat,
		SwapChainObjects& out )
	{
		VkSurfaceCapabilitiesKHR surfaceCapabilities;
		CR_RETURN_HR( Vk2Al( vkGetPhysicalDeviceSurfaceCapabilitiesKHR( physicalDevice, surface, &surfaceCapabilities ) ) );

		std::vector<VkSurfaceFormatKHR> surfaceFormats;
		FORWARD_HR( TrinityALImpl::QueryArrayNotEmpty( &vkGetPhysicalDeviceSurfaceFormatsKHR, physicalDevice, surface, surfaceFormats ) );

		std::vector<VkPresentModeKHR> presentModes;
		FORWARD_HR( TrinityALImpl::QueryArrayNotEmpty( &vkGetPhysicalDeviceSurfacePresentModesKHR, physicalDevice, surface, presentModes ) );

		// See ChooseSwapChainExtent for why the surface, not the parameters, decides this.
		const VkExtent2D desiredExtent = ChooseSwapChainExtent( surfaceCapabilities, parameters );

		// A zero extent means the window is minimised. There is nothing legal to create, and
		// the caller has to try again later rather than treat it as a hard failure.
		if( desiredExtent.width == 0 || desiredExtent.height == 0 )
		{
			return S_FALSE;
		}

		const uint32_t desiredImageCount = GetSwapChainNumImages( surfaceCapabilities );
		const VkSurfaceFormatKHR desiredFormat = GetSwapChainFormat( surfaceFormats, parameters.mode.format );
		const VkImageUsageFlags desiredUsage = GetSwapChainUsageFlags( surfaceCapabilities );
		const VkSurfaceTransformFlagBitsKHR desiredTransform = GetSwapChainTransform( surfaceCapabilities );
		const VkCompositeAlphaFlagBitsKHR desiredCompositeAlpha = GetSwapChainCompositeAlpha( surfaceCapabilities );
		const VkPresentModeKHR desiredPresentMode = GetSwapChainPresentMode( parameters.presentInterval, presentModes );

		if( static_cast<int>( desiredUsage ) == -1 || static_cast<int>( desiredPresentMode ) == -1 )
		{
			return E_FAIL;
		}

		VkSwapchainCreateInfoKHR swapChainCreateInfo = {
			VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
			nullptr,
			0,
			surface,
			desiredImageCount,
			desiredFormat.format,
			desiredFormat.colorSpace,
			desiredExtent,
			1,
			desiredUsage,
			VK_SHARING_MODE_EXCLUSIVE,
			0,
			nullptr,
			desiredTransform,
			desiredCompositeAlpha,
			desiredPresentMode,
			VK_TRUE,
			// Handing the old swapchain over lets the driver reuse what it can and avoids a
			// blank window on some platforms. It also means the old one must be destroyed
			// after this call, and never presented to again.
			oldSwapChain
		};

		// RS_SRGBWRITEENABLE's mechanism (section 24e): the swapchain images get an sRGB
		// sibling view, so writes through it encode on the way out while presentation
		// still sees the UNORM format it chose. MUTABLE_FORMAT_BIT requires the complete
		// list of view formats up front, which is also what lets the driver keep its
		// framebuffer compression. Skipped when the format has no same-class sibling;
		// AssignFromSwapChainVulkan makes the same two-part check when it builds views.
		VkFormat viewFormats[2] = { desiredFormat.format, TrinityALImpl::GetSrgbCounterpartVulkan( desiredFormat.format ) };
		VkImageFormatListCreateInfo formatList = { VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO };
		formatList.viewFormatCount = 2;
		formatList.pViewFormats = viewFormats;
		if( mutableFormat && viewFormats[1] != VK_FORMAT_UNDEFINED )
		{
			swapChainCreateInfo.flags |= VK_SWAPCHAIN_CREATE_MUTABLE_FORMAT_BIT_KHR;
			swapChainCreateInfo.pNext = &formatList;
		}

		CR_RETURN_HR( Vk2Al( vkCreateSwapchainKHR( device, &swapChainCreateInfo, nullptr, &out.swapChain ) ) );
		out.presentMode = desiredPresentMode;

		CR_RETURN_HR( TrinityALImpl::QueryArray( &vkGetSwapchainImagesKHR, device, out.swapChain, out.backBuffers ) );

		VkSemaphoreCreateInfo semaphoreInfo = {
			VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
			nullptr,
			0
		};

		// One per image, not one per virtual frame -- see the member's comment. The count is
		// whatever the driver actually handed back, which need not be the number we asked for
		// and need not equal VIRTUAL_FRAMES.
		out.finishedRenderingSemaphores.resize( out.backBuffers.size(), VK_NULL_HANDLE );
		for( size_t i = 0; i < out.finishedRenderingSemaphores.size(); ++i )
		{
			CR_RETURN_HR( Vk2Al( vkCreateSemaphore( device, &semaphoreInfo, nullptr, &out.finishedRenderingSemaphores[i] ) ) );
		}

		out.mode = parameters.mode;
		out.mode.width = desiredExtent.width;
		out.mode.height = desiredExtent.height;
		out.extent = desiredExtent;
		out.transform = desiredTransform;

		// The back buffer image views, and every render pass attachment description that
		// references them, are built from out.mode.format -- so it has to name the format
		// the swapchain was actually created with rather than the one that was asked for.
		out.mode.format = TrinityALImpl::GetAlPixelFormat( desiredFormat.format );
		if( out.mode.format == Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN )
		{
			// A presentable format the AL has no name for. Carrying on would build views
			// from PIXEL_FORMAT_UNKNOWN and put back exactly the mismatch this replaced,
			// so fail here instead. The preference list above chose the format, so this is
			// a gap in GetAlPixelFormat and wants fixing there.
			return E_FAIL;
		}
		return S_OK;
	}

	ALResult CreatePresentationSurface( VkInstance instance, Tr2WindowHandle window, VkSurfaceKHR& surface )
	{
		if( window == 0 )
		{
			surface = VK_NULL_HANDLE;
			return S_OK;
		}
#if defined( VK_USE_PLATFORM_WIN32_KHR )
		VkWin32SurfaceCreateInfoKHR surfacecreateInfo = {
			VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR,
			nullptr,
			0,
			GetModuleHandle( nullptr ),
			window
		};
		CR_RETURN_HR( Vk2Al( vkCreateWin32SurfaceKHR( instance, &surfacecreateInfo, nullptr, &surface ) ) );
#elif defined( VK_USE_PLATFORM_ANDROID_KHR )
		VkAndroidSurfaceCreateInfoKHR surfacecreateInfo = {
			VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR,
			nullptr,
			0,
			reinterpret_cast<ANativeWindow*>( window )
		};
		CR_RETURN_HR( Vk2Al( vkCreateAndroidSurfaceKHR( instance, &surfacecreateInfo, nullptr, &surface ) ) );
#elif defined( VK_USE_PLATFORM_WAYLAND_KHR )
		// The shell owns this for the SDL window's lifetime and passes its address
		// as Tr2WindowHandle. Layout is wl_display* then wl_surface*. Trinity reads
		// the pointers and does not free them. window == 0 is handled above.
		struct CarbonWaylandWindow
		{
			struct wl_display* display;
			struct wl_surface* surface;
		};
		const auto* wayland = reinterpret_cast<const CarbonWaylandWindow*>( static_cast<uintptr_t>( window ) );
		if( !wayland || !wayland->display || !wayland->surface )
		{
			surface = VK_NULL_HANDLE;
			return E_FAIL;
		}
		VkWaylandSurfaceCreateInfoKHR surfacecreateInfo = {
			VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR,
			nullptr,
			0,
			wayland->display,
			wayland->surface
		};
		const VkResult created = vkCreateWaylandSurfaceKHR( instance, &surfacecreateInfo, nullptr, &surface );
		if( created != VK_SUCCESS )
		{
			CCP_AL_LOGERR( "vkCreateWaylandSurfaceKHR failed (%d); VK_KHR_wayland_surface was rejected. Not creating an X11 surface.", int( created ) );
			return Vk2Al( created );
		}
#else
		static_assert( false, "Define swapchain creation for this platform here" );
#endif
		return S_OK;
	}
}

Tr2PrimaryRenderContextAL::FrameData::FrameData()
	:commandBuffer( VK_NULL_HANDLE ),
	imageAvailableSemaphore( VK_NULL_HANDLE ),
	fence( VK_NULL_HANDLE ),
	submittedFrame( 0 ),
	fencePending( false )
{
}


Tr2PrimaryRenderContextAL::Tr2PrimaryRenderContextAL()
	:m_events( nullptr ),
	m_device( VK_NULL_HANDLE ),
	m_physicalDevice( VK_NULL_HANDLE ),
	m_graphicsQueue( VK_NULL_HANDLE ),
	m_presentQueue( VK_NULL_HANDLE ),
	m_graphicsQueueFamilyIndex( 0xffffffffu ),
	m_surface( VK_NULL_HANDLE ),
	m_swapChain( VK_NULL_HANDLE ),
	m_currentImage( 0 ),
	m_zeroBuffer( VK_NULL_HANDLE ),
	m_zeroBufferMemory( VK_NULL_HANDLE ),
	m_frameIndex( 0 ),
	m_acquireWaited( false ),
	m_commandBufferRecording( false ),
	m_recordingFrame( 0 ),
	m_flushedFrame( 0 ),
	m_flushCount( 0 ),
	m_renderedFrameCache( 0 ),
	m_bufferRingEvents(),
	m_pipelinesCreated(),
	m_pipelinesPrepared(),
	m_initialRenameSlots( 4 ),
	m_uploadReserve( 0 ),
	m_needsSwapChainRebuild( false ),
	m_vkCmdBeginRendering( nullptr ),
	m_vkCmdEndRendering( nullptr ),
	m_vkCmdPipelineBarrier2( nullptr ),
	m_vkQueueSubmit2( nullptr ),
	m_swapChainMutableFormat( false ),
	m_dummySampler( VK_NULL_HANDLE )
{
	m_defaultBackBuffer.m_texture = std::make_shared<TrinityALImpl::Tr2TextureAL>();
}

Tr2PrimaryRenderContextAL::~Tr2PrimaryRenderContextAL()
{
	Destroy();
}

namespace
{
	// Where the cache lives: the host's explicit choice first (g_pipelineCacheDirectory, which
	// the test hosts set), else TRINITY_PIPELINE_CACHE_DIR from the environment, else nowhere
	// and no persistence at all.
	//
	// The environment exists because the app shell has no C++ path into this extension module
	// -- the only export is PyInit__trinity_vulkan -- so a variable is how it asks (spec §6.1).
	// The global winning keeps PipelineCache.cpp's ScopedPipelineCacheDirectory meaning what it
	// says: a test that points the cache at its own temp directory must not be overridden by
	// whatever the machine happens to have in its environment.
	//
	// Read on every call rather than cached: a test sets the variable after this translation
	// unit is loaded, and one-shot initialisation would answer with what the environment held
	// at load time. The cost is a getenv per device creation and per teardown, not per frame.
	const char* PipelineCacheDirectory()
	{
		if( g_pipelineCacheDirectory )
		{
			return g_pipelineCacheDirectory;
		}
		const char* fromEnv = getenv( "TRINITY_PIPELINE_CACHE_DIR" );
		return ( fromEnv && *fromEnv ) ? fromEnv : nullptr;
	}

	// The blob's name has to identify the device it was built for, because a cache from
	// another GPU is worse than none: vkCreatePipelineCache is allowed to accept it and
	// then quietly ignore every entry. The UUID check below is the authoritative one --
	// this is just so two devices on one machine do not overwrite each other.
	std::string PipelineCachePath( const VkPhysicalDeviceProperties& properties )
	{
		char name[128];
		snprintf( name, sizeof( name ), "/TrinityALVkPipelineCache-%u-%u.bin",
			properties.vendorID, properties.deviceID );
		return std::string( PipelineCacheDirectory() ) + name;
	}

	// A blob whose header does not match this device must be dropped rather than handed to
	// the driver. The header is the first 32 bytes and its layout is fixed by the spec
	// (VkPipelineCacheHeaderVersionOne), so this can be read without trusting the rest.
	bool PipelineCacheBlobMatches( const std::vector<uint8_t>& blob, const VkPhysicalDeviceProperties& properties )
	{
		if( blob.size() <= 32 )
		{
			return false;
		}
		uint32_t headerSize = 0, headerVersion = 0, vendorID = 0, deviceID = 0;
		memcpy( &headerSize, &blob[0], 4 );
		memcpy( &headerVersion, &blob[4], 4 );
		memcpy( &vendorID, &blob[8], 4 );
		memcpy( &deviceID, &blob[12], 4 );
		return headerSize == 32
			&& headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE
			&& vendorID == properties.vendorID
			&& deviceID == properties.deviceID
			&& memcmp( &blob[16], properties.pipelineCacheUUID, VK_UUID_SIZE ) == 0;
	}
}

ALResult Tr2PrimaryRenderContextAL::CreateDevice(
	uint32_t adapter,
	Tr2WindowHandle  focusWindow,
	const Tr2PresentParametersAL& presentationParameters )
{
	// Before Destroy, which queues what the old device still holds.
	NoteRenderThreadVulkan();
	Destroy();

	VkInstance instance;
	FORWARD_HR( TrinityALImpl::GetVulkanInstance( instance ) );
	TrinityALImpl::VulkanDeviceInfo physicalDevice;
	FORWARD_HR( TrinityALImpl::GetPhysicalDevice( adapter, physicalDevice ) );

	const bool isWindowless = ( focusWindow == 0 ) && presentationParameters.software;

	VkDevice device = VK_NULL_HANDLE;
	ON_BLOCK_EXIT( [=] { if( device != VK_NULL_HANDLE ) vkDestroyDevice( device, nullptr ); } );
	VkSurfaceKHR surface = VK_NULL_HANDLE;
	ON_BLOCK_EXIT( [=] { if( surface != VK_NULL_HANDLE ) vkDestroySurfaceKHR( instance, surface, nullptr ); } );
	VkSwapchainKHR swapChain = VK_NULL_HANDLE;
	ON_BLOCK_EXIT( [=] { if( swapChain != VK_NULL_HANDLE ) vkDestroySwapchainKHR( device, swapChain, nullptr ); } );
	std::vector<VkImage> backBuffers;
	std::vector<VkSemaphore> finishedRenderingSemaphores;

	uint32_t graphicsQueue = physicalDevice.graphicsQueue;
	uint32_t presentQueue = graphicsQueue;

	if( !isWindowless )
	{
		// Tr2WindowHandle is HWND on Windows and uintptr_t elsewhere (StdAfx.h); on
		// Android the host layer hands the ANativeWindow* it got from the Java Surface
		// through it. Lifetime is the caller's problem exactly as an HWND's is: the
		// window must outlive the surface. Surface loss (background) is a new
		// ANativeWindow, which SetPresentParameters rebuilds via RecreateSurfaceVulkan
		// rather than a new device. Rotation with configChanges keeps the same window.
		CR_RETURN_HR( CreatePresentationSurface( instance, focusWindow, surface ) );
		if( !FindPresentableQueues( physicalDevice.device, surface, graphicsQueue, presentQueue ) )
		{
			CCP_AL_LOGERR( "Could not find graphics queues for the selected device" );
			return E_FAIL;
		}
	}

	std::vector<VkDeviceQueueCreateInfo> queueCreateInfos;
	std::vector<float> queuePriorities;
	queuePriorities.push_back( 1 );

	VkDeviceQueueCreateInfo graphicsQueueInfo = {
		VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
		nullptr,
		0,
		graphicsQueue,
		uint32_t( queuePriorities.size() ),
		&queuePriorities[0]
	};
	queueCreateInfos.push_back( graphicsQueueInfo );
	if( graphicsQueue != presentQueue )
	{
		VkDeviceQueueCreateInfo presentQueueInfo = {
			VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
			nullptr,
			0,
			presentQueue,
			uint32_t( queuePriorities.size() ),
			&queuePriorities[0]
		};
		queueCreateInfos.push_back( presentQueueInfo );
	}

	std::vector<const char*> extensions;
	extensions.push_back( VK_KHR_SWAPCHAIN_EXTENSION_NAME );
	extensions.push_back( VK_KHR_MAINTENANCE1_EXTENSION_NAME );

	// Dynamic rendering is how every pass is recorded -- there is no VkRenderPass path to
	// fall back to, so a device that cannot do it cannot run this backend, and the honest
	// answer is a clean failure here rather than an invalid begin later. It is core in
	// 1.3; below that it is VK_KHR_dynamic_rendering and has to be named at device
	// creation. Its dependencies are core from 1.2, which is as far down as this reaches:
	// a 1.1 device that has the extension also needs VK_KHR_depth_stencil_resolve and
	// VK_KHR_create_renderpass2 spelled out, and no target of this backend is in that
	// bracket -- Android's floor is 1.3-or-extension-on-1.2 in practice, and desktop
	// drivers this century are 1.3.
	// synchronization2 rides the same policy: every barrier and submit in the backend is
	// the 2 form, so it is required, not preferred. Same version bracket, same clean
	// failure.
	// shaderDemoteToHelperInvocation: what dxc emits for `discard` (OpDemoteToHelperInvocation,
	// capability DemoteToHelperInvocation; the shaders are vulkan1.1 with
	// SPV_EXT_demote_to_helper_invocation since 2026-11-29, vulkan1.3 before), so every
	// effect with a discard declares it and vkCreateShaderModule refuses the module unless the
	// feature is enabled -- VUID-VkShaderModuleCreateInfo-pCode-08740, twelve modules per
	// shippreview frame on the S23 (2026-09-10). Core in 1.3 and required there, so on the
	// devices this backend runs on it is always reported; queried anyway, and enabled only if so.
	// textureCompressionASTC_HDR: the half-float ASTC formats (HDR cube maps). Core in 1.3 as an
	// optional feature; below 1.3 it is VK_EXT_texture_compression_astc_hdr, which no device this
	// backend targets needs, so it is only queried on 1.3 (the struct is not legal in the chain
	// otherwise) and reported 0 below that.
	const bool astcHdrQueryable = physicalDevice.properties.apiVersion >= VK_API_VERSION_1_3;
	VkPhysicalDeviceTextureCompressionASTCHDRFeatures supportedAstcHdr = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TEXTURE_COMPRESSION_ASTC_HDR_FEATURES };
	VkPhysicalDeviceShaderDemoteToHelperInvocationFeatures supportedDemote = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DEMOTE_TO_HELPER_INVOCATION_FEATURES,
		astcHdrQueryable ? &supportedAstcHdr : nullptr };
	VkPhysicalDeviceSynchronization2Features supportedSynchronization2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES, &supportedDemote };
	VkPhysicalDeviceDynamicRenderingFeatures supportedDynamicRendering = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES, &supportedSynchronization2 };
	VkPhysicalDeviceFeatures2 supportedFeatures2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &supportedDynamicRendering };
	vkGetPhysicalDeviceFeatures2( physicalDevice.device, &supportedFeatures2 );
	if( !supportedDynamicRendering.dynamicRendering )
	{
		CCP_AL_LOGERR( "Vulkan device does not support dynamic rendering (core 1.3 or VK_KHR_dynamic_rendering); the Vulkan backend requires it" );
		return E_FAIL;
	}
	if( !supportedSynchronization2.synchronization2 )
	{
		CCP_AL_LOGERR( "Vulkan device does not support synchronization2 (core 1.3 or VK_KHR_synchronization2); the Vulkan backend requires it" );
		return E_FAIL;
	}
	if( physicalDevice.properties.apiVersion < VK_API_VERSION_1_3 )
	{
		extensions.push_back( VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME );
		extensions.push_back( VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME );
	}

	// Optional, unlike the two above: RS_SRGBWRITEENABLE degrades to E_NOTIMPL without
	// it rather than failing device creation. Its dependencies (maintenance2,
	// image_format_list) are core from 1.2, which every device past the two required
	// features has.
	std::vector<VkExtensionProperties> availableExtensions;
	{
		uint32_t extensionCount = 0;
		vkEnumerateDeviceExtensionProperties( physicalDevice.device, nullptr, &extensionCount, nullptr );
		availableExtensions.resize( extensionCount );
		if( extensionCount )
		{
			vkEnumerateDeviceExtensionProperties( physicalDevice.device, nullptr, &extensionCount, availableExtensions.data() );
		}
	}
	auto hasExtension = [&availableExtensions]( const char* name ) {
		for( auto it = begin( availableExtensions ); it != end( availableExtensions ); ++it )
		{
			if( strcmp( it->extensionName, name ) == 0 )
			{
				return true;
			}
		}
		return false;
	};

	const bool swapChainMutableFormat = hasExtension( VK_KHR_SWAPCHAIN_MUTABLE_FORMAT_EXTENSION_NAME ) && physicalDevice.properties.apiVersion >= VK_API_VERSION_1_2;
	if( swapChainMutableFormat )
	{
		extensions.push_back( VK_KHR_SWAPCHAIN_MUTABLE_FORMAT_EXTENSION_NAME );
	}
	// Swappy's (VK_GOOGLE_display_timing where the device has it); Android only.
	TrinityALImpl::FramePacer::AddDeviceExtensions( physicalDevice.device, extensions );

	// Ray tracing: optional, and all or nothing. Three extensions, three features and (after
	// vkCreateDevice) every entry point, or the cap stays false. When it is false nothing below
	// adds an extension, a feature struct or a flag, so vkCreateDevice gets exactly the
	// arguments it got before this backend knew about ray tracing -- that is the path the S23
	// takes (it has acceleration_structure and ray_query but no ray_tracing_pipeline).
	// buffer_device_address, descriptor_indexing and spirv_1_4, which the two KHR extensions
	// depend on, are core from 1.2, hence the version floor; no extension name is needed for
	// them.
	//
	// raytracingMissing is the reason the cap is false, for the one log line below; null means on.
	// TRINITY_VULKAN_RAYTRACING=0 forces the cap off on a device that has everything, so the
	// no-ray-tracing device can be exercised on a desktop GPU. A TRINITY_* name like the AL's
	// other switches (TRINITY_PIPELINE_CACHE_DIR, TRINITY_SERIALIZE): it is read here, in the
	// AL, because the app shell has no C++ path into this extension module (see
	// PipelineCacheDirectory above) and device creation is the only place the answer is used.
	const char* raytracingMissing = nullptr;
	{
		const char* forced = getenv( "TRINITY_VULKAN_RAYTRACING" );
		if( forced && strcmp( forced, "0" ) == 0 )
		{
			raytracingMissing = "forced off by TRINITY_VULKAN_RAYTRACING=0";
		}
		else if( physicalDevice.properties.apiVersion < VK_API_VERSION_1_2 )
		{
			raytracingMissing = "device API version below 1.2";
		}
		else if( !hasExtension( VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME ) )
		{
			raytracingMissing = "no " VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME;
		}
		else if( !hasExtension( VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME ) )
		{
			raytracingMissing = "no " VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME;
		}
		else if( !hasExtension( VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME ) )
		{
			raytracingMissing = "no " VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME;
		}
	}
	// Feature and property structs of an extension may only be chained once the device is
	// known to have it, so both queries wait for the extension check above.
	VkPhysicalDeviceRayTracingPipelinePropertiesKHR rayTracingPipelineProperties = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR };
	VkPhysicalDeviceAccelerationStructurePropertiesKHR accelerationStructureProperties = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR };
	if( !raytracingMissing )
	{
		VkPhysicalDeviceBufferDeviceAddressFeatures supportedBufferDeviceAddress = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES };
		VkPhysicalDeviceAccelerationStructureFeaturesKHR supportedAccelerationStructure = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, &supportedBufferDeviceAddress };
		VkPhysicalDeviceRayTracingPipelineFeaturesKHR supportedRayTracingPipeline = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR, &supportedAccelerationStructure };
		VkPhysicalDeviceFeatures2 supportedRaytracingFeatures = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &supportedRayTracingPipeline };
		vkGetPhysicalDeviceFeatures2( physicalDevice.device, &supportedRaytracingFeatures );
		if( !supportedAccelerationStructure.accelerationStructure )
		{
			raytracingMissing = "no accelerationStructure feature";
		}
		else if( !supportedRayTracingPipeline.rayTracingPipeline )
		{
			raytracingMissing = "no rayTracingPipeline feature";
		}
		else if( !supportedBufferDeviceAddress.bufferDeviceAddress )
		{
			raytracingMissing = "no bufferDeviceAddress feature";
		}
		else
		{
			rayTracingPipelineProperties.pNext = &accelerationStructureProperties;
			VkPhysicalDeviceProperties2 properties2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &rayTracingPipelineProperties };
			vkGetPhysicalDeviceProperties2( physicalDevice.device, &properties2 );
			rayTracingPipelineProperties.pNext = nullptr;
			accelerationStructureProperties.pNext = nullptr;
		}
	}
	if( !raytracingMissing )
	{
		extensions.push_back( VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME );
		extensions.push_back( VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME );
		extensions.push_back( VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME );
	}

	// Enabled when reported, like ASTC LDR below; chained only where it was queried.
	VkPhysicalDeviceTextureCompressionASTCHDRFeatures enabledAstcHdr = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TEXTURE_COMPRESSION_ASTC_HDR_FEATURES };
	enabledAstcHdr.textureCompressionASTC_HDR = supportedAstcHdr.textureCompressionASTC_HDR;
	// 16-bit float and integer arithmetic in shaders: Arm ASR's shaders declare the Float16 and
	// Int16 capabilities and run subgroup operations on 16-bit values. Optional, and all three or
	// none, so SupportsFloat16 has one meaning. shaderFloat16 and shaderSubgroupExtendedTypes are
	// core from 1.2. TRINITY_VULKAN_FLOAT16=0 leaves them off on a device that has them, so the
	// path that refuses Arm ASR can run on such a device.
	const char* float16Missing = nullptr;
	{
		const char* forced = getenv( "TRINITY_VULKAN_FLOAT16" );
		if( forced && strcmp( forced, "0" ) == 0 )
		{
			float16Missing = "forced off by TRINITY_VULKAN_FLOAT16=0";
		}
		else if( physicalDevice.properties.apiVersion < VK_API_VERSION_1_2 )
		{
			float16Missing = "device API version below 1.2";
		}
		else
		{
			VkPhysicalDeviceShaderSubgroupExtendedTypesFeatures supportedSubgroupTypes = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SUBGROUP_EXTENDED_TYPES_FEATURES };
			VkPhysicalDeviceShaderFloat16Int8Features supportedFloat16Int8 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES, &supportedSubgroupTypes };
			VkPhysicalDeviceFeatures2 supportedFloat16Features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &supportedFloat16Int8 };
			vkGetPhysicalDeviceFeatures2( physicalDevice.device, &supportedFloat16Features );
			if( !supportedFloat16Int8.shaderFloat16 )
			{
				float16Missing = "no shaderFloat16 feature";
			}
			else if( !physicalDevice.features.shaderInt16 )
			{
				float16Missing = "no shaderInt16 feature";
			}
			else if( !supportedSubgroupTypes.shaderSubgroupExtendedTypes )
			{
				float16Missing = "no shaderSubgroupExtendedTypes feature";
			}
		}
	}
	if( float16Missing )
	{
		CCP_AL_LOG( "vulkan: 16-bit shader arithmetic off (%s)", float16Missing );
	}
	else
	{
		CCP_AL_LOG( "vulkan: 16-bit shader arithmetic on" );
	}
	VkPhysicalDeviceShaderSubgroupExtendedTypesFeatures enabledSubgroupTypes = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SUBGROUP_EXTENDED_TYPES_FEATURES };
	enabledSubgroupTypes.shaderSubgroupExtendedTypes = VK_TRUE;
	VkPhysicalDeviceShaderFloat16Int8Features enabledFloat16Int8 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES, &enabledSubgroupTypes };
	enabledFloat16Int8.shaderFloat16 = VK_TRUE;

	// The optional feature structs, each in the chain only where its feature was found. The
	// 1.2-promoted ones are chained on their own, never through VkPhysicalDeviceVulkan12Features,
	// which may not share a chain with the promoted structs the ray-tracing branch adds.
	void* optionalFeatures = astcHdrQueryable ? &enabledAstcHdr : nullptr;
	if( !float16Missing )
	{
		enabledSubgroupTypes.pNext = optionalFeatures;
		optionalFeatures = &enabledFloat16Int8;
	}
	VkPhysicalDeviceShaderDemoteToHelperInvocationFeatures enabledDemote = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DEMOTE_TO_HELPER_INVOCATION_FEATURES, optionalFeatures };
	enabledDemote.shaderDemoteToHelperInvocation = supportedDemote.shaderDemoteToHelperInvocation;
	if( !supportedDemote.shaderDemoteToHelperInvocation )
	{
		CCP_AL_LOGWARN( "Vulkan device does not report shaderDemoteToHelperInvocation; every effect with a discard will fail vkCreateShaderModule (pCode-08740)" );
	}
	VkPhysicalDeviceSynchronization2Features enabledSynchronization2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES, &enabledDemote };
	enabledSynchronization2.synchronization2 = VK_TRUE;
	VkPhysicalDeviceDynamicRenderingFeatures enabledDynamicRendering = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES, &enabledSynchronization2 };
	enabledDynamicRendering.dynamicRendering = VK_TRUE;

	// pEnabledFeatures was null, which enables nothing at all -- and a Vulkan feature that
	// is not enabled is not merely slower, it is illegal to use. Four validation findings
	// trace straight to this line, and one AL class is E_NOTIMPL because of it.
	//
	// The portable form is the intersection of what is wanted and what the device reports,
	// never a fixed list: a feature absent on this device is simply not enabled, and the
	// code that wanted it asks m_enabledFeatures rather than assuming.
	VkPhysicalDeviceFeatures enabledFeatures = {};

	// Occlusion queries answer only "zero or non-zero" without this; with it they return a
	// real sample count. See Tr2OcclusionQueryAL.
	enabledFeatures.occlusionQueryPrecise = physicalDevice.features.occlusionQueryPrecise;

	// A storage image written from a fragment shader needs both of these. HLSL's
	// RWTexture2D<float4> carries no format, so the SPIR-V declares one the image does not
	// have unless writes-without-format is available.
	// VUID-RuntimeSpirv-NonWritable-06340 and the fragmentStoresAndAtomics rule.
	enabledFeatures.shaderStorageImageWriteWithoutFormat = physicalDevice.features.shaderStorageImageWriteWithoutFormat;
	enabledFeatures.fragmentStoresAndAtomics = physicalDevice.features.fragmentStoresAndAtomics;

	// Tr2SamplerStateAL sets anisotropyEnable from the AL description, and without the
	// feature that is VUID-VkSamplerCreateInfo-anisotropyEnable-01070 -- a live error in
	// the inventory, not a hypothetical one.
	enabledFeatures.samplerAnisotropy = physicalDevice.features.samplerAnisotropy;

	// Tr2PipelineStatsQueryAL cannot be implemented at all without this.
	enabledFeatures.pipelineStatisticsQuery = physicalDevice.features.pipelineStatisticsQuery;

	// Texture gathers with an offset (HLSL GatherRed( s, uv, offset ) and friends) compile to
	// SPIR-V that declares the ImageGatherExtended capability, which is legal only with this
	// feature enabled -- VUID-VkShaderModuleCreateInfo-pCode-08740 otherwise. EVE's SSAO (AMD
	// FidelityFX CACAO) gathers that way in seven of its compute shaders.
	enabledFeatures.shaderImageGatherExtended = physicalDevice.features.shaderImageGatherExtended;

	// ASTC LDR sampling. Sampling an ASTC image without the feature enabled is illegal even on a
	// device that reports it, so the format table's ASTC rows are only reachable through
	// Tr2CapsAL::SupportsAstcTextures, which is set from this enabled value below. One line in the
	// log says what the device reported and what was enabled, so a run shows which path its
	// textures took (.ktx2/ASTC or .dds/BC). ASTC HDR on the same line, enabled above.
	enabledFeatures.textureCompressionASTC_LDR = physicalDevice.features.textureCompressionASTC_LDR;
	CCP_LOG( "Vulkan texture compression: ASTC_LDR reported=%d enabled=%d ASTC_HDR reported=%d enabled=%d",
		int( physicalDevice.features.textureCompressionASTC_LDR ), int( enabledFeatures.textureCompressionASTC_LDR ),
		int( supportedAstcHdr.textureCompressionASTC_HDR ), int( astcHdrQueryable && enabledAstcHdr.textureCompressionASTC_HDR ) );

	enabledFeatures.shaderInt16 = float16Missing ? VK_FALSE : VK_TRUE;

	// Storage images in the extended formats (R11G11B10, RG16 and others) that upscaling
	// shaders write, the StorageImageExtendedFormats capability.
	enabledFeatures.shaderStorageImageExtendedFormats = physicalDevice.features.shaderStorageImageExtendedFormats;

	// Chained in front of the existing features only when every ray-tracing requirement above
	// was met; otherwise pNext is &enabledDynamicRendering, as it always was.
	VkPhysicalDeviceBufferDeviceAddressFeatures enabledBufferDeviceAddress = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES, &enabledDynamicRendering };
	enabledBufferDeviceAddress.bufferDeviceAddress = VK_TRUE;
	VkPhysicalDeviceAccelerationStructureFeaturesKHR enabledAccelerationStructure = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, &enabledBufferDeviceAddress };
	enabledAccelerationStructure.accelerationStructure = VK_TRUE;
	VkPhysicalDeviceRayTracingPipelineFeaturesKHR enabledRayTracingPipeline = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR, &enabledAccelerationStructure };
	enabledRayTracingPipeline.rayTracingPipeline = VK_TRUE;

	VkDeviceCreateInfo device_create_info = {
		VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
		raytracingMissing ? static_cast<const void*>( &enabledDynamicRendering ) : static_cast<const void*>( &enabledRayTracingPipeline ),
		0,
		uint32_t( queueCreateInfos.size() ),
		&queueCreateInfos[0],
		0,
		nullptr,
		uint32_t( extensions.size() ),
		extensions.data(),
		&enabledFeatures
	};

	CR_RETURN_HR( Vk2Al( vkCreateDevice( physicalDevice.device, &device_create_info, nullptr, &device ) ) );

	// Core name first, KHR alias second -- see the member's comment for why the loader's
	// exported symbol is not used. Fetched immediately after device creation so nothing
	// below can run without them.
	PFN_vkCmdBeginRendering beginRendering = reinterpret_cast<PFN_vkCmdBeginRendering>( vkGetDeviceProcAddr( device, "vkCmdBeginRendering" ) );
	if( !beginRendering )
	{
		beginRendering = reinterpret_cast<PFN_vkCmdBeginRendering>( vkGetDeviceProcAddr( device, "vkCmdBeginRenderingKHR" ) );
	}
	PFN_vkCmdEndRendering endRendering = reinterpret_cast<PFN_vkCmdEndRendering>( vkGetDeviceProcAddr( device, "vkCmdEndRendering" ) );
	if( !endRendering )
	{
		endRendering = reinterpret_cast<PFN_vkCmdEndRendering>( vkGetDeviceProcAddr( device, "vkCmdEndRenderingKHR" ) );
	}
	PFN_vkCmdPipelineBarrier2 pipelineBarrier2 = reinterpret_cast<PFN_vkCmdPipelineBarrier2>( vkGetDeviceProcAddr( device, "vkCmdPipelineBarrier2" ) );
	if( !pipelineBarrier2 )
	{
		pipelineBarrier2 = reinterpret_cast<PFN_vkCmdPipelineBarrier2>( vkGetDeviceProcAddr( device, "vkCmdPipelineBarrier2KHR" ) );
	}
	PFN_vkQueueSubmit2 queueSubmit2 = reinterpret_cast<PFN_vkQueueSubmit2>( vkGetDeviceProcAddr( device, "vkQueueSubmit2" ) );
	if( !queueSubmit2 )
	{
		queueSubmit2 = reinterpret_cast<PFN_vkQueueSubmit2>( vkGetDeviceProcAddr( device, "vkQueueSubmit2KHR" ) );
	}
	if( !beginRendering || !endRendering || !pipelineBarrier2 || !queueSubmit2 )
	{
		CCP_AL_LOGERR( "dynamic rendering / synchronization2 entry points not resolvable despite the features" );
		return E_FAIL;
	}

	// The ray-tracing entry points, through vkGetDeviceProcAddr for the reason the members give:
	// Android's libvulkan exports no KHR prototypes, so a direct call would not even link there.
	// A device that took the extensions and then fails to resolve one keeps the extensions (the
	// device exists) but reports no ray tracing, so no buffer ever asks for a device address.
	RaytracingEntryPointsVulkan raytracingEntryPoints;
	if( !raytracingMissing )
	{
		raytracingEntryPoints.getAccelerationStructureBuildSizes = reinterpret_cast<PFN_vkGetAccelerationStructureBuildSizesKHR>( vkGetDeviceProcAddr( device, "vkGetAccelerationStructureBuildSizesKHR" ) );
		raytracingEntryPoints.createAccelerationStructure = reinterpret_cast<PFN_vkCreateAccelerationStructureKHR>( vkGetDeviceProcAddr( device, "vkCreateAccelerationStructureKHR" ) );
		raytracingEntryPoints.destroyAccelerationStructure = reinterpret_cast<PFN_vkDestroyAccelerationStructureKHR>( vkGetDeviceProcAddr( device, "vkDestroyAccelerationStructureKHR" ) );
		raytracingEntryPoints.cmdBuildAccelerationStructures = reinterpret_cast<PFN_vkCmdBuildAccelerationStructuresKHR>( vkGetDeviceProcAddr( device, "vkCmdBuildAccelerationStructuresKHR" ) );
		raytracingEntryPoints.getAccelerationStructureDeviceAddress = reinterpret_cast<PFN_vkGetAccelerationStructureDeviceAddressKHR>( vkGetDeviceProcAddr( device, "vkGetAccelerationStructureDeviceAddressKHR" ) );
		raytracingEntryPoints.createRayTracingPipelines = reinterpret_cast<PFN_vkCreateRayTracingPipelinesKHR>( vkGetDeviceProcAddr( device, "vkCreateRayTracingPipelinesKHR" ) );
		raytracingEntryPoints.getRayTracingShaderGroupHandles = reinterpret_cast<PFN_vkGetRayTracingShaderGroupHandlesKHR>( vkGetDeviceProcAddr( device, "vkGetRayTracingShaderGroupHandlesKHR" ) );
		raytracingEntryPoints.cmdTraceRays = reinterpret_cast<PFN_vkCmdTraceRaysKHR>( vkGetDeviceProcAddr( device, "vkCmdTraceRaysKHR" ) );
		// Core 1.2, KHR alias second, like the dynamic rendering entry points above.
		raytracingEntryPoints.getBufferDeviceAddress = reinterpret_cast<PFN_vkGetBufferDeviceAddress>( vkGetDeviceProcAddr( device, "vkGetBufferDeviceAddress" ) );
		if( !raytracingEntryPoints.getBufferDeviceAddress )
		{
			raytracingEntryPoints.getBufferDeviceAddress = reinterpret_cast<PFN_vkGetBufferDeviceAddress>( vkGetDeviceProcAddr( device, "vkGetBufferDeviceAddressKHR" ) );
		}
		// The level wanted is PIPELINE, and nothing uses ACCELERATION_STRUCTURE alone (see
		// RaytracingLevelVulkan), so either group missing turns ray tracing off.
		if( !raytracingEntryPoints.HasAccelerationStructureEntryPoints() )
		{
			raytracingMissing = "an acceleration structure entry point did not resolve";
		}
		else if( !raytracingEntryPoints.HasPipelineEntryPoints() )
		{
			raytracingMissing = "a ray tracing pipeline entry point did not resolve";
		}
		if( raytracingMissing )
		{
			raytracingEntryPoints = RaytracingEntryPointsVulkan();
		}
	}
	const RaytracingLevelVulkan raytracingLevel = raytracingMissing ? RaytracingLevelVulkan::NONE : RaytracingLevelVulkan::PIPELINE;
	if( raytracingMissing )
	{
		CCP_AL_LOG( "vulkan: ray tracing off (%s)", raytracingMissing );
	}
	else
	{
		CCP_AL_LOG( "vulkan: ray tracing on (level=pipeline shaderGroupHandleSize=%u shaderGroupBaseAlignment=%u maxRayRecursionDepth=%u minAccelerationStructureScratchOffsetAlignment=%u)",
					rayTracingPipelineProperties.shaderGroupHandleSize,
					rayTracingPipelineProperties.shaderGroupBaseAlignment,
					rayTracingPipelineProperties.maxRayRecursionDepth,
					accelerationStructureProperties.minAccelerationStructureScratchOffsetAlignment );
	}

	Tr2DisplayModeInfo actualMode = presentationParameters.mode;
	VkExtent2D swapChainExtent = { 0, 0 };
	VkSurfaceTransformFlagBitsKHR swapChainTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
	VkPresentModeKHR swapChainPresentMode = VK_PRESENT_MODE_MAX_ENUM_KHR;

	if( !isWindowless )
	{
		SwapChainObjects created;
		CR_RETURN_HR( BuildSwapChain( device, physicalDevice.device, surface, presentationParameters, VK_NULL_HANDLE, swapChainMutableFormat, created ) );
		swapChain = created.swapChain;
		backBuffers = created.backBuffers;
		finishedRenderingSemaphores = created.finishedRenderingSemaphores;
		actualMode = created.mode;
		swapChainExtent = created.extent;
		swapChainTransform = created.transform;
		swapChainPresentMode = created.presentMode;
	}


	VkCommandPoolCreateInfo cmd_pool_create_info = {
		VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
		nullptr,
		VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT | VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
		presentQueue
	};

	// One pool per frame slot, so BeginFrame can reset a slot's whole pool once its fence is
	// waited on. RESET_COMMAND_BUFFER stays: FlushAndSyncVulkan begins the recording buffer
	// again mid-frame, and with vulkanBindingCache off every frame resets its buffer that way.
	VkCommandPool commandPools[VIRTUAL_FRAMES] = {};
	ON_BLOCK_EXIT( [&] {
		for( VkCommandPool pool : commandPools )
		{
			if( pool != VK_NULL_HANDLE )
			{
				vkDestroyCommandPool( device, pool, nullptr );
			}
		}
	} );

	FrameData frameData[VIRTUAL_FRAMES];

	for( size_t i = 0; i < VIRTUAL_FRAMES; ++i )
	{
		CR_RETURN_HR( Vk2Al( vkCreateCommandPool( device, &cmd_pool_create_info, nullptr, &commandPools[i] ) ) );
		frameData[i].commandPool = commandPools[i];
		VkCommandBufferAllocateInfo cmd_buffer_allocate_info = {
			VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
			nullptr,
			commandPools[i],
			VK_COMMAND_BUFFER_LEVEL_PRIMARY,
			1
		};
		CR_RETURN_HR( Vk2Al( vkAllocateCommandBuffers( device, &cmd_buffer_allocate_info, &frameData[i].commandBuffer ) ) );
		if( !isWindowless )
		{
			VkSemaphoreCreateInfo semaphoreInfo = {
				VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
				nullptr,
				0
			};

			CR_RETURN_HR( Vk2Al( vkCreateSemaphore( device, &semaphoreInfo, nullptr, &frameData[i].imageAvailableSemaphore ) ) );
		}
		else
		{
			frameData[i].imageAvailableSemaphore = VK_NULL_HANDLE;
		}

		// Unsignalled. See FrameData::fencePending -- the first lap waits on nothing,
		// because nothing has been submitted yet, so the initial signal is not needed. It
		// was also actively unhelpful: it made an unsignalled-and-unsubmitted fence and a
		// signalled-and-complete one look the same to the only wait in the backend.
		VkFenceCreateInfo fenceCreateInfo = {
			VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
			nullptr,
			0
		};

		CR_RETURN_HR( Vk2Al( vkCreateFence( device, &fenceCreateInfo, nullptr, &frameData[i].fence ) ) );
	}

	vkGetDeviceQueue( device, graphicsQueue, 0, &m_graphicsQueue );
	vkGetDeviceQueue( device, presentQueue, 0, &m_presentQueue );
	TrinityALImpl::FramePacer::OnDevice( device, m_presentQueue, presentQueue );
	// Beside the queue it describes, because that is the only place both are in scope.
	m_graphicsQueueFamilyIndex = graphicsQueue;

	m_device = device;
	m_physicalDevice = physicalDevice.device;
	m_physicalDeviceProperties = physicalDevice.properties;
	m_enabledFeatures = enabledFeatures;
	ChooseDynamicConstantsVulkan();
	m_vkCmdBeginRendering = beginRendering;
	m_vkCmdEndRendering = endRendering;
	m_vkCmdPipelineBarrier2 = pipelineBarrier2;
	m_vkQueueSubmit2 = queueSubmit2;
	// Before anything below creates a buffer: Tr2BufferAL::Create reads the cap to decide its
	// usage bits, and m_zeroBuffer / the dummy texture are created further down.
	m_caps.m_raytracingLevel = raytracingLevel;
	m_caps.m_supportsAstcTextures = enabledFeatures.textureCompressionASTC_LDR == VK_TRUE;
	m_caps.m_supportsFloat16 = float16Missing == nullptr;
	m_caps.m_physicalDevice = physicalDevice.device;
	CCP_AL_LOGNOTICE( m_caps.m_supportsAstcTextures ? "Device samples ASTC textures"
													: "Device does not sample ASTC textures" );
	m_raytracing = raytracingEntryPoints;
	m_rayTracingPipelineProperties = rayTracingPipelineProperties;
	m_accelerationStructureProperties = accelerationStructureProperties;
	// Before AssignFromSwapChainVulkan below, which reads it to decide whether the back
	// buffer gets sRGB views.
	m_swapChainMutableFormat = swapChainMutableFormat;
	m_presentParameters = presentationParameters;
	// CreatePresentationSurface above was built from focusWindow, not from
	// presentationParameters.outputWindow -- verified every current caller passes the
	// same handle for both (trinityal/tests/RenderContextCreation.cpp,
	// WithValidRenderContextFixture.cpp and SwapChainResizing.cpp; trinity/TriDevice.cpp
	// CreateSimpleDevice and ChangeDevice/ResetDevice; trinity/UI/Tr2MainWindow.cpp), so
	// this line changes nothing any of them observe today. It is kept because
	// RecreateSurfaceVulkan and SetPresentParameters's windowChanged check both read
	// m_presentParameters.outputWindow as the record of what the live VkSurfaceKHR was
	// actually built from -- that has to be focusWindow regardless of what a future
	// caller writes into presentationParameters.outputWindow, or the window-change
	// detection and the surface rebuild it drives would work off a value nobody used.
	m_presentParameters.outputWindow = focusWindow;
	m_needsSwapChainRebuild = false;
	// A device re-created after one whose window was minimised starts with a swapchain, so
	// with nothing suspended (see IsPresentationSuspendedVulkan).
	m_presentationSuspended = false;

	// The pipeline cache, loaded before anything can build a pipeline. Every failure here
	// is non-fatal by design: a missing, stale or corrupt blob costs a cold start, and a
	// cold start is what the feature exists to avoid, not something it must guarantee.
	{
		VkPipelineCacheCreateInfo cacheCreateInfo = { VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
		std::vector<uint8_t> blob;
		// Cleared here rather than in the loaded branch: every path out of this block has
		// to leave a truthful value, including the ones that never look at the disk.
		g_pipelineCacheBytesLoaded = 0;
		if( PipelineCacheDirectory() )
		{
			FILE* file = nullptr;
			fopen_s( &file, PipelineCachePath( m_physicalDeviceProperties ).c_str(), "rb" );
			if( file )
			{
				fseek( file, 0, SEEK_END );
				const long size = ftell( file );
				fseek( file, 0, SEEK_SET );
				if( size > 0 )
				{
					blob.resize( (size_t)size );
					if( fread( blob.data(), 1, blob.size(), file ) != blob.size() )
					{
						blob.clear();
					}
				}
				fclose( file );
			}
			if( !blob.empty() && !PipelineCacheBlobMatches( blob, m_physicalDeviceProperties ) )
			{
				CCP_LOG( "pipeline cache: blob does not match this device, discarded" );
				blob.clear();
			}
			if( !blob.empty() )
			{
				cacheCreateInfo.initialDataSize = blob.size();
				cacheCreateInfo.pInitialData = blob.data();
				CCP_LOG( "pipeline cache: loaded %zu bytes", blob.size() );
			}
			else
			{
				CCP_LOG( "pipeline cache: cold" );
			}
		}
		// Created even with no directory configured: one handle to pass everywhere beats a
		// conditional at every vkCreate*Pipelines site, and an in-memory cache still helps
		// within a single run.
		if( vkCreatePipelineCache( m_device, &cacheCreateInfo, nullptr, &m_pipelineCache ) != VK_SUCCESS )
		{
			m_pipelineCache = VK_NULL_HANDLE;
		}
		else
		{
			// Only now are the bytes load-bearing: a cache the driver refused to create
			// started this device from nothing, whatever came off the disk.
			g_pipelineCacheBytesLoaded = cacheCreateInfo.initialDataSize;
		}
	}
	m_surface = surface;
	m_swapChain = swapChain;
	m_swapChainExtent = swapChainExtent;
	m_swapChainTransform = swapChainTransform;
	m_swapChainPresentMode = swapChainPresentMode;
	if( m_swapChain != VK_NULL_HANDLE )
	{
		TrinityALImpl::FramePacer::OnSwapchain( m_physicalDevice, m_device, m_swapChain, reinterpret_cast<uintptr_t>( m_presentParameters.outputWindow ) );
	}
	for( size_t i = 0; i < VIRTUAL_FRAMES; ++i )
	{
		m_frameData[i] = frameData[i];
	}

	m_finishedRenderingSemaphores = finishedRenderingSemaphores;

	// actualMode, not presentationParameters.mode: the back buffer reports what exists.
	m_defaultBackBuffer.m_texture->AssignFromSwapChainVulkan( backBuffers, actualMode, *this );
	// So the draw log can say "backbuffer" for the one target the pool never named.
	m_defaultBackBuffer.m_texture->SetName( "backbuffer" );

	m_frameIndex = 0;

	device = VK_NULL_HANDLE;
	surface = VK_NULL_HANDLE;
	swapChain = VK_NULL_HANDLE;
	backBuffers.clear();
	finishedRenderingSemaphores.clear();
	for( VkCommandPool& pool : commandPools )
	{
		pool = VK_NULL_HANDLE;
	}

	m_owner = this;

	BeginFrame();

	{
		TrinityALImpl::CreateBuffer( m_zeroBuffer, m_zeroBufferMemory, 4, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, *this );
		CreateConstantPlaceholderVulkan();

		// See the members' comment. Opaque black, matching what D3D9 samples from an
		// unassigned stage.
		//
		// Uploaded through a setup command buffer, not the first frame's: SetPresentParameters
		// discards that frame (see CreateZeroImagesVulkan) and the upload with it, which left
		// the texture UNDEFINED and every unset Texture2D reading undefined contents
		// (VUID-vkCmdDraw-None-09600 in the hangar, image 0x...20, since r26 at least).
		// Create records its upload into m_commandBuffer, so that names the setup buffer for
		// the call. Any rendering on the frame's buffer is ended first, as Create itself would
		// have, so Create's own EndRenderPassVulkan cannot record into the setup buffer.
		static const uint32_t BLACK = 0xff000000;
		Tr2SubresourceData dummyData = { &BLACK, sizeof( BLACK ), sizeof( BLACK ) };
		VkCommandBuffer setupCommandBuffer = VK_NULL_HANDLE;
		if( SUCCEEDED( BeginSetupCommandsVulkan( setupCommandBuffer ) ) )
		{
			EndRenderPassVulkan();
			const VkCommandBuffer frameCommandBuffer = m_commandBuffer;
			m_commandBuffer = setupCommandBuffer;
			m_dummyTexture.Create(
				Tr2BitmapDimensions( 1, 1, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ),
				Tr2GpuUsage::SHADER_RESOURCE,
				&dummyData,
				*this );
			m_commandBuffer = frameCommandBuffer;
			if( FAILED( SubmitSetupCommandsVulkan( setupCommandBuffer ) ) )
			{
				// Released: an unset Texture2D is then left unwritten, which validation
				// names, rather than written with a layout the image never reached.
				m_dummyTexture = Tr2TextureAL();
			}
		}
		if( !m_dummyTexture.IsValid() )
		{
			CCP_AL_LOGERR( "Vulkan: could not create the 2D fallback texture; unset Texture2D SRVs stay unwritten" );
		}

		VkSamplerCreateInfo dummySamplerInfo = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
		dummySamplerInfo.magFilter = VK_FILTER_NEAREST;
		dummySamplerInfo.minFilter = VK_FILTER_NEAREST;
		// LOD_CLAMP_NONE, not 0: a maxLod of zero reads as deliberate lod clamping and
		// draws a best-practices advisory per device; the dummy has one mip either way.
		dummySamplerInfo.maxLod = VK_LOD_CLAMP_NONE;
		vkCreateSampler( m_device, &dummySamplerInfo, nullptr, &m_dummySampler );

		// Not fatal: without them an unset non-2D SRV is left unwritten, as before.
		if( FAILED( CreateZeroImagesVulkan() ) )
		{
			CCP_AL_LOGERR( "Vulkan: could not create the zero fallback images; unset non-2D texture SRVs stay unwritten" );
			DestroyZeroImagesVulkan();
		}
	}

	// A technique asked for before the device existed: its availability depends on the
	// features enabled above.
	if( m_upscalingRequest.technique != Tr2UpscalingAL::Technique::NONE )
	{
		const Tr2UpscalingAL::Result result = BuildUpscalingTechniqueVulkan();
		if( result != Tr2UpscalingAL::Result::OK )
		{
			Tr2UpscalingAL::LogResult( result );
		}
	}

	if( m_events )
	{
		m_events->OnContextCreated( *this );
	}

	return S_OK;
}

void Tr2PrimaryRenderContextAL::Destroy()
{
	Tr2RenderContextAL::Destroy();

	m_commandBufferRecording = false;
	m_recordingFrame = 0;
	m_flushedFrame = 0;
	m_renderedFrameCache = 0;

	m_samplerStateFactory.Clear();

	if( m_device != VK_NULL_HANDLE )
	{
		vkDeviceWaitIdle( m_device );
	}

	// The technique's objects belong to this device. The request stays, so a device created
	// next builds the same technique again.
	delete m_upscalingTechnique;
	m_upscalingTechnique = nullptr;

	for( auto it = begin( m_pipelines ); it != end( m_pipelines ); ++it )
	{
		vkDestroyPipeline( m_device, it->second, nullptr );
	}
	m_pipelines.clear();
	for( auto& entry : m_pipelinesByKey )
	{
		vkDestroyPipeline( m_device, entry.second, nullptr );
	}
	m_pipelinesByKey.clear();

	m_dummyTexture = Tr2TextureAL();
	if( m_dummySampler != VK_NULL_HANDLE )
	{
		vkDestroySampler( m_device, m_dummySampler, nullptr );
		m_dummySampler = VK_NULL_HANDLE;
	}
	DestroyZeroImagesVulkan();

	m_defaultBackBuffer.m_texture->Destroy();

	if( m_zeroBuffer )
	{
		vkDestroyBuffer( m_device, m_zeroBuffer, nullptr );
		m_zeroBuffer = VK_NULL_HANDLE;
		vkFreeMemory( m_device, m_zeroBufferMemory, nullptr );
		m_zeroBufferMemory = VK_NULL_HANDLE;
	}
	if( m_constantPlaceholder )
	{
		vkDestroyBuffer( m_device, m_constantPlaceholder, nullptr );
		m_constantPlaceholder = VK_NULL_HANDLE;
		vkFreeMemory( m_device, m_constantPlaceholderMemory, nullptr );
		m_constantPlaceholderMemory = VK_NULL_HANDLE;
		m_constantPlaceholderRange = 0;
	}
	DestroyUploadVulkan();
	DestroyRtScratchVulkan();
	m_frameConstants.Destroy( m_device, m_memoryBlocks );
	for( size_t i = 0; i < VIRTUAL_FRAMES; ++i )
	{
		if( m_frameData[i].commandBuffer != VK_NULL_HANDLE )
		{
			vkFreeCommandBuffers( m_device, m_frameData[i].commandPool, 1, &m_frameData[i].commandBuffer );
			m_frameData[i].commandBuffer = VK_NULL_HANDLE;
		}
		if( m_frameData[i].commandPool != VK_NULL_HANDLE )
		{
			vkDestroyCommandPool( m_device, m_frameData[i].commandPool, nullptr );
			m_frameData[i].commandPool = VK_NULL_HANDLE;
		}
		if( m_frameData[i].fence != VK_NULL_HANDLE )
		{
			vkDestroyFence( m_device, m_frameData[i].fence, nullptr );
			m_frameData[i].fence = VK_NULL_HANDLE;
		}
		if( m_frameData[i].imageAvailableSemaphore != VK_NULL_HANDLE )
		{
			vkDestroySemaphore( m_device, m_frameData[i].imageAvailableSemaphore, nullptr );
			m_frameData[i].imageAvailableSemaphore = VK_NULL_HANDLE;
		}

		RunPendingDestroysVulkan( m_frameData[i].pendingDestroys );
	}
	// After every pending range free, so the blocks go with nothing still pointing into them.
	m_memoryBlocks.Destroy( m_device );

	for( size_t i = 0; i < m_finishedRenderingSemaphores.size(); ++i )
	{
		if( m_finishedRenderingSemaphores[i] != VK_NULL_HANDLE )
		{
			vkDestroySemaphore( m_device, m_finishedRenderingSemaphores[i], nullptr );
		}
	}
	m_finishedRenderingSemaphores.clear();


	if( m_swapChain != VK_NULL_HANDLE )
	{
		TrinityALImpl::FramePacer::OnSwapchainDestroy( m_device, m_swapChain );
		vkDestroySwapchainKHR( m_device, m_swapChain, nullptr );
		m_swapChain = VK_NULL_HANDLE;
		m_swapChainPresentMode = VK_PRESENT_MODE_MAX_ENUM_KHR;
	}
	if( m_surface != VK_NULL_HANDLE )
	{
		VkInstance instance;
		TrinityALImpl::GetVulkanInstance( instance );
		vkDestroySurfaceKHR( instance, m_surface, nullptr );
		m_surface = VK_NULL_HANDLE;
	}
	if( m_pipelineCache != VK_NULL_HANDLE )
	{
		if( PipelineCacheDirectory() )
		{
			size_t size = 0;
			if( vkGetPipelineCacheData( m_device, m_pipelineCache, &size, nullptr ) == VK_SUCCESS && size > 0 )
			{
				std::vector<uint8_t> blob( size );
				if( vkGetPipelineCacheData( m_device, m_pipelineCache, &size, blob.data() ) == VK_SUCCESS )
				{
					const std::string path = PipelineCachePath( m_physicalDeviceProperties );
					FILE* file = nullptr;
					fopen_s( &file, path.c_str(), "wb" );
					if( file )
					{
						fwrite( blob.data(), 1, size, file );
						fclose( file );
						CCP_LOG( "pipeline cache: wrote %zu bytes", size );
					}
					else
					{
						CCP_AL_LOGERR( "pipeline cache: could not open %s for writing", path.c_str() );
					}
				}
			}
		}
		vkDestroyPipelineCache( m_device, m_pipelineCache, nullptr );
		m_pipelineCache = VK_NULL_HANDLE;
	}

	if( m_device != VK_NULL_HANDLE )
	{
		TrinityALImpl::FramePacer::OnDeviceDestroy( m_device );
		vkDestroyDevice( m_device, nullptr );
		m_device = VK_NULL_HANDLE;
	}
	// After the device and everything destroyed with it: a pending destroy above may still
	// call through one of these entry points.
	m_caps.m_raytracingLevel = RaytracingLevelVulkan::NONE;
	m_caps.m_supportsAstcTextures = false;
	m_caps.m_supportsFloat16 = false;
	m_caps.m_physicalDevice = VK_NULL_HANDLE;
	m_raytracing = RaytracingEntryPointsVulkan();
	m_graphicsQueue = VK_NULL_HANDLE;
	m_presentQueue = VK_NULL_HANDLE;
	m_graphicsQueueFamilyIndex = 0xffffffffu;
	m_physicalDevice = VK_NULL_HANDLE;
}

bool Tr2PrimaryRenderContextAL::IsValid() const
{
	return m_device != VK_NULL_HANDLE;
}

void Tr2PrimaryRenderContextAL::QuiesceSwapChainStateVulkan()
{
	// Everything below assumes nothing is in flight, and that assumption is the reason this
	// is a device-wide wait rather than a fence wait: the frame that failed may have left a
	// submit half-done, and the acquire semaphore signalled with nobody to wait on it.
	vkDeviceWaitIdle( m_device );

	// The queue is idle, so every frame ever submitted is complete. Say so, or
	// GetRenderedFrameNumber keeps reporting the pre-rebuild answer to Tr2FenceAL and the
	// constant-pool recycle.
	m_flushedFrame = m_recordingFrame;
	for( size_t i = 0; i < VIRTUAL_FRAMES; ++i )
	{
		m_frameData[i].submittedFrame = 0;
	}
	RefreshRenderedFrameCacheVulkan();

	// The back buffer's image views are ours and have to go; its images belong to the
	// swapchain and Tr2TextureAL::Destroy already knows not to touch those.
	m_defaultBackBuffer.m_texture->Destroy();

	// The next pass must not begin against image views that have just been destroyed.
	InvalidateAttachmentsVulkan();
}

ALResult Tr2PrimaryRenderContextAL::RebuildSwapChainVulkan( bool alreadyQuiesced )
{
	if( m_device == VK_NULL_HANDLE )
	{
		return E_INVALIDCALL;
	}
	if( m_surface == VK_NULL_HANDLE )
	{
		// Windowless: there is no swapchain to rebuild and nothing to recover from.
		m_needsSwapChainRebuild = false;
		m_presentationSuspended = false;
		return S_OK;
	}

	if( !alreadyQuiesced )
	{
		QuiesceSwapChainStateVulkan();
	}

	// Build the replacement first, handing the old swapchain over so the driver can reuse
	// what it can. Nothing is destroyed until this succeeds, so a failure here leaves a
	// working swapchain in place rather than a half-torn-down one.
	SwapChainObjects created;
	ALResult built = BuildSwapChain( m_device, m_physicalDevice, m_surface, m_presentParameters, m_swapChain, m_swapChainMutableFormat, created );
	if( FAILED( built ) )
	{
		return built;
	}
	if( built == S_FALSE )
	{
		// A zero-sized surface: the window is minimised. Try again next frame rather than
		// tearing down what is still there. The rebuild flag is set here, not only left set:
		// SetPresentParameters (TriDevice::SetBackBufferSize while minimised) reaches this
		// with it clear and has already quiesced the old swapchain's state, so without it
		// BeginFrame would acquire from that swapchain, no later frame would rebuild, and
		// presentation would stay suspended after the restore. With it, every Present
		// retries through BeginFrame, as when Present found the zero extent itself.
		m_presentationSuspended = true;
		m_needsSwapChainRebuild = true;
		return S_FALSE;
	}
	m_presentationSuspended = false;

	VkSwapchainKHR oldSwapChain = m_swapChain;
	m_swapChain = created.swapChain;
	m_swapChainExtent = created.extent;
	m_swapChainTransform = created.transform;
	m_swapChainPresentMode = created.presentMode;

	// ORDER MATTERS HERE, and getting it wrong cost a device loss in one full-suite run out
	// of twelve while the control lost none.
	//
	// A semaphore waited on by vkQueuePresentKHR is in use until that present completes, and
	// vkDeviceWaitIdle does not prove a present has completed -- it waits on queue work, not
	// on the presentation engine. That is the same invariant 0f0650de recorded for the
	// per-image semaphores in the steady-state path, arrived at from the other direction.
	//
	// Destroying the swapchain is what ends its outstanding presentation operations, so the
	// semaphores those presents waited on can only be destroyed afterwards. Doing it before
	// is a use-after-free inside the driver, which surfaces as VK_ERROR_DEVICE_LOST on some
	// later submit -- intermittently, because it depends on whether the present had already
	// retired.
	if( oldSwapChain != VK_NULL_HANDLE )
	{
		TrinityALImpl::FramePacer::OnSwapchainDestroy( m_device, oldSwapChain );
		vkDestroySwapchainKHR( m_device, oldSwapChain, nullptr );
	}
	// Swappy follows the new swapchain (it keys everything on the swapchain handle).
	TrinityALImpl::FramePacer::OnSwapchain( m_physicalDevice, m_device, m_swapChain, reinterpret_cast<uintptr_t>( m_presentParameters.outputWindow ) );

	for( size_t i = 0; i < m_finishedRenderingSemaphores.size(); ++i )
	{
		if( m_finishedRenderingSemaphores[i] != VK_NULL_HANDLE )
		{
			vkDestroySemaphore( m_device, m_finishedRenderingSemaphores[i], nullptr );
		}
	}
	m_finishedRenderingSemaphores = created.finishedRenderingSemaphores;

	// The acquire semaphores go and come back, for the reason this whole function exists: a
	// submit that failed leaves one signalled with no pending wait, there is no
	// vkResetSemaphore, and vkAcquireNextImageKHR on a signalled semaphore is illegal.
	// After the swapchain is gone no acquire on it can still be outstanding, so this is also
	// the earliest point at which destroying them is sound.
	VkSemaphoreCreateInfo semaphoreInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, nullptr, 0 };
	for( size_t i = 0; i < VIRTUAL_FRAMES; ++i )
	{
		if( m_frameData[i].imageAvailableSemaphore != VK_NULL_HANDLE )
		{
			vkDestroySemaphore( m_device, m_frameData[i].imageAvailableSemaphore, nullptr );
			m_frameData[i].imageAvailableSemaphore = VK_NULL_HANDLE;
		}
		CR_RETURN_HR( Vk2Al( vkCreateSemaphore( m_device, &semaphoreInfo, nullptr, &m_frameData[i].imageAvailableSemaphore ) ) );
	}
	m_acquireWaited = false;

	CR_RETURN_HR( m_defaultBackBuffer.m_texture->AssignFromSwapChainVulkan( created.backBuffers, created.mode, *this ) );

	m_currentImage = 0;
	m_needsSwapChainRebuild = false;
	return S_OK;
}

bool Tr2PrimaryRenderContextAL::SwapChainMatchesSurfaceVulkan() const
{
	if( m_surface == VK_NULL_HANDLE || m_swapChain == VK_NULL_HANDLE )
	{
		return false;
	}
	VkSurfaceCapabilitiesKHR surfaceCapabilities;
	if( vkGetPhysicalDeviceSurfaceCapabilitiesKHR( m_physicalDevice, m_surface, &surfaceCapabilities ) != VK_SUCCESS )
	{
		return false;
	}
	const VkExtent2D extent = ChooseSwapChainExtent( surfaceCapabilities, m_presentParameters );
	return extent.width == m_swapChainExtent.width &&
		extent.height == m_swapChainExtent.height &&
		GetSwapChainTransform( surfaceCapabilities ) == m_swapChainTransform;
}

ALResult Tr2PrimaryRenderContextAL::RecreateSurfaceVulkan()
{
	if( m_device == VK_NULL_HANDLE )
	{
		return E_INVALIDCALL;
	}

	// Same quiesce RebuildSwapChainVulkan uses: nothing referencing the old surface may be
	// in flight, including a present the frame fence does not cover. SetPresentParameters
	// always calls RebuildSwapChainVulkan( true ) right after this, so that call skips
	// repeating it -- see QuiesceSwapChainStateVulkan's comment.
	QuiesceSwapChainStateVulkan();

	// Swapchain first: destroying it ends outstanding presents, which is what makes the
	// present-waited semaphores safe to destroy afterwards (RebuildSwapChainVulkan).
	if( m_swapChain != VK_NULL_HANDLE )
	{
		TrinityALImpl::FramePacer::OnSwapchainDestroy( m_device, m_swapChain );
		vkDestroySwapchainKHR( m_device, m_swapChain, nullptr );
		m_swapChain = VK_NULL_HANDLE;
		m_swapChainPresentMode = VK_PRESENT_MODE_MAX_ENUM_KHR;
	}

	VkInstance instance;
	FORWARD_HR( TrinityALImpl::GetVulkanInstance( instance ) );

	if( m_surface != VK_NULL_HANDLE )
	{
		vkDestroySurfaceKHR( instance, m_surface, nullptr );
		m_surface = VK_NULL_HANDLE;
	}

	if( m_presentParameters.outputWindow == 0 )
	{
		m_needsSwapChainRebuild = false;
		return S_OK;
	}

	FORWARD_HR( CreatePresentationSurface( instance, m_presentParameters.outputWindow, m_surface ) );
	return S_OK;
}

ALResult Tr2PrimaryRenderContextAL::WaitForSubmittedWork( double& waitedMs, const char*& status )
{
	// The same wait surface_detach's SetPresentParameters( null ) does before it destroys the
	// swapchain, moved forward to app_background.
	waitedMs = 0.0;
	if( !IsValid() )
	{
		status = "none";
		return E_INVALIDCALL;
	}
	const auto t0 = std::chrono::steady_clock::now();
	const VkResult result = vkDeviceWaitIdle( m_device );
	waitedMs = std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now() - t0 ).count();
	status = result == VK_SUCCESS ? "completed" : "error";
	return Vk2Al( result );
}

ALResult Tr2PrimaryRenderContextAL::SetPresentParameters( unsigned, const Tr2PresentParametersAL& presentationParameters )
{
	if( !IsValid() )
	{
		return E_INVALIDCALL;
	}

	const bool windowChanged = m_presentParameters.outputWindow != presentationParameters.outputWindow;
	m_presentParameters = presentationParameters;

	// Rebuilt now rather than flagged for later: the caller asked for this, and a resize
	// costs a frame whichever way it is spelled. The deferred path exists for failures
	// discovered inside Present, where there is no caller to report to.
	//
	// The command buffer is mid-recording here, and RebuildSwapChainVulkan waits the device
	// idle. What was recorded for this frame is submitted first, not discarded: it is not only
	// drawing into a back buffer that is about to go. Texture uploads and layout transitions
	// are recorded into the frame's buffer too, and each texture's tracked layout says they
	// ran. Discarding them left those textures UNDEFINED and empty for the life of the device
	// while every later frame sampled them as SHADER_READ_ONLY (VUID-vkCmdDraw-None-09600).
	// Turning an upscaler on resets the device during the first frames, while the scene's
	// textures are still arriving: on the S23 the space background's came out black unless
	// the validation layer slowed loading enough to move the uploads past the reset
	// (prototype-frame-pacing H4). The swap chain and its images still exist here, so the
	// buffer is legal to run; nothing is presented. BeginFrame starts a clean one below.
	//
	// Same window (a device reset, a resize): always submitted. A window that goes away or
	// changes: when the frame recorded anything past BeginFrame (m_frameRecordedWork), since
	// whatever it recorded the CPU side already counts as done; a frame holding only
	// BeginFrame's own commands is dropped. In practice that means submitted: TriDevice
	// presents and then records the next whole frame in the same pump (TriDeviceVulkan.cpp),
	// so at a teardown between pumps the buffer holds a rendered, unpresented frame (its
	// first command is the render job's Clear). Here the Android UI thread is waiting on this
	// call inside surfaceDestroyed: on the S23 the wait is about 43 ms (p95 48, the gate is
	// p95 50), against about 10 ms when the frame was dropped. Dropping it lost layout
	// transitions and one-off GPU writes (prototype-frame-pacing review, plan A). Taking the
	// wait out needs a separate upload buffer and a lazy acquire (the review's plans B and C).
	//
	// Guarded: a soak teardown can arrive after Present already ended the buffer, or after
	// a previous SetPresentParameters dropped the surface. Ending an un-recording buffer
	// is VUID-vkEndCommandBuffer-commandBuffer-00059. Recording also means BeginFrame
	// acquired an image, so the acquire semaphore FlushAndSyncVulkan waits on is signalled.
	if( windowChanged && m_commandBufferRecording )
	{
		CCP_LOG( "SetPresentParameters: window changed; frame %s (first: %s %s)",
			m_frameRecordedWork ? "carries work, submitted" : "empty, dropped",
			m_frameWorkSource ? m_frameWorkSource : "-", m_frameWorkDetail.c_str() );
	}
	if( m_commandBufferRecording && ( !windowChanged || m_frameRecordedWork ) )
	{
		// Leaves the buffer recording again, empty; a failure (a lost device) leaves it
		// either way for the old path below, which discards.
		const ALResult flushed = FlushAndSyncVulkan();
		if( FAILED( flushed ) )
		{
			CCP_AL_LOGWARN( "SetPresentParameters: could not submit the frame recorded so far; it is discarded" );
		}
	}
	if( m_commandBufferRecording )
	{
		EndRenderPassVulkan();
		vkEndCommandBuffer( m_commandBuffer );
		m_commandBufferRecording = false;
	}

	if( windowChanged )
	{
		FORWARD_HR( RecreateSurfaceVulkan() );
	}

	// windowChanged: RecreateSurfaceVulkan just quiesced this state for the surface it
	// tore down; repeating it here would be the double back-buffer/attachment teardown
	// F7 found, previously silent only because Tr2TextureAL::Destroy() no-ops on an
	// already-empty texture.
	ALResult rebuilt = RebuildSwapChainVulkan( /*alreadyQuiesced=*/windowChanged );
	if( FAILED( rebuilt ) )
	{
		return rebuilt;
	}

	if( m_surface == VK_NULL_HANDLE )
	{
		// Presentation dropped (surface-loss teardown). The next SetPresentParameters
		// with a live window rebuilds surface + swapchain.
		return S_OK;
	}

	FORWARD_HR( BeginFrame() );
	return S_OK;
}

VkImageView Tr2PrimaryRenderContextAL::GetDummyImageViewVulkan() const
{
	return m_dummyTexture.IsValid()
		? m_dummyTexture.m_texture->GetImageView( Tr2RenderContextEnum::COLOR_SPACE_LINEAR )
		: VK_NULL_HANDLE;
}

VkImageView Tr2PrimaryRenderContextAL::GetZeroImageViewVulkan( Tr2ShaderRegisterAL::RegisterType registerType ) const
{
	if( registerType < Tr2ShaderRegisterAL::SRV_TEXTURE1D || registerType > Tr2ShaderRegisterAL::SRV_TEXTURECUBEARRAY )
	{
		return VK_NULL_HANDLE;
	}
	return m_zeroImageViews[registerType - Tr2ShaderRegisterAL::SRV_TEXTURE1D];
}

// See GetZeroImageViewVulkan. Called once, at device creation; the images are cleared and
// in SHADER_READ_ONLY_OPTIMAL before it returns, ahead of any draw that could sample them.
ALResult Tr2PrimaryRenderContextAL::CreateZeroImagesVulkan()
{
	// RGBA8 UNORM: sampling, transfer and colour-attachment support (which multisampling
	// needs) are all mandatory for it, in every image type. A float view, so it matches
	// a shader that declares float components; an integer Texture2DArray<uint> would not
	// match it, the same as the 2D dummy.
	const VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
	const VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

	// The lowest sample count above 1 that the format offers for sampling. Texture2DMS
	// does not declare one, so any count matches the shader.
	VkSampleCountFlagBits msSamples = VK_SAMPLE_COUNT_1_BIT;
	{
		VkImageFormatProperties properties = {};
		if( vkGetPhysicalDeviceImageFormatProperties( m_physicalDevice, format, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, usage, 0, &properties ) == VK_SUCCESS )
		{
			for( uint32_t bit = VK_SAMPLE_COUNT_2_BIT; bit <= VK_SAMPLE_COUNT_64_BIT; bit <<= 1 )
			{
				if( properties.sampleCounts & bit )
				{
					msSamples = VkSampleCountFlagBits( bit );
					break;
				}
			}
		}
	}

	struct ImageSpec
	{
		VkImageType type;
		uint32_t layers;
		VkImageCreateFlags flags;
		VkSampleCountFlagBits samples;
	};
	const ImageSpec images[ZERO_IMAGE_COUNT] = {
		{ VK_IMAGE_TYPE_1D, 1, 0, VK_SAMPLE_COUNT_1_BIT },
		{ VK_IMAGE_TYPE_2D, 6, VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT, VK_SAMPLE_COUNT_1_BIT },
		{ VK_IMAGE_TYPE_2D, 1, 0, msSamples },
		{ VK_IMAGE_TYPE_3D, 1, 0, VK_SAMPLE_COUNT_1_BIT },
	};

	for( uint32_t i = 0; i < ZERO_IMAGE_COUNT; ++i )
	{
		if( i == ZERO_IMAGE_2DMS && msSamples == VK_SAMPLE_COUNT_1_BIT )
		{
			CCP_AL_LOGWARN( "Vulkan: no multisampled sampled-image support for R8G8B8A8_UNORM; unset Texture2DMS SRVs stay unwritten" );
			continue;
		}
		VkImageCreateInfo createInfo = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
		createInfo.flags = images[i].flags;
		createInfo.imageType = images[i].type;
		createInfo.format = format;
		createInfo.extent = { 1, 1, 1 };
		createInfo.mipLevels = 1;
		createInfo.arrayLayers = images[i].layers;
		createInfo.samples = images[i].samples;
		createInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
		createInfo.usage = usage;
		createInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		createInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		CR_RETURN_HR( Vk2Al( vkCreateImage( m_device, &createInfo, nullptr, &m_zeroImages[i] ) ) );

		VkMemoryRequirements requirements;
		vkGetImageMemoryRequirements( m_device, m_zeroImages[i], &requirements );
		CR_RETURN_HR( TrinityALImpl::AllocateMemory( m_zeroImageMemory[i], requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, *this ) );
		CR_RETURN_HR( Vk2Al( vkBindImageMemory( m_device, m_zeroImages[i], m_zeroImageMemory[i], 0 ) ) );
	}

	struct ViewSpec
	{
		Tr2ShaderRegisterAL::RegisterType registerType;
		ZeroImageKind image;
		VkImageViewType viewType;
		uint32_t layers;
	};
	const ViewSpec views[] = {
		{ Tr2ShaderRegisterAL::SRV_TEXTURE1D, ZERO_IMAGE_1D, VK_IMAGE_VIEW_TYPE_1D, 1 },
		{ Tr2ShaderRegisterAL::SRV_TEXTURE1DARRAY, ZERO_IMAGE_1D, VK_IMAGE_VIEW_TYPE_1D_ARRAY, 1 },
		{ Tr2ShaderRegisterAL::SRV_TEXTURE2DARRAY, ZERO_IMAGE_2D, VK_IMAGE_VIEW_TYPE_2D_ARRAY, 6 },
		{ Tr2ShaderRegisterAL::SRV_TEXTURE2DMS, ZERO_IMAGE_2DMS, VK_IMAGE_VIEW_TYPE_2D, 1 },
		{ Tr2ShaderRegisterAL::SRV_TEXTURE2DMSARRAY, ZERO_IMAGE_2DMS, VK_IMAGE_VIEW_TYPE_2D_ARRAY, 1 },
		{ Tr2ShaderRegisterAL::SRV_TEXTURE3D, ZERO_IMAGE_3D, VK_IMAGE_VIEW_TYPE_3D, 1 },
		{ Tr2ShaderRegisterAL::SRV_TEXTURECUBE, ZERO_IMAGE_2D, VK_IMAGE_VIEW_TYPE_CUBE, 6 },
		{ Tr2ShaderRegisterAL::SRV_TEXTURECUBEARRAY, ZERO_IMAGE_2D, VK_IMAGE_VIEW_TYPE_CUBE_ARRAY, 6 },
	};
	for( const auto& view : views )
	{
		if( m_zeroImages[view.image] == VK_NULL_HANDLE )
		{
			continue;
		}
		// VUID-VkImageViewCreateInfo-viewType-01004. A shader declaring TextureCubeArray
		// cannot be created without the feature either, so nothing is lost.
		if( view.viewType == VK_IMAGE_VIEW_TYPE_CUBE_ARRAY && !m_enabledFeatures.imageCubeArray )
		{
			continue;
		}
		VkImageViewCreateInfo createInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
		createInfo.image = m_zeroImages[view.image];
		createInfo.viewType = view.viewType;
		createInfo.format = format;
		createInfo.components = { VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY };
		createInfo.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, view.layers };
		CR_RETURN_HR( Vk2Al( vkCreateImageView( m_device, &createInfo, nullptr, &m_zeroImageViews[view.registerType - Tr2ShaderRegisterAL::SRV_TEXTURE1D] ) ) );
	}

	// UNDEFINED -> TRANSFER_DST, clear to transparent black, -> SHADER_READ_ONLY_OPTIMAL.
	// The read side is every stage: a fallback can be bound to a vertex, fragment or
	// compute shader alike.
	VkImageMemoryBarrier2 barriers[ZERO_IMAGE_COUNT];
	uint32_t barrierCount = 0;
	for( uint32_t i = 0; i < ZERO_IMAGE_COUNT; ++i )
	{
		if( m_zeroImages[i] == VK_NULL_HANDLE )
		{
			continue;
		}
		VkImageMemoryBarrier2 barrier = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
		barrier.srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
		barrier.srcAccessMask = 0;
		barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
		barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
		barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.image = m_zeroImages[i];
		barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, images[i].layers };
		barriers[barrierCount++] = barrier;
	}
	if( barrierCount == 0 )
	{
		return S_OK;
	}
	// In a command buffer of its own, submitted and waited for here -- not in the frame's.
	// SetPresentParameters ends and discards the frame being recorded, and TriDevice calls
	// it right after creating the device, so a clear recorded into the first frame never
	// ran: every draw that sampled these found them still UNDEFINED
	// (VUID-vkCmdDraw-None-09600, r28 on the S23). A one-off stall at device creation.
	VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
	CR_RETURN_HR( BeginSetupCommandsVulkan( commandBuffer ) );

	VkDependencyInfo dependencyInfo = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	dependencyInfo.imageMemoryBarrierCount = barrierCount;
	dependencyInfo.pImageMemoryBarriers = barriers;
	CmdPipelineBarrier2Vulkan( commandBuffer, &dependencyInfo );

	const VkClearColorValue zero = {};
	for( uint32_t b = 0; b < barrierCount; ++b )
	{
		vkCmdClearColorImage( commandBuffer, barriers[b].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &barriers[b].subresourceRange );

		barriers[b].srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
		barriers[b].srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
		barriers[b].dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
		barriers[b].dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT;
		barriers[b].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		barriers[b].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	}
	CmdPipelineBarrier2Vulkan( commandBuffer, &dependencyInfo );
	return SubmitSetupCommandsVulkan( commandBuffer );
}

// A command buffer from the frame pool for work that has to have run before the first frame
// (see CreateZeroImagesVulkan for why the first frame's own buffer cannot carry it).
ALResult Tr2PrimaryRenderContextAL::BeginSetupCommandsVulkan( VkCommandBuffer& commandBuffer )
{
	VkCommandBufferAllocateInfo allocateInfo = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
	allocateInfo.commandPool = m_frameData[m_frameIndex].commandPool;
	allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	allocateInfo.commandBufferCount = 1;
	commandBuffer = VK_NULL_HANDLE;
	CR_RETURN_HR( Vk2Al( vkAllocateCommandBuffers( m_device, &allocateInfo, &commandBuffer ) ) );

	VkCommandBufferBeginInfo beginInfo = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	const VkResult result = vkBeginCommandBuffer( commandBuffer, &beginInfo );
	if( result != VK_SUCCESS )
	{
		vkFreeCommandBuffers( m_device, m_frameData[m_frameIndex].commandPool, 1, &commandBuffer );
		commandBuffer = VK_NULL_HANDLE;
	}
	return Vk2Al( result );
}

// Ends, submits and waits for a buffer from BeginSetupCommandsVulkan, then frees it. A
// one-off stall at device creation.
ALResult Tr2PrimaryRenderContextAL::SubmitSetupCommandsVulkan( VkCommandBuffer commandBuffer )
{
	VkResult result = vkEndCommandBuffer( commandBuffer );
	bool submitted = false;
	if( result == VK_SUCCESS )
	{
		// The queue every frame is submitted to (see Present).
		VkCommandBufferSubmitInfo commandBufferInfo = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
		commandBufferInfo.commandBuffer = commandBuffer;
		VkSubmitInfo2 submitInfo = { VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
		submitInfo.commandBufferInfoCount = 1;
		submitInfo.pCommandBufferInfos = &commandBufferInfo;
		result = m_vkQueueSubmit2( m_presentQueue, 1, &submitInfo, VK_NULL_HANDLE );
		if( result == VK_SUCCESS )
		{
			submitted = true;
			result = vkQueueWaitIdle( m_presentQueue );
		}
	}
	// Freed once nothing can still be executing it: never submitted, or waited for. A
	// failed wait (a lost device) leaves it to the pool's destruction.
	if( !submitted || result == VK_SUCCESS )
	{
		vkFreeCommandBuffers( m_device, m_frameData[m_frameIndex].commandPool, 1, &commandBuffer );
	}
	return Vk2Al( result );
}

void Tr2PrimaryRenderContextAL::DestroyZeroImagesVulkan()
{
	// Only from Destroy, after vkDeviceWaitIdle, or from a failed CreateZeroImagesVulkan,
	// whose clear either never ran or was waited for; nothing in flight can still read them.
	for( auto& view : m_zeroImageViews )
	{
		if( view != VK_NULL_HANDLE )
		{
			vkDestroyImageView( m_device, view, nullptr );
			view = VK_NULL_HANDLE;
		}
	}
	for( uint32_t i = 0; i < ZERO_IMAGE_COUNT; ++i )
	{
		if( m_zeroImages[i] != VK_NULL_HANDLE )
		{
			vkDestroyImage( m_device, m_zeroImages[i], nullptr );
			m_zeroImages[i] = VK_NULL_HANDLE;
		}
		if( m_zeroImageMemory[i] != VK_NULL_HANDLE )
		{
			vkFreeMemory( m_device, m_zeroImageMemory[i], nullptr );
			m_zeroImageMemory[i] = VK_NULL_HANDLE;
		}
	}
}

// TRINITY_BINDING_STATS=<frames>: the direct binding model's CPU cost, sampled once per Present
// and summarised every <frames> frames in one log line (M2 of the v8 upgrade measures it once on
// a device; it gates nothing). Off unless asked for, read once. Each frame contributes the
// time Commit spent allocating and writing set 1 (vkCmdBindDescriptorSets is not in it), the
// sets and descriptors it wrote, the sets it reused and the commits, i.e. the draws and
// dispatches that reached the bindings. Only this, the primary render context's, bindings are
// counted -- the one every frame of the samples is recorded on.
namespace
{
template <typename T>
T Percentile( std::vector<T> values, double fraction )
{
	if( values.empty() )
	{
		return T();
	}
	std::sort( values.begin(), values.end() );
	const size_t index = std::min( values.size() - 1, size_t( fraction * double( values.size() - 1 ) + 0.5 ) );
	return values[index];
}

void NoteBindingStats( const Tr2ResourceBindings::Stats& stats, uint32_t window )
{
	static std::vector<uint64_t> writeNs, sets, descriptors, reused, commits;
	static uint64_t windows = 0;
	writeNs.push_back( stats.writeNanoseconds );
	sets.push_back( stats.setsWritten );
	descriptors.push_back( stats.descriptorsWritten );
	reused.push_back( stats.setsReused );
	commits.push_back( stats.commits );
	if( writeNs.size() < window )
	{
		return;
	}
	++windows;
	CCP_LOG( "binding stats: window=%llu frames=%u write_us p50=%.1f p95=%.1f max=%.1f | per frame p50: commits=%llu sets_written=%llu descriptors=%llu sets_reused=%llu",
			 (unsigned long long)windows, unsigned( writeNs.size() ),
			 Percentile( writeNs, 0.5 ) / 1000.0, Percentile( writeNs, 0.95 ) / 1000.0, Percentile( writeNs, 1.0 ) / 1000.0,
			 (unsigned long long)Percentile( commits, 0.5 ), (unsigned long long)Percentile( sets, 0.5 ),
			 (unsigned long long)Percentile( descriptors, 0.5 ), (unsigned long long)Percentile( reused, 0.5 ) );
	writeNs.clear();
	sets.clear();
	descriptors.clear();
	reused.clear();
	commits.clear();
}
}

ALResult Tr2PrimaryRenderContextAL::Present()
{
	if( !IsValid() )
	{
		return E_INVALIDCALL;
	}

	if( const uint32_t window = TrinityALImpl::BindingStatsWindowVulkan() )
	{
		NoteBindingStats( TakeResourceBindingStatsVulkan(), window );
	}

	if( !m_commandBufferRecording )
	{
		// BeginFrame never got as far as vkBeginCommandBuffer, so m_commandBuffer is the
		// previous slot's buffer and it is already submitted. Ending and submitting it
		// again is VUID-vkQueueSubmit-pCommandBuffers-00071. Try to start a frame instead
		// of presenting one that does not exist.
		FORWARD_HR( BeginFrame() );
		return S_FALSE;
	}

	EndRenderPassVulkan();

	// Whatever the frame left it in -- COLOR_ATTACHMENT_OPTIMAL after a draw,
	// TRANSFER_DST_OPTIMAL after a clear -- into PRESENT_SRC_KHR. The old barrier named
	// TRANSFER_DST_OPTIMAL as the source unconditionally, which was a lie in every frame
	// that ended with a draw.
	m_defaultBackBuffer.m_texture->TransitionVulkan( m_commandBuffer, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR );
	TrinityALImpl::FramePacer::FrameTimerEnd( m_commandBuffer, m_frameIndex );

	CR_RETURN_HR( Vk2Al( vkEndCommandBuffer( m_commandBuffer ) ) );
	m_commandBufferRecording = false;

	// Indexed by the image we acquired, not by the frame -- see the member's comment. The
	// windowless path has no swapchain and so no semaphores; VK_NULL_HANDLE there is what
	// the per-frame code put in this slot as well.
	VkSemaphore renderFinishedSemaphore = m_currentImage < m_finishedRenderingSemaphores.size()
		? m_finishedRenderingSemaphores[m_currentImage]
		: VK_NULL_HANDLE;

	// A FlushAndSyncVulkan earlier in the frame will already have consumed the acquire
	// semaphore; waiting on it a second time would wait for a signal that never comes.
	VkSemaphoreSubmitInfo waitInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	waitInfo.semaphore = m_frameData[m_frameIndex].imageAvailableSemaphore;
	waitInfo.stageMask = ACQUIRE_WAIT_STAGE;
	VkCommandBufferSubmitInfo commandBufferInfo = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
	commandBufferInfo.commandBuffer = m_commandBuffer;
	// Signalled once everything in the batch completes, which is what VkSubmitInfo
	// meant by pSignalSemaphores; ALL_COMMANDS is that meaning spelled as a stage.
	VkSemaphoreSubmitInfo signalInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	signalInfo.semaphore = renderFinishedSemaphore;
	signalInfo.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	VkSubmitInfo2 submitInfo = { VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
	submitInfo.waitSemaphoreInfoCount = m_acquireWaited ? 0u : 1u;
	submitInfo.pWaitSemaphoreInfos = m_acquireWaited ? nullptr : &waitInfo;
	submitInfo.commandBufferInfoCount = 1;
	submitInfo.pCommandBufferInfos = &commandBufferInfo;
	submitInfo.signalSemaphoreInfoCount = 1;
	submitInfo.pSignalSemaphoreInfos = &signalInfo;
	// This fence now stands for this frame. Recorded before the submit so that a submit
	// failure cannot leave the slot claiming a frame that was never sent.
	// Nothing below returns early on failure. Present used to bail through CR_RETURN_HR
	// here and again after vkQueuePresentKHR, having already called vkEndCommandBuffer --
	// so it never reached BeginFrame, the only caller of vkBeginCommandBuffer, and the
	// command buffer stayed ended for the life of the process. Every later vkCmd* was then
	// recorded against a buffer that was not recording, which is the section 13 cascade
	// arrived at from a routine window resize instead of a lost device.
	m_frameData[m_frameIndex].submittedFrame = m_recordingFrame;
	const VkResult submitResult = m_vkQueueSubmit2( m_presentQueue, 1, &submitInfo, m_frameData[m_frameIndex].fence );
	m_acquireWaited = true;

	// Only a submit that was accepted will ever signal the fence. A rejected one leaves it
	// unsignalled, and claiming otherwise is what puts a wait in front of a signal that is
	// never coming.
	if( submitResult == VK_SUCCESS )
	{
		m_frameData[m_frameIndex].fencePending = true;
	}

	// A lost device is the one thing a rebuild cannot fix, so it is the one thing that is
	// still reported as a hard failure.
	if( submitResult == VK_ERROR_DEVICE_LOST )
	{
		return E_FAIL;
	}

	VkPresentInfoKHR presentInfo = {
		VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
		nullptr,
		1,
		&renderFinishedSemaphore,
		1,
		&m_swapChain,
		&m_currentImage,
		nullptr
	};
	// Only presented if the submit worked; presenting an image whose rendering was never
	// submitted would wait on a semaphore that will never be signalled.
	VkResult presentResult = VK_SUCCESS;
	if( submitResult == VK_SUCCESS )
	{
		presentResult = TrinityALImpl::FramePacer::QueuePresent( m_presentQueue, &presentInfo );
		if( presentResult == VK_ERROR_DEVICE_LOST )
		{
			return E_FAIL;
		}
	}

	// VK_SUBOPTIMAL_KHR is a *success*: the frame was presented, and the swapchain no longer
	// matches the surface exactly. VK_ERROR_OUT_OF_DATE_KHR is a failure that says the same
	// thing more firmly, and a submit that failed for any other reason leaves the same mess
	// (see m_needsSwapChainRebuild). Those two always rebuild. SUBOPTIMAL rebuilds only when
	// the rebuild would produce a different swapchain.
	//
	// It used to rebuild on SUBOPTIMAL unconditionally, and on Android that is a livelock.
	// A portrait-natural device running a landscape app reports currentTransform=ROTATE_90;
	// GetSwapChainTransform deliberately asks for IDENTITY; so Android answers every present
	// with SUBOPTIMAL -- and the rebuild chose IDENTITY again. One vkDeviceWaitIdle and one
	// swapchain (six gralloc allocations, every back-buffer view, every attachment) per
	// frame, for the life of the process: shippreview at 14 fps where 68 was available on
	// the S23 Ultra, and nothing to show for it, since the display hardware does the
	// rotation as an overlay either way
	// (docs/spikes/artifacts/m6-android-fps-suboptimal-20260911.txt).
	const bool presentNeedsRebuild =
		presentResult == VK_SUBOPTIMAL_KHR ? !SwapChainMatchesSurfaceVulkan()
		                                    : presentResult != VK_SUCCESS;
	const bool needsRebuild =
		submitResult != VK_SUCCESS ||
		presentNeedsRebuild;
	if( needsRebuild )
	{
		m_needsSwapChainRebuild = true;
	}

	// TRINITY_SERIALIZE=1: drain the queue before beginning the next frame, so at most one
	// frame is ever in flight. The A/B that separates a cross-frame resource race from a
	// within-frame one.
	static const bool serialize = []{
		const char* value = getenv( "TRINITY_SERIALIZE" );
		return value && value[0] == '1';
	}();
	if( serialize )
	{
		vkQueueWaitIdle( m_presentQueue );
	}

	FORWARD_HR( BeginFrame() );

	// S_FALSE, not S_OK: the context is usable again and the caller need not do anything,
	// but a frame was lost. FAILED( S_FALSE ) is false, so a caller that only checks for
	// failure carries on -- which is what a resize should look like from above.
	return needsRebuild ? ALResult( S_FALSE ) : ALResult( S_OK );
}

ALResult Tr2PrimaryRenderContextAL::FlushAndSyncVulkan()
{
	if( !IsValid() )
	{
		return E_INVALIDCALL;
	}

	// Recording has to be outside a render pass instance to end the command buffer. The
	// backend already ends and lazily re-begins render passes mid-frame (see the clear
	// path in Tr2RenderContextVulkan.cpp), so dropping it here is not a new behaviour --
	// but it does mean a caller that flushes mid-pass pays a pass restart, which on a
	// tiler is a resolve and a reload. That is the tile-GPU cost this backend's design
	// notes warn about, and it is why only the stalls listed in the header call this.
	EndRenderPassVulkan();

	CR_RETURN_HR( Vk2Al( vkEndCommandBuffer( m_commandBuffer ) ) );
	m_commandBufferRecording = false;

	// No signal semaphore: nothing is being presented and nothing downstream is waiting
	// on this. The wait is the acquire semaphore, and only if Present has not taken it --
	// BeginFrame records a barrier against the acquired image, and that barrier is in the
	// command buffer being submitted here.
	VkSemaphoreSubmitInfo waitInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	waitInfo.semaphore = m_frameData[m_frameIndex].imageAvailableSemaphore;
	waitInfo.stageMask = ACQUIRE_WAIT_STAGE;
	VkCommandBufferSubmitInfo commandBufferInfo = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
	commandBufferInfo.commandBuffer = m_commandBuffer;
	VkSubmitInfo2 submitInfo = { VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
	submitInfo.waitSemaphoreInfoCount = m_acquireWaited ? 0u : 1u;
	submitInfo.pWaitSemaphoreInfos = m_acquireWaited ? nullptr : &waitInfo;
	submitInfo.commandBufferInfoCount = 1;
	submitInfo.pCommandBufferInfos = &commandBufferInfo;
	CR_RETURN_HR( Vk2Al( m_vkQueueSubmit2( m_presentQueue, 1, &submitInfo, VK_NULL_HANDLE ) ) );
	m_acquireWaited = true;

	// vkQueueWaitIdle rather than a fence: the frame fences belong to Present, and this
	// path is a stall regardless of how the wait is spelled.
	CR_RETURN_HR( Vk2Al( vkQueueWaitIdle( m_presentQueue ) ) );

	// The queue is idle, so every earlier frame has completed, and so has what this frame
	// recorded until here. The flush count says the latter (IsFinishedVulkan); the frame number
	// must not, because the frame goes on recording.
	m_flushedFrame = m_recordingFrame > 0 ? m_recordingFrame - 1 : 0;
	++m_flushCount;
	RefreshRenderedFrameCacheVulkan();

	// Carry on recording into the same command buffer. vkBeginCommandBuffer implicitly
	// resets it because the pool carries VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT.
	//
	// Deliberately NOT re-running BeginFrame's barrier: that one transitions the back
	// buffer from VK_IMAGE_LAYOUT_UNDEFINED, which discards its contents, and everything
	// drawn before this flush is in there. The layout persists across the submit, so
	// Present's barrier still finds TRANSFER_DST_OPTIMAL where it expects it.
	VkCommandBufferBeginInfo cmd_buffer_begin_info = {
		VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
		nullptr,
		VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
		nullptr
	};
	CR_RETURN_HR( Vk2Al( vkBeginCommandBuffer( m_commandBuffer, &cmd_buffer_begin_info ) ) );
	m_commandBufferRecording = true;
	m_frameRecordedWork = false;
	// The buffer was reset, and its bound pipeline with it.
	InvalidateAfterExternalCommandsVulkan();

	return S_OK;
}

uint64_t Tr2PrimaryRenderContextAL::GetRecordingFrameNumber() const
{
	return m_recordingFrame;
}

ALResult Tr2PrimaryRenderContextAL::AllocateUploadVulkan( VkDeviceSize size, VkBuffer& buffer, VkDeviceSize& offset, void*& mapped )
{
	return AllocateUploadChunkVulkan( size, 0, buffer, offset, mapped );
}

ALResult Tr2PrimaryRenderContextAL::AllocateUploadVulkan( VkDeviceSize size, VkDeviceSize alignment, VkDeviceAddress& address, void*& mapped )
{
	address = 0;
	mapped = nullptr;
	if( !m_caps.SupportsAccelerationStructuresVulkan() )
	{
		return E_INVALIDCALL;
	}
	VkBuffer buffer = VK_NULL_HANDLE;
	VkDeviceSize offset = 0;
	FORWARD_HR( AllocateUploadChunkVulkan( size, std::max<VkDeviceSize>( alignment, 1 ), buffer, offset, mapped ) );
	address = m_upload[m_frameIndex].address + offset;
	return S_OK;
}

ALResult Tr2PrimaryRenderContextAL::AllocateUploadChunkVulkan( VkDeviceSize size, VkDeviceSize addressAlignment, VkBuffer& buffer, VkDeviceSize& offset, void*& mapped )
{
	AssertRenderThreadVulkan( "AllocateUploadChunkVulkan" );
	UploadChunk& chunk = m_upload[m_frameIndex];
	// 16-byte aligned starts: nothing a vkCmdCopyBuffer source needs, everything a caller
	// writing vectors through the pointer is happier with. An address the GPU reads is aligned
	// as an address, not as an offset: the chunk's own address is only as aligned as its memory
	// requirements say, which need not cover a shader binding table's base alignment.
	auto startIn = [addressAlignment]( const UploadChunk& c ) -> VkDeviceSize {
		return addressAlignment ? TrinityALImpl::AlignUpVulkan( c.address + c.used, addressAlignment ) - c.address : ( c.used + 15 ) & ~VkDeviceSize( 15 );
	};
	VkDeviceSize start = startIn( chunk );
	if( chunk.buffer == VK_NULL_HANDLE || start + size > chunk.size )
	{
		// Doubling, from a megabyte: a frame's synchronized writes are a few screen quads and
		// a light buffer, and a chunk that was too small once is replaced by one that will
		// not be for that frame's shape again.
		VkDeviceSize wanted = std::max<VkDeviceSize>( VkDeviceSize( 1 ) << 20, ( size + addressAlignment ) * 2 );
		wanted = std::max( wanted, m_uploadReserve );
		FORWARD_HR( ReplaceUploadChunkVulkan( chunk, wanted ) );
		start = startIn( chunk );
	}
	buffer = chunk.buffer;
	offset = start;
	mapped = chunk.mapped + start;
	chunk.used = start + size;
	return S_OK;
}

ALResult Tr2PrimaryRenderContextAL::ReplaceUploadChunkVulkan( UploadChunk& chunk, VkDeviceSize wanted )
{
	// The chunk retires with this frame, not now: copies recorded earlier this frame
	// still read it, and DestroyLater frees it when this slot's fence has passed.
	if( chunk.buffer != VK_NULL_HANDLE )
	{
		vkUnmapMemory( m_device, chunk.memory );
		DestroyLaterVulkan( chunk.buffer, &vkDestroyBuffer );
		DestroyLaterVulkan( chunk.memory, &vkFreeMemory );
		chunk = UploadChunk();
	}
	// Ray tracing reads its per-frame data from here too (shader binding tables, TLAS
	// instance descriptors), by device address; a device without acceleration structures
	// keeps the transfer-source chunk it always had.
	VkBufferUsageFlags usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
	if( m_caps.SupportsAccelerationStructuresVulkan() )
	{
		usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
	}
	if( m_caps.SupportsRaytracing() )
	{
		usage |= VK_BUFFER_USAGE_SHADER_BINDING_TABLE_BIT_KHR;
	}
	FORWARD_HR( TrinityALImpl::CreateBuffer( chunk.buffer, chunk.memory, size_t( wanted ), usage,
		VkMemoryPropertyFlagBits( VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT ), *this ) );
	void* base = nullptr;
	const ALResult mappedResult = Vk2Al( vkMapMemory( m_device, chunk.memory, 0, VK_WHOLE_SIZE, 0, &base ) );
	if( FAILED( mappedResult ) )
	{
		DestroyLaterVulkan( chunk.buffer, &vkDestroyBuffer );
		DestroyLaterVulkan( chunk.memory, &vkFreeMemory );
		chunk = UploadChunk();
		return mappedResult;
	}
	if( usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT )
	{
		VkBufferDeviceAddressInfo addressInfo = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO };
		addressInfo.buffer = chunk.buffer;
		chunk.address = m_raytracing.getBufferDeviceAddress( m_device, &addressInfo );
	}
	chunk.mapped = static_cast<uint8_t*>( base );
	chunk.size = wanted;
	chunk.used = 0;
	return S_OK;
}

ALResult Tr2PrimaryRenderContextAL::ReserveBufferRingsVulkan( uint32_t, uint32_t vertexSlots, uint64_t uploadBytes, uint32_t descriptorPools )
{
	// A ring needs two slots to rename at all; one slot is a buffer written in place.
	const uint32_t cap = BufferRingSlotCapVulkan();
	auto clampSlots = [cap]( uint32_t slots ) {
		slots = std::max( slots, 2u );
		return cap >= 2 ? std::min( slots, cap ) : slots;
	};
	if( vertexSlots )
	{
		m_initialRenameSlots = clampSlots( vertexSlots );
	}
	if( !IsValid() )
	{
		return uploadBytes || descriptorPools ? E_INVALIDCALL : S_OK;
	}
	if( uploadBytes )
	{
		m_uploadReserve = std::max<VkDeviceSize>( m_uploadReserve, uploadBytes );
		// Every slot's chunk, not only the recording one's: DestroyLaterVulkan frees a retired
		// chunk after this frame, by which time the earlier frames that may read it are done too.
		for( UploadChunk& chunk : m_upload )
		{
			if( chunk.size < m_uploadReserve )
			{
				FORWARD_HR( ReplaceUploadChunkVulkan( chunk, m_uploadReserve ) );
			}
		}
	}
	if( descriptorPools )
	{
		FORWARD_HR( ReserveConstantPoolsVulkan( descriptorPools ) );
	}
	return S_OK;
}

void Tr2PrimaryRenderContextAL::ResetPipelineCreationCountsVulkan()
{
	for( uint32_t kind = 0; kind < PIPELINE_KIND_COUNT; ++kind )
	{
		m_pipelinesCreated[kind] = 0;
		m_pipelinesPrepared[kind] = 0;
	}
}

ALResult Tr2PrimaryRenderContextAL::AllocateRtScratchVulkan( VkDeviceSize size, VkDeviceAddress& address )
{
	address = 0;
	if( !m_caps.SupportsAccelerationStructuresVulkan() )
	{
		return E_INVALIDCALL;
	}
	// A refit may need no scratch (updateScratchSize 0 is legal); it still gets an address
	// inside the arena rather than a failed build.
	size = std::max<VkDeviceSize>( size, 1 );
	const VkDeviceSize alignment = std::max<VkDeviceSize>( m_accelerationStructureProperties.minAccelerationStructureScratchOffsetAlignment, 1 );
	RtScratchArena& arena = m_rtScratch[m_frameIndex];
	// Aligned as an address, not as an offset: the buffer's own address is only as aligned as
	// its memory requirements say, which need not cover the scratch alignment.
	VkDeviceAddress start = ( arena.address + arena.used + alignment - 1 ) / alignment * alignment;
	if( arena.buffer == VK_NULL_HANDLE || start + size > arena.address + arena.size )
	{
		// Builds recorded earlier this frame still use the old arena; it goes when this slot's
		// fence has passed.
		const VkDeviceSize retired = arena.size;
		if( arena.buffer != VK_NULL_HANDLE )
		{
			DestroyLaterVulkan( arena.buffer, &vkDestroyBuffer );
			DestroyLaterVulkan( arena.memory, &vkFreeMemory );
			arena = RtScratchArena();
		}
		VkDeviceSize wanted = std::max<VkDeviceSize>( VkDeviceSize( 1 ) << 20, size + alignment );
		wanted = std::max( wanted, retired * 2 );
		FORWARD_HR( TrinityALImpl::CreateBuffer( arena.buffer, arena.memory, size_t( wanted ), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, *this ) );
		VkBufferDeviceAddressInfo addressInfo = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO };
		addressInfo.buffer = arena.buffer;
		arena.address = m_raytracing.getBufferDeviceAddress( m_device, &addressInfo );
		arena.size = wanted;
		arena.used = 0;
		start = ( arena.address + alignment - 1 ) / alignment * alignment;
		// A handful of lines over a run: the arena only grows, and by doubling.
		CCP_AL_LOG( "vulkan: ray tracing scratch arena for frame slot %u is now %llu KiB", m_frameIndex, (unsigned long long)( wanted >> 10 ) );
	}
	address = start;
	arena.used = start + size - arena.address;
	return S_OK;
}

void Tr2PrimaryRenderContextAL::DestroyRtScratchVulkan()
{
	for( size_t i = 0; i < VIRTUAL_FRAMES; ++i )
	{
		RtScratchArena& arena = m_rtScratch[i];
		if( arena.buffer != VK_NULL_HANDLE )
		{
			vkDestroyBuffer( m_device, arena.buffer, nullptr );
			vkFreeMemory( m_device, arena.memory, nullptr );
		}
		arena = RtScratchArena();
	}
}

void Tr2PrimaryRenderContextAL::DestroyUploadVulkan()
{
	for( size_t i = 0; i < VIRTUAL_FRAMES; ++i )
	{
		UploadChunk& chunk = m_upload[i];
		if( chunk.buffer == VK_NULL_HANDLE )
		{
			continue;
		}
		vkUnmapMemory( m_device, chunk.memory );
		vkDestroyBuffer( m_device, chunk.buffer, nullptr );
		vkFreeMemory( m_device, chunk.memory, nullptr );
		chunk = UploadChunk();
	}
}

VkDeviceSize Tr2PrimaryRenderContextAL::GetUniformBufferOffsetAlignmentVulkan() const
{
	const VkDeviceSize alignment = m_physicalDeviceProperties.limits.minUniformBufferOffsetAlignment;
	return alignment < 16 ? 16 : alignment;
}

uint64_t Tr2PrimaryRenderContextAL::GetRenderedFrameNumber() const
{
	if( m_device == VK_NULL_HANDLE )
	{
		return m_flushedFrame;
	}

	// Start from the newest frame that has actually been submitted -- never from
	// m_recordingFrame, because the frame being recorded has not been sent to the GPU and
	// a frame that was begun and then abandoned never will be.
	uint64_t rendered = 0;
	for( size_t i = 0; i < VIRTUAL_FRAMES; ++i )
	{
		if( m_frameData[i].submittedFrame > rendered )
		{
			rendered = m_frameData[i].submittedFrame;
		}
	}

	// Then pull it back below anything still in flight. The answer has to be "every frame
	// up to N is done", not "some frame N is done", because that is what the callers
	// compare against -- and with VIRTUAL_FRAMES in flight the newest fence can signal
	// while an older one has not. A slot whose fence is not pending is not in flight: BeginFrame
	// waited on it and reset it, or its submit failed. Polling that reset fence would hold the
	// answer three frames behind for the whole frame.
	for( size_t i = 0; i < VIRTUAL_FRAMES; ++i )
	{
		if( m_frameData[i].submittedFrame != 0 &&
			m_frameData[i].fencePending &&
			vkGetFenceStatus( m_device, m_frameData[i].fence ) != VK_SUCCESS &&
			rendered > m_frameData[i].submittedFrame - 1 )
		{
			rendered = m_frameData[i].submittedFrame - 1;
		}
	}

	return rendered > m_flushedFrame ? rendered : m_flushedFrame;
}

void Tr2PrimaryRenderContextAL::RunPendingDestroysVulkan( std::vector<PendingDestroy>& pendingDestroys )
{
	for( const PendingDestroy& pending : pendingDestroys )
	{
		if( pending.destroyFunction )
		{
			( *pending.destroyFunction )( m_device, pending.object, nullptr );
		}
		else
		{
			m_memoryBlocks.Free( m_device, pending.range );
		}
	}
	pendingDestroys.clear();
}

void Tr2PrimaryRenderContextAL::RefreshRenderedFrameCacheVulkan()
{
	const uint64_t rendered = GetRenderedFrameNumber();
	const uint64_t beforeRecording = m_recordingFrame > 0 ? m_recordingFrame - 1 : 0;
	m_renderedFrameCache = rendered < beforeRecording ? rendered : beforeRecording;
}

bool Tr2PrimaryRenderContextAL::WaitForFrameVulkan( uint64_t frame )
{
	if( frame <= m_renderedFrameCache )
	{
		return true;
	}
	if( frame >= m_recordingFrame )
	{
		return false;
	}
	for( size_t i = 0; i < VIRTUAL_FRAMES; ++i )
	{
		if( m_frameData[i].submittedFrame != frame )
		{
			continue;
		}
		// A slot whose fence is not pending was either waited on and reset by BeginFrame, or
		// its submit failed and the GPU never ran it. The fence is left signalled: BeginFrame
		// waits on it again and resets it.
		if( m_frameData[i].fencePending &&
			vkWaitForFences( m_device, 1, &m_frameData[i].fence, VK_FALSE, FRAME_FENCE_TIMEOUT_NS ) != VK_SUCCESS )
		{
			return false;
		}
		RefreshRenderedFrameCacheVulkan();
		return true;
	}
	// No frame slot holds it: the frame was begun and abandoned without a submit, or its slot
	// has been reused, which BeginFrame does only after waiting on the slot's fence.
	return true;
}

Tr2PrimaryRenderContextAL::RingSlotAtCapVulkan Tr2PrimaryRenderContextAL::ClaimRingSlotAtCapVulkan( BufferRingKindVulkan kind, uint64_t slotFrame )
{
	AssertRenderThreadVulkan( "ClaimRingSlotAtCapVulkan" );
	if( !g_bufferRingNoOverwriteVulkan )
	{
		++m_bufferRingEvents[kind][BUFFER_RING_OVERWRITE];
		return RingSlotAtCapVulkan::REUSE;
	}
	if( WaitForFrameVulkan( slotFrame ) )
	{
		++m_bufferRingEvents[kind][BUFFER_RING_WAIT];
		return RingSlotAtCapVulkan::REUSE;
	}
	++m_bufferRingEvents[kind][BUFFER_RING_SPILL];
	return RingSlotAtCapVulkan::SPILL;
}

void Tr2PrimaryRenderContextAL::StopOnWrongThreadVulkan( const char* what, CcpThreadId_t renderThread ) const
{
	CCP_AL_LOGERR( "vulkan: %s called on thread %llu, but the render thread is %llu; this state has no lock, stopping", what,
		(unsigned long long)CcpGetCurrentThreadId(), (unsigned long long)renderThread );
#ifdef _MSC_VER
	__debugbreak();
#else
	__builtin_trap();
#endif
}

void Tr2PrimaryRenderContextAL::ResetBufferRingEventCountsVulkan()
{
	for( auto& kind : m_bufferRingEvents )
	{
		for( auto& count : kind )
		{
			count = 0;
		}
	}
}

ALResult Tr2PrimaryRenderContextAL::BeginFrame()
{
	NoteRenderThreadVulkan();

	// The one place that is between frames by construction, so the one place a rebuild can
	// happen. Anything Present discovered too late to act on lands here.
	if( m_needsSwapChainRebuild )
	{
		ALResult rebuilt = RebuildSwapChainVulkan();
		if( FAILED( rebuilt ) )
		{
			return rebuilt;
		}
		if( rebuilt == S_FALSE )
		{
			// Minimised window: nothing to acquire and nothing to record into. The flag
			// stays set, so the next frame tries again.
			return S_FALSE;
		}
	}

	++m_recordingFrame;

	m_frameIndex = ( m_frameIndex + 1 ) % VIRTUAL_FRAMES;

	// Everything below this wait -- resetting the fence, running the slot's pending
	// destroys, acquiring into its semaphore, re-beginning its command buffer -- is
	// illegal while the slot's previous submission is still in flight. So a wait that did
	// not succeed has to stop the frame, not be noted and stepped over.
	//
	// It was noted and stepped over. vkWaitForFences reports VK_TIMEOUT as a Vulkan
	// *success* code, and in release builds CR is `#define CR( x ) x` -- it evaluates its
	// argument and discards the result -- so a timeout fell straight through. Validation
	// named every step of what followed, in order, and one timeout produced all of it:
	//
	//   VUID-vkResetFences-pFences-01123            x1   the fence, still in flight
	//   VUID-vkDestroyBuffer-buffer-00922           x2   pendingDestroys, still in use
	//   VUID-vkAcquireNextImageKHR-semaphore-01779  x1
	//   VUID-vkBeginCommandBuffer-commandBuffer-00049 x1 the buffer, still pending
	//   VUID-vkQueueSubmit-pCommandBuffers-00071    x12  and then it is resubmitted
	//
	// followed by 428 -commandBuffer-recording messages, 13 lost devices and 12 failed
	// tests. Intermittently: 3 full-suite runs in 22, always triggered in the same test
	// and always with those exact counts.
	//
	// The old budget was one second, which a full run under core + sync + thread-safety +
	// best-practices validation exceeds on its own -- the test it always triggered in
	// takes 832ms of wall time by itself. A hung GPU does not need a short timeout here to
	// be caught: on Windows the TDR resets the device after about two seconds and the wait
	// returns VK_ERROR_DEVICE_LOST, which is the honest signal and fails this the same way.
	// The budget is bounded rather than UINT64_MAX only because Android and Linux have no
	// TDR to fall back on.
	if( m_frameData[m_frameIndex].fencePending )
	{
		const VkResult waited = vkWaitForFences( m_device, 1, &m_frameData[m_frameIndex].fence, VK_FALSE, FRAME_FENCE_TIMEOUT_NS );
		if( waited != VK_SUCCESS )
		{
			// m_frameIndex has already moved and m_commandBuffer still names the previous
			// slot's submitted buffer, so this must not look like a frame that can be
			// presented. See m_commandBufferRecording.
			return E_FAIL;
		}

		vkResetFences( m_device, 1, &m_frameData[m_frameIndex].fence );
		m_frameData[m_frameIndex].fencePending = false;
	}
	RefreshRenderedFrameCacheVulkan();

	RunPendingDestroysVulkan( m_frameData[m_frameIndex].pendingDestroys );

	// Before the acquire, which can fail and leave the frame unbegun: the slot's blocks are taken
	// back whenever its fence wait has passed.
	m_frameConstants.BeginFrame( m_frameIndex, m_recordingFrame, m_renderedFrameCache );

	CR_RETURN_HR( Vk2Al( vkAcquireNextImageKHR( m_device, m_swapChain, UINT64_MAX, m_frameData[m_frameIndex].imageAvailableSemaphore, VK_NULL_HANDLE, &m_currentImage ) ) );
	// The fence above has been waited on, so nothing submitted for this slot is still in
	// flight and its upload memory can be handed out again. The constant set of the last
	// frame is not bound again in this one; its pools are reset by Tr2DescriptorPoolGroups
	// once the GPU has finished every frame that used them.
	BeginFrameConstantsVulkan();
	m_upload[m_frameIndex].used = 0;
	m_rtScratch[m_frameIndex].used = 0;
	// The open batch's "before" barrier, if any, is in the last frame's command buffer, and
	// whatever that frame recorded after it is not ordered before this frame's first build.
	m_asBatch.open = false;

	m_defaultBackBuffer.m_texture->SetCurrentImageVulkan( m_currentImage );

	// vkAcquireNextImageKHR gives no guarantee about the contents or the layout of the
	// image it hands back, so the frame starts by declaring it UNDEFINED and transitioning
	// from there. Carrying PRESENT_SRC_KHR over from the last frame would be a promise the
	// presentation engine never made.
	m_defaultBackBuffer.m_texture->SetLayoutVulkan( VK_IMAGE_LAYOUT_UNDEFINED );
	m_commandBuffer = m_frameData[m_frameIndex].commandBuffer;
	if( g_bindingCacheVulkan )
	{
		// The slot's fence was waited on above, so nothing from its pool is pending. One pool
		// reset replaces the implicit reset vkBeginCommandBuffer does per buffer.
		vkResetCommandPool( m_device, m_frameData[m_frameIndex].commandPool, 0 );
	}
	// A new command buffer has no pipeline bound.
	InvalidateAfterExternalCommandsVulkan();

	// Freshly signalled, and nothing has waited on it yet. See the member's comment.
	m_acquireWaited = false;

	VkCommandBufferBeginInfo cmd_buffer_begin_info = {
		VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
		nullptr,
		VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
		nullptr
	};

	CR_RETURN_HR( Vk2Al( vkBeginCommandBuffer( m_commandBuffer, &cmd_buffer_begin_info ) ) );
	m_commandBufferRecording = true;
	TrinityALImpl::FramePacer::FrameTimerBegin( m_physicalDevice, m_device, m_commandBuffer, m_frameIndex );

	// Straight to COLOR_ATTACHMENT_OPTIMAL, which is where SetPass wants it and where the
	// render pass now declares both its initial and final layout. It used to land in
	// TRANSFER_DST_OPTIMAL, which only suited the clear path and left every pass claiming
	// an initialLayout it did not have.
	m_defaultBackBuffer.m_texture->TransitionVulkan( m_commandBuffer, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, ACQUIRE_WAIT_STAGE );

	SetRenderTarget( m_defaultBackBuffer );

	// Everything above is BeginFrame's own and is redone by the next one, so a frame that
	// holds only this much can be dropped. See m_frameRecordedWork.
	m_frameRecordedWork = false;

	return S_OK;
}

VkBuffer Tr2PrimaryRenderContextAL::GetZeroBufferVulkan() const
{
	return m_zeroBuffer;
}

void Tr2PrimaryRenderContextAL::ChooseDynamicConstantsVulkan()
{
	const VkPhysicalDeviceLimits& limits = m_physicalDeviceProperties.limits;
	m_dynamicConstantsVulkan = g_dynamicConstantsVulkan;
	const char* forced = getenv( "TRINITY_VULKAN_DYNAMIC_CONSTANTS" );
	if( forced && ( strcmp( forced, "0" ) == 0 || strcmp( forced, "1" ) == 0 ) )
	{
		m_dynamicConstantsVulkan = forced[0] == '1';
	}
	m_dynamicConstantLimitVulkan = limits.maxDescriptorSetUniformBuffersDynamic;
	const char* limit = getenv( "TRINITY_VULKAN_DYNAMIC_CONSTANTS_LIMIT" );
	if( limit && *limit )
	{
		m_dynamicConstantLimitVulkan = std::min( m_dynamicConstantLimitVulkan, uint32_t( strtoul( limit, nullptr, 10 ) ) );
	}
	CCP_AL_LOGNOTICE( "vulkan: set 0 %s (setting vulkanDynamicConstants %s%s); limits: maxDescriptorSetUniformBuffersDynamic %u, "
					  "maxPerStageDescriptorUniformBuffers %u, maxDescriptorSetUniformBuffers %u, maxUniformBufferRange %u, "
					  "minUniformBufferOffsetAlignment %llu; dynamic programs take at most %u bindings",
					  m_dynamicConstantsVulkan ? "UNIFORM_BUFFER_DYNAMIC where a program fits" : "UNIFORM_BUFFER",
					  g_dynamicConstantsVulkan ? "on" : "off",
					  forced && *forced ? ", overridden by TRINITY_VULKAN_DYNAMIC_CONSTANTS" : "",
					  limits.maxDescriptorSetUniformBuffersDynamic, limits.maxPerStageDescriptorUniformBuffers,
					  limits.maxDescriptorSetUniformBuffers, limits.maxUniformBufferRange,
					  (unsigned long long)limits.minUniformBufferOffsetAlignment, m_dynamicConstantLimitVulkan );
}

void Tr2PrimaryRenderContextAL::CreateConstantPlaceholderVulkan()
{
	if( !m_dynamicConstantsVulkan )
	{
		return;
	}
	// As large as any uniform block a shader may declare, so a shader that reads an unset binding
	// stays inside the descriptor's range and reads zeros.
	const VkDeviceSize range = std::min<VkDeviceSize>( m_physicalDeviceProperties.limits.maxUniformBufferRange, 65536 );
	ALResult hr = TrinityALImpl::CreateBuffer( m_constantPlaceholder, m_constantPlaceholderMemory, size_t( range ), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
		VkMemoryPropertyFlagBits( VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT ), *this );
	void* mapped = nullptr;
	if( SUCCEEDED( hr ) && vkMapMemory( m_device, m_constantPlaceholderMemory, 0, VK_WHOLE_SIZE, 0, &mapped ) == VK_SUCCESS )
	{
		memset( mapped, 0, size_t( range ) );
		vkUnmapMemory( m_device, m_constantPlaceholderMemory );
		m_constantPlaceholderRange = range;
		return;
	}
	CCP_AL_LOGERR( "vulkan: the constant placeholder buffer could not be created; set 0 stays UNIFORM_BUFFER" );
	if( m_constantPlaceholder )
	{
		vkDestroyBuffer( m_device, m_constantPlaceholder, nullptr );
		vkFreeMemory( m_device, m_constantPlaceholderMemory, nullptr );
	}
	m_constantPlaceholder = VK_NULL_HANDLE;
	m_constantPlaceholderMemory = VK_NULL_HANDLE;
	m_dynamicConstantsVulkan = false;
}

bool Tr2CapsAL::SupportsStorageImage( Tr2RenderContextEnum::PixelFormat format ) const
{
	if( m_physicalDevice == VK_NULL_HANDLE )
	{
		return false;
	}
	const VkFormat vkFormat = TrinityALImpl::GetVulkanFormat( format );
	if( vkFormat == VK_FORMAT_UNDEFINED )
	{
		return false;
	}
	VkFormatProperties properties = {};
	vkGetPhysicalDeviceFormatProperties( m_physicalDevice, vkFormat, &properties );
	return ( properties.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT ) != 0;
}

void Tr2PrimaryRenderContextAL::DeleteUpscalingTechniqueVulkan()
{
	if( m_upscalingTechnique == nullptr )
	{
		return;
	}
	// Frames in flight still read the technique's images and pipelines, and a switch is rare
	// enough that a full wait costs nothing worth saving.
	if( m_device != VK_NULL_HANDLE )
	{
		vkDeviceWaitIdle( m_device );
	}
	delete m_upscalingTechnique;
	m_upscalingTechnique = nullptr;
}

Tr2UpscalingAL::Result Tr2PrimaryRenderContextAL::BuildUpscalingTechniqueVulkan()
{
	DeleteUpscalingTechniqueVulkan();

	const UpscalingRequest& request = m_upscalingRequest;
	if( request.technique == Tr2UpscalingAL::Technique::NONE )
	{
		return Tr2UpscalingAL::Result::OK;
	}
	if( std::find( TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES.begin(), TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES.end(), request.technique ) == TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES.end() )
	{
		m_upscalingRequest = UpscalingRequest();
		return Tr2UpscalingAL::Result::TECHNIQUE_NOT_SUPPORTED;
	}

	Tr2UpscalingTechniqueAL* technique = TrinityALImpl::CreateUpscalingTechnique( *this, request.technique, request.setting, request.frameGeneration, request.adapter );
	if( technique == nullptr )
	{
		m_upscalingRequest = UpscalingRequest();
		return Tr2UpscalingAL::Result::TECHNIQUE_NOT_SUPPORTED;
	}
	if( !technique->IsAvailable() )
	{
		delete technique;
		m_upscalingRequest = UpscalingRequest();
		return Tr2UpscalingAL::Result::HARDWARE_NOT_SUPPORTED;
	}
	m_upscalingTechnique = technique;
	return Tr2UpscalingAL::Result::OK;
}

Tr2UpscalingAL::Result Tr2PrimaryRenderContextAL::EnableUpscaling( Tr2UpscalingAL::Technique tech, Tr2UpscalingAL::Setting setting, bool framegeneration, uint32_t adapter )
{
	m_upscalingRequest.technique = tech;
	m_upscalingRequest.setting = setting;
	m_upscalingRequest.frameGeneration = framegeneration;
	m_upscalingRequest.adapter = adapter;

	if( m_device == VK_NULL_HANDLE )
	{
		DeleteUpscalingTechniqueVulkan();
		return Tr2UpscalingAL::Result::OK;
	}
	return BuildUpscalingTechniqueVulkan();
}

Tr2UpscalingContextAL* Tr2PrimaryRenderContextAL::GetUpscalingContext( uint32_t upscalingContextID ) const
{
	if( m_upscalingTechnique == nullptr )
	{
		return nullptr;
	}
	return m_upscalingTechnique->GetContext( upscalingContextID );
}

Tr2UpscalingContextAL* Tr2PrimaryRenderContextAL::CreateUpscalingContext( Tr2UpscalingAL::UpscalingContextParams params, uint32_t existingContext )
{
	if( m_upscalingTechnique == nullptr || params.displayWidth == 0 || params.displayHeight == 0 )
	{
		return nullptr;
	}
	return m_upscalingTechnique->CreateContext( params, existingContext );
}

void Tr2PrimaryRenderContextAL::DeleteUpscalingContext( uint32_t contextID )
{
	if( m_upscalingTechnique == nullptr )
	{
		return;
	}
	m_upscalingTechnique->DeleteContext( contextID );
}

Tr2UpscalingAL::UpscalingInfo Tr2PrimaryRenderContextAL::GetUpscalingInfo( uint32_t upscalingContextID ) const
{
	Tr2UpscalingAL::UpscalingInfo info = Tr2UpscalingAL::UpscalingInfo();
	auto context = GetUpscalingContext( upscalingContextID );
	if( context != nullptr )
	{
		info.temporal = m_upscalingTechnique->IsTemporal();
		info.upscalingAmount = context->GetUpscalingAmount();
		info.mipLevelBias = context->GetMipLevelBias( info.temporal );
		info.hasSharpening = context->HasSharpening();
		context->GetJitter( info.jitterX, info.jitterY );
		context->GetRenderDimensions( info.renderWidth, info.renderHeight );
		context->GetDisplayDimensions( info.displayWidth, info.displayHeight );
		m_upscalingTechnique->GetState( info.technique, info.setting, info.frameGeneration );
	}
	return info;
}

std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>> Tr2PrimaryRenderContextAL::GetSupportedUpscalingTechniques( uint32_t adapter )
{
	std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>> supported;
	if( m_device == VK_NULL_HANDLE )
	{
		return supported;
	}
	for( const auto technique : TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES )
	{
		std::unique_ptr<Tr2UpscalingTechniqueAL> probe( TrinityALImpl::CreateUpscalingTechnique( *this, technique, Tr2UpscalingAL::Setting::NATIVE, false, adapter ) );
		if( !probe || !probe->IsAvailable() )
		{
			continue;
		}
		uint32_t allSettings = 0;
		for( const auto setting : probe->GetAvailableSettings() )
		{
			allSettings |= setting;
		}
		supported.push_back( { technique, allSettings, probe->SupportsFrameGeneration() } );
	}
	return supported;
}

void Tr2PrimaryRenderContextAL::GetUpscalingSetup( Tr2UpscalingAL::Technique& technique, Tr2UpscalingAL::Setting& setting, bool& framegeneration, bool& temporal ) const
{
	if( m_upscalingTechnique )
	{
		m_upscalingTechnique->GetState( technique, setting, framegeneration );
		temporal = m_upscalingTechnique->IsTemporal();
		return;
	}
	// Before the device exists the request is what will be built; it reads as applied until
	// CreateDevice finds out otherwise.
	technique = m_device == VK_NULL_HANDLE ? m_upscalingRequest.technique : Tr2UpscalingAL::Technique::NONE;
	setting = m_device == VK_NULL_HANDLE ? m_upscalingRequest.setting : Tr2UpscalingAL::Setting::NATIVE;
	framegeneration = false;
	temporal = false;
}

void Tr2PrimaryRenderContextAL::MarkFrameEvent( Tr2RenderContextEnum::FrameEvent frameEvent )
{
	if( m_upscalingTechnique )
	{
		m_upscalingTechnique->MarkFrameEvent( frameEvent );
	}
}
#endif
