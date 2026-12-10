// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "Tr2FramePacerVulkan.h"
#include "ALLog.h"

#include <cstring>
#include <string>

#if defined( __ANDROID__ )
#include <jni.h>
#include <swappy/swappyVk.h>
#endif

namespace TrinityALImpl
{
namespace FramePacer
{
using Tr2FramePacingAL::g_androidActivity;
using Tr2FramePacingAL::g_androidJavaVM;
using Tr2FramePacingAL::g_intervalNs;
using Tr2FramePacingAL::g_swappy;

#if defined( __ANDROID__ )
namespace
{
// The swapchain Swappy is on, if any. One swapchain at a time: the backend has one.
VkDevice s_device = VK_NULL_HANDLE;
VkSwapchainKHR s_swapchain = VK_NULL_HANDLE;
uint64_t s_refreshNs = 0;
int64_t s_appliedIntervalNs = -1;
bool s_queueSet = false;

JNIEnv* EngineThreadEnv()
{
	JavaVM* vm = reinterpret_cast<JavaVM*>( g_androidJavaVM );
	if( !vm )
	{
		return nullptr;
	}
	JNIEnv* env = nullptr;
	if( vm->GetEnv( reinterpret_cast<void**>( &env ), JNI_VERSION_1_6 ) == JNI_OK )
	{
		return env;
	}
	// The engine's thread is the host's android_main, which the host attaches to the VM for its
	// whole life, so GetEnv above is the normal path. A host that does not is attached here and
	// left attached, since Swappy calls into Java from this thread at every swapchain.
	JavaVMAttachArgs args{ JNI_VERSION_1_6, "CarbonEngine", nullptr };
	if( vm->AttachCurrentThread( &env, &args ) != JNI_OK )
	{
		return nullptr;
	}
	return env;
}

void ApplyInterval()
{
	if( s_swapchain == VK_NULL_HANDLE || s_appliedIntervalNs == g_intervalNs )
	{
		return;
	}
	s_appliedIntervalNs = g_intervalNs;
	// Without a cap: the shortest interval any display offers (120 Hz), not the refresh period
	// Swappy read at init. On an adaptive display that period is whatever mode was current then
	// (24 Hz on an idle S23), and Swappy also picks the display mode from the swap interval, so
	// starting from it holds both the frames and the display at 24 Hz. Swappy rounds the interval
	// up to a period the display has.
	const uint64_t kNoCapIntervalNs = 1000000000ull / 120;
	const uint64_t interval = g_intervalNs > 0 ? uint64_t( g_intervalNs ) : kNoCapIntervalNs;
	// A cap is a fixed interval; without one Swappy may move the interval with the frame time
	// (auto swap interval), which is what keeps a 9-15 ms frame on 2 vsyncs at 120 Hz instead of
	// alternating 1 and 2.
	SwappyVk_setAutoSwapInterval( g_intervalNs <= 0 );
	SwappyVk_setSwapIntervalNS( s_device, s_swapchain, interval );
	CCP_AL_LOG( "frame pacing: Swappy swap interval %.3f ms (%s), auto swap interval %s",
		double( interval ) / 1e6, g_intervalNs > 0 ? "cap" : "no cap, shortest",
		g_intervalNs <= 0 ? "on" : "off" );
}
}
#endif

void AddDeviceExtensions( VkPhysicalDevice physicalDevice, std::vector<const char*>& extensions )
{
#if defined( __ANDROID__ )
	if( !g_swappy )
	{
		return;
	}
	uint32_t count = 0;
	vkEnumerateDeviceExtensionProperties( physicalDevice, nullptr, &count, nullptr );
	std::vector<VkExtensionProperties> available( count );
	if( count )
	{
		vkEnumerateDeviceExtensionProperties( physicalDevice, nullptr, &count, available.data() );
	}
	uint32_t required = 0;
	SwappyVk_determineDeviceExtensions( physicalDevice, count, available.data(), &required, nullptr );
	// Swappy writes the names into caller-owned buffers; they are kept for the process, because
	// vkCreateDevice reads them later through `extensions`.
	static std::vector<std::string> s_names;
	std::vector<char*> buffers( required );
	std::vector<std::vector<char>> storage( required, std::vector<char>( VK_MAX_EXTENSION_NAME_SIZE + 1, 0 ) );
	for( uint32_t i = 0; i < required; ++i )
	{
		buffers[i] = storage[i].data();
	}
	SwappyVk_determineDeviceExtensions( physicalDevice, count, available.data(), &required, buffers.data() );
	for( uint32_t i = 0; i < required; ++i )
	{
		bool already = false;
		for( const char* name : extensions )
		{
			already = already || std::strcmp( name, buffers[i] ) == 0;
		}
		if( already )
		{
			continue;
		}
		s_names.emplace_back( buffers[i] );
		CCP_AL_LOG( "frame pacing: Swappy asks for device extension %s", buffers[i] );
	}
	for( const std::string& name : s_names )
	{
		bool already = false;
		for( const char* existing : extensions )
		{
			already = already || name == existing;
		}
		if( !already )
		{
			extensions.push_back( name.c_str() );
		}
	}
	if( required == 0 )
	{
		CCP_AL_LOG( "frame pacing: the device has no VK_GOOGLE_display_timing; Swappy will use its Choreographer fallback" );
	}
#else
	(void)physicalDevice;
	(void)extensions;
#endif
}

void OnDevice( VkDevice device, VkQueue presentQueue, uint32_t presentQueueFamily )
{
#if defined( __ANDROID__ )
	if( !g_swappy )
	{
		return;
	}
	SwappyVk_setQueueFamilyIndex( device, presentQueue, presentQueueFamily );
	s_queueSet = true;
#else
	(void)device;
	(void)presentQueue;
	(void)presentQueueFamily;
#endif
}

void OnSwapchain( VkPhysicalDevice physicalDevice, VkDevice device, VkSwapchainKHR swapchain, uintptr_t window )
{
#if defined( __ANDROID__ )
	if( !g_swappy )
	{
		CCP_AL_LOG( "frame pacing: Swappy off (framePacingSwappy); vkQueuePresentKHR with FIFO" );
		return;
	}
	if( !s_queueSet )
	{
		CCP_AL_LOGERR( "frame pacing: Swappy has no present queue (OnDevice was not called); Swappy off" );
		return;
	}
	JNIEnv* env = EngineThreadEnv();
	jobject activity = reinterpret_cast<jobject>( g_androidActivity );
	if( !env || !activity )
	{
		CCP_AL_LOGERR( "frame pacing: no JavaVM or Activity (androidJavaVM %d, androidActivity %d); Swappy off",
			int( g_androidJavaVM != 0 ), int( g_androidActivity != 0 ) );
		return;
	}
	uint64_t refreshNs = 0;
	if( !SwappyVk_initAndGetRefreshCycleDuration( env, activity, physicalDevice, device, swapchain, &refreshNs ) )
	{
		CCP_AL_LOGERR( "frame pacing: SwappyVk_initAndGetRefreshCycleDuration failed; Swappy off" );
		return;
	}
	if( env->ExceptionCheck() )
	{
		env->ExceptionDescribe();
		env->ExceptionClear();
	}
	SwappyVk_setWindow( device, swapchain, reinterpret_cast<ANativeWindow*>( window ) );
	s_device = device;
	s_swapchain = swapchain;
	s_refreshNs = refreshNs;
	s_appliedIntervalNs = -1;
	bool enabled = false;
	SwappyVk_isEnabled( swapchain, &enabled );
	CCP_AL_LOG( "frame pacing: Swappy on swapchain %p, refresh period %.3f ms, enabled %d",
		reinterpret_cast<void*>( swapchain ), double( refreshNs ) / 1e6, int( enabled ) );
	ApplyInterval();
#else
	(void)physicalDevice;
	(void)device;
	(void)swapchain;
	(void)window;
#endif
}

void OnSwapchainDestroy( VkDevice device, VkSwapchainKHR swapchain )
{
#if defined( __ANDROID__ )
	if( swapchain != VK_NULL_HANDLE && swapchain == s_swapchain )
	{
		SwappyVk_destroySwapchain( device, swapchain );
		s_swapchain = VK_NULL_HANDLE;
	}
#else
	(void)device;
	(void)swapchain;
#endif
}

namespace
{
const uint32_t TIMER_SLOTS = 8;
VkDevice s_timerDevice = VK_NULL_HANDLE;
VkQueryPool s_timerPool = VK_NULL_HANDLE;
double s_tickNs = 0.0;
bool s_timerPending[TIMER_SLOTS] = {};
bool s_timerUnavailable = false;
}

void FrameTimerBegin( VkPhysicalDevice physicalDevice, VkDevice device, VkCommandBuffer commandBuffer, uint32_t slot )
{
	if( s_timerUnavailable || slot >= TIMER_SLOTS || commandBuffer == VK_NULL_HANDLE )
	{
		return;
	}
	if( s_timerPool == VK_NULL_HANDLE )
	{
		VkPhysicalDeviceProperties properties;
		vkGetPhysicalDeviceProperties( physicalDevice, &properties );
		VkQueryPoolCreateInfo info = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
		info.queryType = VK_QUERY_TYPE_TIMESTAMP;
		info.queryCount = 2 * TIMER_SLOTS;
		if( properties.limits.timestampPeriod == 0.0f || vkCreateQueryPool( device, &info, nullptr, &s_timerPool ) != VK_SUCCESS )
		{
			s_timerUnavailable = true;
			CCP_AL_LOG( "frame pacing: no timestamp queries; the frame's GPU time is not recorded" );
			return;
		}
		s_timerDevice = device;
		s_tickNs = properties.limits.timestampPeriod;
		for( bool& pending : s_timerPending )
		{
			pending = false;
		}
		CCP_AL_LOG( "frame pacing: frame GPU timer on (%.3f ns a tick)", s_tickNs );
	}
	if( s_timerPending[slot] )
	{
		uint64_t stamps[2] = {};
		if( vkGetQueryPoolResults( device, s_timerPool, 2 * slot, 2, sizeof( stamps ), stamps, sizeof( uint64_t ), VK_QUERY_RESULT_64_BIT ) == VK_SUCCESS && stamps[1] >= stamps[0] )
		{
			Tr2FramePacingAL::g_gpuFrameMs = float( double( stamps[1] - stamps[0] ) * s_tickNs / 1.0e6 );
			++Tr2FramePacingAL::g_gpuFrameSerial;
		}
		s_timerPending[slot] = false;
	}
	vkCmdResetQueryPool( commandBuffer, s_timerPool, 2 * slot, 2 );
	vkCmdWriteTimestamp( commandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, s_timerPool, 2 * slot );
}

void FrameTimerEnd( VkCommandBuffer commandBuffer, uint32_t slot )
{
	if( s_timerPool == VK_NULL_HANDLE || slot >= TIMER_SLOTS || commandBuffer == VK_NULL_HANDLE )
	{
		return;
	}
	vkCmdWriteTimestamp( commandBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s_timerPool, 2 * slot + 1 );
	s_timerPending[slot] = true;
}

void OnDeviceDestroy( VkDevice device )
{
	if( s_timerPool != VK_NULL_HANDLE && s_timerDevice == device )
	{
		vkDestroyQueryPool( device, s_timerPool, nullptr );
		s_timerPool = VK_NULL_HANDLE;
		s_timerDevice = VK_NULL_HANDLE;
	}
#if defined( __ANDROID__ )
	if( s_queueSet )
	{
		if( s_swapchain != VK_NULL_HANDLE )
		{
			SwappyVk_destroySwapchain( device, s_swapchain );
			s_swapchain = VK_NULL_HANDLE;
		}
		SwappyVk_destroyDevice( device );
		s_queueSet = false;
	}
#else
	(void)device;
#endif
}

VkResult QueuePresent( VkQueue queue, const VkPresentInfoKHR* presentInfo )
{
#if defined( __ANDROID__ )
	if( s_swapchain != VK_NULL_HANDLE && g_swappy )
	{
		ApplyInterval();
		return SwappyVk_queuePresent( queue, presentInfo );
	}
#endif
	return vkQueuePresentKHR( queue, presentInfo );
}
}
}

#endif
