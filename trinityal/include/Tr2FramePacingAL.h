// Copyright © 2026 CCP ehf.

#pragma once

#include <cstdint>

// Frame-pacing settings shared by the mobile backends (prototype-frame-pacing). They are
// registered as trinity.settings in TriDevice.cpp and set from Python before the device is
// created; the backends read them at swapchain creation and before every present.
//
//   androidJavaVM, androidActivity  Android: the JavaVM* and a JNI global reference to the
//                                   Activity (kept alive by the caller), which Swappy needs.
//   framePacingSwappy               Android: Swappy at present (default) or plain
//                                   vkQueuePresentKHR (the bootstrap then paces frames).
//   framePacingIntervalNs           the minimum time between presents, 0 = the display's
//                                   refresh period. Android: Swappy's swap interval. iOS:
//                                   presentDrawable:afterMinimumDuration:.
//   framePacingLogPresented         iOS: log each drawable's presentedTime (diagnostics).
namespace Tr2FramePacingAL
{
extern int64_t g_androidJavaVM;
extern int64_t g_androidActivity;
extern bool g_swappy;
extern int64_t g_intervalNs;
extern bool g_logPresented;
}
