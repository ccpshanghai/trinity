// Copyright © 2023 CCP ehf.

#include "StdAfx.h"

#if ( TRINITY_PLATFORM == TRINITY_METAL )

#include "TriDevice.h"

#include "RenderJob/Tr2RenderJobs.h"

using namespace Tr2RenderContextEnum;

CCP_STATS_DECLARED_ELSEWHERE( presentTime );

extern bool g_upscalingRequestChecks;


void TriDevice::HandleRenderTick( Be::Time realTime, Be::Time simTime )
{
	USE_MAIN_THREAD_RENDER_CONTEXT();

	if( !renderContext.IsValid() )
	{
		return;
	}

	if( ShouldSkipFrame() )
	{
		Throttle();
		return;
	}

	// A request the render context already runs needs no build; rebuilding it would only replace
	// the technique and drop every context's history.
	if( m_upscalingChanged && g_upscalingRequestChecks && m_upscalingRequest == GetAppliedUpscaling() )
	{
		m_upscalingChanged = false;
	}

	if( m_upscalingChanged )
	{
		const UpscalingState applied = GetAppliedUpscaling();
		CreateUpscalingTechnique( mAdapter );
		if( g_upscalingRequestChecks && GetAppliedUpscaling() == applied )
		{
			CCP_LOGNOTICE( "Upscaler unchanged (%s); no device reset", Tr2UpscalingAL::GetTechniqueName( applied.technique ) );
		}
		else if( g_upscalingRequestChecks )
		{
			// No device reset: the technique belongs to the render context and nothing else the reset
			// rebuilds depends on it. Render drivers find their upscaling contexts gone and create new
			// ones this frame (EveSpaceSceneRenderDriver::SetupUpscaling); the render-size targets are
			// pool textures asked for at the new size, and the output size is unchanged. The frame
			// being recorded keeps the old technique's textures alive, since Metal command buffers
			// retain what they reference. A reset would drop this tick and present an empty frame.
			CCP_LOGNOTICE( "Upscaler changed to %s; no device reset", Tr2UpscalingAL::GetTechniqueName( GetAppliedUpscaling().technique ) );
		}
		else
		{
			CCP_LOGNOTICE( "Resetting device - Upscaler changed" );
			ResetDevice();
			return;
		}
	}

	if( mDeviceLost )
	{
		return;
	}
	Tr2RenderContext_GetMainThreadRenderContext().MarkFrameEvent( Tr2RenderContextEnum::FRAME_EVENT_UPDATE_STARTED );

	if( m_renderJobs )
	{
		m_renderJobs->RunUpdate( realTime, simTime );
	}
	Tr2RenderContext_GetMainThreadRenderContext().MarkFrameEvent( Tr2RenderContextEnum::FRAME_EVENT_UPDATE_FINISHED );

	m_postUpdateCallbacks->Update();

	{
		Tr2RenderContext_GetMainThreadRenderContext().MarkFrameEvent( Tr2RenderContextEnum::FRAME_EVENT_PRESENT_STARTED );
		TRINITY_STATS_SCOPED_TIME( presentTime );
		CR_RETURN( renderContext.Present() );
		Tr2RenderContext_GetMainThreadRenderContext().MarkFrameEvent( Tr2RenderContextEnum::FRAME_EVENT_PRESENT_FINISHED );
	}

	renderContext.MarkFrameEvent( Tr2RenderContextEnum::FRAME_EVENT_RENDERING_STARTED );
	if( !Render() )
	{
		CCP_LOGERR( "Failed to render a frame" );
	}
	renderContext.MarkFrameEvent( Tr2RenderContextEnum::FRAME_EVENT_RENDERING_FINISHED );
}

// -- Smaller helpers to enable big methods like TriDevice::Render to be mostly API neutral.

// Do we have a valid device pointer? Lower level question than "do we have a valid renderContext",
// so first question may be true while second one is still false.
bool TriDevice::DeviceExists()
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	return renderContext.IsValid();
}

// --------------------------------------------------------------------------------------
// Description:
//   A chance for device to respond to application window being activated/deactivated.
//   Not implemented for DX9 - we are happy with how windows behaves in DX9.
// Arguments:
//   activated - true if application was activated; false otherwise
// --------------------------------------------------------------------------------------
void TriDevice::ApplicationActivated( ApplicationActivation )
{
}

#endif
