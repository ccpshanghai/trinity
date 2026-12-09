// Copyright © 2026 CCP ehf.

// The VMA implementation unit of a Vulkan build. Both TrinityAL_vulkan (Tr2MemoryBlocksVulkan) and
// trinity (Tr2VirtualAllocator) use VMA's virtual blocks, and a program that links only
// TrinityAL_vulkan, such as TrinityALTest_vulkan, must find the implementation too, so it is
// compiled here. Other backends compile it in Tr2VirtualAllocator.cpp. Only the virtual-block API
// is used, so VMA gets no Vulkan entry points.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN

#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 0
#define VMA_VULKAN_VERSION 1000000
#define VMA_STATS_STRING_ENABLED 0
#define VMA_IMPLEMENTATION
#include "vk_mem_alloc.h"

#endif
