// Copyright © 2026 CCP ehf.

#pragma once

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include <cstdint>
#include <vector>

#include <vulkan/vulkan.h>

#include "../include/Tr2FramePacingAL.h"

// Frame pacing for the Vulkan backend on Android (prototype-frame-pacing): the Android Frame
// Pacing library (Swappy, games-frame-pacing) between the backend and vkQueuePresentKHR.
//
// Swappy decides when each frame reaches the display -- the cap's interval, or the refresh
// period when there is no cap -- and blocks in SwappyVk_queuePresent until the previous frame's
// GPU work is done, which is what lets the bootstrap start the next frame as soon as one is
// submitted instead of waiting for a vsync callback. It uses VK_GOOGLE_display_timing when the
// device has it and its own Choreographer thread otherwise.
//
// Swappy needs the JavaVM and the Activity (SwappyVk_initAndGetRefreshCycleDuration). Trinity
// exports nothing to C++, so they arrive as integers through trinity.settings
// (Tr2FramePacingAL.h). With framePacingSwappy off this falls through to vkQueuePresentKHR;
// framePacingIntervalNs is read again before every present, so a changed cap applies from the
// next frame.
//
// Everywhere but Android every call is a pass-through.
namespace TrinityALImpl
{
namespace FramePacer
{
// Before vkCreateDevice: adds the device extensions Swappy wants that the device has
// (VK_GOOGLE_display_timing). The names stay valid for the life of the process.
void AddDeviceExtensions( VkPhysicalDevice physicalDevice, std::vector<const char*>& extensions );

// After vkGetDeviceQueue for the present queue.
void OnDevice( VkDevice device, VkQueue presentQueue, uint32_t presentQueueFamily );

// After a swapchain is created or rebuilt, with the window it presents to (ANativeWindow*).
void OnSwapchain( VkPhysicalDevice physicalDevice, VkDevice device, VkSwapchainKHR swapchain, uintptr_t window );

// Before vkDestroySwapchainKHR.
void OnSwapchainDestroy( VkDevice device, VkSwapchainKHR swapchain );

// Before vkDestroyDevice.
void OnDeviceDestroy( VkDevice device );

// In place of vkQueuePresentKHR.
VkResult QueuePresent( VkQueue queue, const VkPresentInfoKHR* presentInfo );

// The frame's GPU time (Tr2FramePacingAL::g_gpuFrameMs): BeginFrame calls FrameTimerBegin right
// after vkBeginCommandBuffer, once the slot's fence has been waited on, so the slot's previous
// pair is complete and is read then; Present calls FrameTimerEnd before vkEndCommandBuffer.
void FrameTimerBegin( VkPhysicalDevice physicalDevice, VkDevice device, VkCommandBuffer commandBuffer, uint32_t slot );
void FrameTimerEnd( VkCommandBuffer commandBuffer, uint32_t slot );
}
}

#endif
