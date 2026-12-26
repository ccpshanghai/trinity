// Copyright © 2026 CCP ehf.

#pragma once

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include <cstdint>

namespace TrinityALImpl
{
	// When a piece of GPU work was recorded, for Tr2PrimaryRenderContextAL::IsFinishedVulkan.
	// The frame number alone cannot say that a flush has finished work of the frame that is
	// still being recorded.
	struct RecordingPointVulkan
	{
		uint64_t frame = 0;
		uint64_t flushCount = 0;
	};
}

#endif
