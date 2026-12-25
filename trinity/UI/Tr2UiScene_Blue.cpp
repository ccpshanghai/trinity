// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2UiScene.h"

BLUE_DEFINE( Tr2UiScene );

const Be::ClassInfo* Tr2UiScene::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2UiScene, "A user interface made of nodes. Update lays it out, Render draws it." )
		MAP_INTERFACE( Tr2UiScene )
		MAP_INTERFACE( ITr2Scene )
		MAP_INTERFACE( ITr2Updateable )

		MAP_ATTRIBUTE(
			"root",
			m_root,
			"The container that everything else is in. It is as big as the viewport.",
			Be::READ )

		MAP_METHOD_AND_WRAP(
			"SetViewport",
			SetViewport,
			"Sets the size to lay out and draw for, in pixels.\n"
			":param width: Width in pixels\n"
			":param height: Height in pixels\n"
			":param dpiScale: Number of pixels in one UI unit" )

		MAP_ATTRIBUTE(
			"dpiScale",
			m_dpiScale,
			"Number of pixels in one UI unit. See SetViewport.",
			Be::READ )

		MAP_ATTRIBUTE(
			"sizeChangeCallback",
			m_sizeChangeCallback,
			"Called with a node and its new width and height in UI units, for every node that the\n"
			"layout gave another size, in the same frame and before it is drawn. What it changes is\n"
			"laid out in that frame too. The scene keeps the callback alive, so it must not refer to\n"
			"the scene or a node in it, or neither ever goes away.",
			Be::READWRITE )

		MAP_ATTRIBUTE(
			"passCount",
			m_passCount,
			"How many times the last update laid out: 0 if nothing had changed",
			Be::READ )

		MAP_ATTRIBUTE(
			"commitTime",
			m_frameTimings.commit,
			"Milliseconds the last update took to copy changed nodes to the renderer. This and the\n"
			"next ones include what GetAbsoluteSize did since the update before.",
			Be::READ )

		MAP_ATTRIBUTE(
			"layoutTime",
			m_frameTimings.layout,
			"Milliseconds the last update took for the layout",
			Be::READ )

		MAP_ATTRIBUTE(
			"publishTime",
			m_frameTimings.publish,
			"Milliseconds the last update took to copy the new places back to the nodes",
			Be::READ )

		MAP_ATTRIBUTE(
			"dispatchTime",
			m_frameTimings.dispatch,
			"Milliseconds the last update spent in the size callback, without what that laid out",
			Be::READ )

		MAP_ATTRIBUTE(
			"renderTime",
			m_renderTime,
			"Milliseconds the CPU took to draw the last frame",
			Be::READ )

		MAP_PROPERTY_READONLY(
			"liveNodes",
			GetLiveNodeCount,
			"How many nodes there are, in all scenes and outside of them" )

		MAP_PROPERTY_READONLY(
			"liveRenderObjects",
			GetLiveRenderObjectCount,
			"How many objects draw them, with the ones whose nodes are gone but not yet removed" )

	EXPOSURE_END()
}
