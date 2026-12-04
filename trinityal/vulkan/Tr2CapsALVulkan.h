// Copyright © 2026 CCP ehf.

#pragma once

#include "../Tr2RenderContextEnum.h"

#if TRINITY_PLATFORM==TRINITY_VULKAN

#define TRINITY_PLATFORM_SUPPORTS_BUFFER_SHADER_RESOURCES 1
#define TRINITY_PLATFORM_SUPPORTS_BUFFER_COUNTERS 0
#define TRINITY_PLATFORM_SUPPORTS_UNORDERED_ACCESS 1
#define TRINITY_PLATFORM_SUPPORTS_COMPUTE 1
#define TRINITY_PLATFORM_SUPPORTS_TEXTURE_ARRAYS 1
#define TRINITY_PLATFORM_SUPPORTS_MSAA_SAMPLE 1
#define TRINITY_PLATFORM_SUPPORTS_RENDER_PASS_HINTS 0
#define TRINITY_PLATFORM_IS_LOW_PERFORMACE 0
#define TRINITY_PLATFORM_MAX_CONSTANT_BUFFER_SIZE ( 64 * 1024 )
// 1 says this backend has ray-tracing classes to compile; whether *this* device can use them
// is SupportsRaytracing() below, decided at device creation (dx12 and metal follow the same
// split). TrinityAL_vulkan is one library for Windows, Android and Linux, so the S23 gets the
// classes too and is kept off them by the run-time answer alone.
#define TRINITY_PLATFORM_SUPPORTS_RAY_TRACING 1
// 1 says this backend has ASTC rows in its format table; whether *this* device samples them is
// SupportsAstcTextures() below, decided at device creation from textureCompressionASTC_LDR.
#define TRINITY_PLATFORM_SUPPORTS_ASTC_TEXTURES 1


// How much of Vulkan ray tracing the device was created with; Vulkan-internal, the public
// question stays Tr2CapsAL::SupportsRaytracing(). Each level adds to the one below:
// - ACCELERATION_STRUCTURE: VK_KHR_acceleration_structure and VK_KHR_deferred_host_operations,
//   the accelerationStructure and bufferDeviceAddress features and their entry points --
//   structures can be built, buffers carry device addresses (BLAS / TLAS creation, the build
//   scratch arena, build-input buffer usage). Room for ray queries, which need structures and
//   no pipeline; nothing in the engine uses them, so no device is created at this level today.
// - PIPELINE: plus VK_KHR_ray_tracing_pipeline, rayTracingPipeline and its entry points --
//   pipelines, shader binding tables, DispatchRays.
// A device is created at PIPELINE or at NONE (Tr2PrimaryRenderContextAL::CreateDevice), so one
// without the pipeline extension -- the S23, which has acceleration_structure and ray_query --
// keeps the device creation it had before ray tracing existed in this backend.
enum class RaytracingLevelVulkan : uint8_t
{
	NONE = 0,
	ACCELERATION_STRUCTURE = 1,
	PIPELINE = 2,
};

class Tr2CapsAL
{
public:
	// True when the device was created with shaderFloat16 and shaderInt16 enabled. Arm ASR's
	// shaders use both. TRINITY_VULKAN_FLOAT16=0 forces it off on a device that has them.
	bool SupportsFloat16() const
	{
		return m_supportsFloat16;
	}
	// Whether an optimally tiled image of this format can be a storage image on the device.
	// False with no device.
	bool SupportsStorageImage( Tr2RenderContextEnum::PixelFormat format ) const;
	bool SupportsGpuBuffer() const
	{
		return true;
	}
	// false, and this is the honest answer rather than a convenient one. dx11, dx12, metal
	// and the stub all report true; this backend reports false because Tr2SwapChainAL::Create
	// returns E_NOTIMPL, and a capability query that says yes to something the create call
	// refuses is simply wrong. The lie was the true.
	//
	// It is not implemented by decision, not by omission. A standalone swapchain is a second
	// VkSurfaceKHR and a second VkSwapchainKHR with its own acquire/present handshake, and it
	// exists for desktop tools with several top-level windows -- a phone has one surface, one
	// swapchain, and no second window to open. Multiple viewports inside one window need none
	// of it: that is render-to-texture composited into the one back buffer, which works.
	//
	// The six SwapChain tests guard their bodies on this query, so they now do nothing rather
	// than fail. That is the capability contract working as designed, but it does mean those
	// six are no longer coverage of anything -- see section 23.
	bool SupportsStandaloneSwapChain() const
	{
		return false;
	}
	bool SupportsVertexShaderTextures() const
	{
		return true;
	}
	bool SupportsVariableRefreshRate() const
	{
		return false;
	}
	// True only when the device was created with VK_KHR_acceleration_structure,
	// VK_KHR_ray_tracing_pipeline and VK_KHR_deferred_host_operations, the
	// accelerationStructure, rayTracingPipeline and bufferDeviceAddress features, and every
	// ray-tracing entry point resolved -- see Tr2PrimaryRenderContextAL::CreateDevice. When
	// false the device, its buffers and its allocations are created exactly as before ray
	// tracing existed in this backend. Its meaning on every backend: structures can be built
	// and DispatchRays traces them; on Vulkan that is RaytracingLevelVulkan::PIPELINE.
	bool SupportsRaytracing() const
	{
		return m_raytracingLevel == RaytracingLevelVulkan::PIPELINE;
	}
	// Vulkan only: acceleration structures can be built (and buffers carry device addresses).
	// Implied by SupportsRaytracing(); on its own it is a level no device is created with yet
	// (see RaytracingLevelVulkan).
	bool SupportsAccelerationStructuresVulkan() const
	{
		return m_raytracingLevel >= RaytracingLevelVulkan::ACCELERATION_STRUCTURE;
	}
	RaytracingLevelVulkan GetRaytracingLevelVulkan() const
	{
		return m_raytracingLevel;
	}
	// ASTC sampling, the one M3 asks about. A capability, not a platform (spec D7): the answer
	// differs between two Metal devices, so a compile-time #if would be wrong even here.
	bool SupportsAstcTextures() const
	{
		// True only when the device was created with textureCompressionASTC_LDR enabled, which
		// Tr2PrimaryRenderContextAL::CreateDevice does whenever the physical device reports it
		// (mobile GPUs do; desktop NVIDIA and AMD do not). UtilitiesVulkan.cpp maps the six
		// LDR ASTC formats and their sRGB pairs.
		return m_supportsAstcTextures;
	}

private:
	Tr2CapsAL() :
		m_raytracingLevel( RaytracingLevelVulkan::NONE ),
		m_supportsAstcTextures( false ),
		m_supportsFloat16( false ),
		m_physicalDevice( VK_NULL_HANDLE )
	{
	}

	Tr2CapsAL( const Tr2CapsAL& other ) :
		m_raytracingLevel( other.m_raytracingLevel ),
		m_supportsAstcTextures( other.m_supportsAstcTextures ),
		m_supportsFloat16( other.m_supportsFloat16 ),
		m_physicalDevice( other.m_physicalDevice )
	{
	}

	Tr2CapsAL& operator=( const Tr2CapsAL& other )
	{
		m_raytracingLevel = other.m_raytracingLevel;
		m_supportsAstcTextures = other.m_supportsAstcTextures;
		m_supportsFloat16 = other.m_supportsFloat16;
		m_physicalDevice = other.m_physicalDevice;
		return *this;
	}

	RaytracingLevelVulkan m_raytracingLevel;
	bool m_supportsAstcTextures;
	bool m_supportsFloat16;
	VkPhysicalDevice m_physicalDevice;

	friend class Tr2PrimaryRenderContextAL;
};

#endif
