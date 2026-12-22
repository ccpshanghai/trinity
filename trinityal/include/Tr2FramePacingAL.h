// Copyright © 2026 CCP ehf.

#pragma once

#include <cstdint>

// Frame-pacing settings shared by the mobile backends (prototype-frame-pacing). They are
// registered as trinity.settings in TriDevice.cpp and set from Python before the device is
// created; the backends read them at swapchain creation and before every present.
//
//   androidJavaVM, androidActivity  Android: the JavaVM* and a JNI global reference to the
//                                   Activity (kept alive by the caller), which Swappy needs.
//   framePacingSwappy               Android: Swappy at present (true), or plain
//                                   vkQueuePresentKHR with no Swappy call at all (false, the
//                                   default: the host paces its own frames).
//   framePacingIntervalNs           the minimum time between presents, 0 = the display's
//                                   refresh period. Android: Swappy's swap interval. iOS:
//                                   presentDrawable:afterMinimumDuration:.
//   framePacingLogPresented         iOS: log each drawable's presentedTime (diagnostics).
//
// And four the backends write and Python reads once a frame (app/framework/framepacing.py), for
// the per-frame workload record. GPU results arrive a frame or two late, so each value is the
// latest one and its serial says whether it is new:
//
//   framePacingGpuFrameMs, framePacingGpuFrameSerial      a whole frame's GPU time. Vulkan:
//                                   timestamps at the start and end of the frame's command
//                                   buffer (Tr2FramePacerVulkan). Metal: the frame's command
//                                   buffers' GPUEndTime - GPUStartTime, summed.
//   framePacingUpscaleGpuMs, framePacingUpscaleGpuSerial  the upscale pass's GPU time
//                                   (Tr2GpuTimerAL around the dispatch; sampled, not every frame).
namespace Tr2FramePacingAL
{
extern int64_t g_androidJavaVM;
extern int64_t g_androidActivity;
extern bool g_swappy;
extern int64_t g_intervalNs;
extern bool g_logPresented;
extern float g_gpuFrameMs;
extern int64_t g_gpuFrameSerial;
extern float g_upscaleGpuMs;
extern int64_t g_upscaleGpuSerial;
}
