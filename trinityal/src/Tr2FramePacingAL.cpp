// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "include/Tr2FramePacingAL.h"

namespace Tr2FramePacingAL
{
int64_t g_androidJavaVM = 0;
int64_t g_androidActivity = 0;
bool g_swappy = false;
int64_t g_intervalNs = 0;
bool g_logPresented = false;
float g_gpuFrameMs = -1.0f;
int64_t g_gpuFrameSerial = 0;
float g_upscaleGpuMs = -1.0f;
int64_t g_upscaleGpuSerial = 0;
}
