// Copyright © 2026 CCP ehf.

#pragma once

#ifndef Tr2UiScene_h
#define Tr2UiScene_h

#include "include/ITr2Scene.h"
#include "Tr2UiContainerNode.h"

// A user interface: the root of its nodes, and the order in which things happen in a frame.
//
//   Commit     copies what code changed on the nodes to the renderer
//   Layout     the renderer lays out what that affects
//   Publish    copies the new places back to the nodes
//   Dispatch   tells Python about new sizes, all of them before anything is drawn
//
// What Python changes in answer to a new size is laid out in the same frame, which starts another
// pass. An interface that never settles is stopped after a number of passes and goes on in the next
// frame.
BLUE_CLASS( Tr2UiScene ) :
	public ITr2Scene
{
public:
	EXPOSE_TO_BLUE();

	Tr2UiScene( IRoot* lockobj = nullptr );
	~Tr2UiScene();

	// The size is in pixels; the DPI scale is the number of pixels in one UI unit.
	void SetViewport( float width, float height, float dpiScale );
	float GetDpiScale() const;

	// Lays out what has changed, or only the part that decides about one node. Tells nobody: the new
	// sizes wait for the next Update.
	void LayOutNow( Tr2UiNode* node );

	//////////////////////////////////////////////////////////////////////////
	// ITr2Updateable
	void Update( Be::Time realTime, Be::Time simTime ) override;

	//////////////////////////////////////////////////////////////////////////
	// ITr2Scene
	void Render( Tr2RenderContext& renderContext ) override;
	void RenderDebugInfo( Tr2RenderContext& renderContext ) override;

private:
	bool NeedsUpdate() const;
	void Commit();
	void Publish();
	void DispatchSizeChanges();

	int32_t GetLiveNodeCount() const;
	int32_t GetLiveRenderObjectCount() const;

	// In milliseconds
	struct Timings
	{
		float commit = 0.0f;
		float layout = 0.0f;
		float publish = 0.0f;
		float dispatch = 0.0f;
	};

	Tr2UiContainerNodePtr m_root;
	ITr2UiRendererPtr m_renderer;
	BlueScriptCallback m_sizeChangeCallback;
	std::vector<Tr2UiNodePtr> m_sizeChanged; // waiting for the callback

	float m_width;
	float m_height;
	float m_dpiScale;

	bool m_isUnsettled; // the last update was stopped
	int32_t m_passCount;
	Timings m_timings; // since the last update
	Timings m_frameTimings; // up to the last update
	float m_renderTime;
};

TYPEDEF_BLUECLASS( Tr2UiScene );

#endif // Tr2UiScene_h
