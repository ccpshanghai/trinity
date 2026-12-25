// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2UiScene.h"

#include <chrono>

namespace
{

const int32_t MAX_PASSES = 10;

// Adds the time it lives to a counter.
class StageTimer
{
public:
	explicit StageTimer( float& milliseconds ) :
		m_milliseconds( milliseconds ),
		m_start( std::chrono::steady_clock::now() )
	{
	}
	~StageTimer()
	{
		m_milliseconds += std::chrono::duration<float, std::milli>( std::chrono::steady_clock::now() - m_start ).count();
	}

private:
	float& m_milliseconds;
	const std::chrono::steady_clock::time_point m_start;
};

}

Tr2UiScene::Tr2UiScene( IRoot* lockobj ) :
	m_renderer( Tr2UiCreateRenderer() ),
	m_width( 0.0f ),
	m_height( 0.0f ),
	m_dpiScale( 1.0f ),
	m_isUnsettled( false ),
	m_passCount( 0 ),
	m_renderTime( 0.0f )
{
	m_root.CreateInstance();
	m_root->SetScene( this );
	m_renderer->SetRoot( m_root->GetRenderObject( *m_renderer ) );
}

Tr2UiScene::~Tr2UiScene()
{
	m_root->SetScene( nullptr );
}

void Tr2UiScene::SetViewport( float width, float height, float dpiScale )
{
	if( width != m_width || height != m_height || dpiScale != m_dpiScale )
	{
		m_width = width;
		m_height = height;
		m_dpiScale = dpiScale;
		m_renderer->SetViewport( width, height, dpiScale );
	}
}

float Tr2UiScene::GetDpiScale() const
{
	return m_dpiScale;
}

bool Tr2UiScene::NeedsUpdate() const
{
	return m_root->IsDirty() || m_renderer->NeedsLayout() || !m_sizeChanged.empty();
}

void Tr2UiScene::Update( Be::Time realTime, Be::Time simTime )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );

	int32_t pass = 0;
	for( ; pass < MAX_PASSES && NeedsUpdate(); ++pass )
	{
		LayOutNow( nullptr );
		DispatchSizeChanges();
	}

	const bool isUnsettled = NeedsUpdate();
	if( isUnsettled && !m_isUnsettled )
	{
		// Once, not in every frame that it goes on.
		CCP_LOGERR( "%s: still changing after %d layout passes, the rest waits for the next frame. Something changes the layout every time it is told of a new size.", __FUNCTION__, MAX_PASSES );
	}
	m_isUnsettled = isUnsettled;
	m_passCount = pass;
	m_frameTimings = m_timings;
	m_timings = Timings();
}

void Tr2UiScene::LayOutNow( Tr2UiNode* node )
{
	Commit();
	bool hasChanges;
	{
		StageTimer timer( m_timings.layout );
		hasChanges = m_renderer->Layout( node ? node->GetRenderObject( *m_renderer ) : nullptr );
	}
	if( hasChanges )
	{
		Publish();
	}
}

void Tr2UiScene::Commit()
{
	StageTimer timer( m_timings.commit );
	if( m_root->IsDirty() )
	{
		m_root->Commit( *m_renderer );
	}
}

void Tr2UiScene::Publish()
{
	StageTimer timer( m_timings.publish );
	for( const Tr2UiPlacement& change : m_renderer->GetLayoutChanges() )
	{
		if( change.node->SetResult( change.rect ) )
		{
			m_sizeChanged.push_back( change.node );
		}
	}
}

void Tr2UiScene::DispatchSizeChanges()
{
	// Laying out inside a callback has its own timers
	const float nestedBefore = m_timings.commit + m_timings.layout + m_timings.publish;
	{
		StageTimer timer( m_timings.dispatch );

		// The callbacks can lay out again, which adds to the list
		std::vector<Tr2UiNodePtr> changed;
		changed.swap( m_sizeChanged );
		BlueScriptCallback callback = m_sizeChangeCallback;
		for( const Tr2UiNodePtr& node : changed )
		{
			node->ClearSizeChange();
			// Not if it was removed in the meantime
			if( callback && node->GetScene() == this )
			{
				const Tr2UiLayoutResult& result = node->GetResult();
				callback.CallVoid( node.p, result.width / m_dpiScale, result.height / m_dpiScale ).ReportException();
			}
		}
	}
	m_timings.dispatch -= m_timings.commit + m_timings.layout + m_timings.publish - nestedBefore;
}

void Tr2UiScene::Render( Tr2RenderContext& renderContext )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );

	m_renderTime = 0.0f;
	StageTimer timer( m_renderTime );
	m_renderer->Render( renderContext );
}

void Tr2UiScene::RenderDebugInfo( Tr2RenderContext& renderContext )
{
}

int32_t Tr2UiScene::GetLiveNodeCount() const
{
	return Tr2UiNode::GetLiveCount();
}

int32_t Tr2UiScene::GetLiveRenderObjectCount() const
{
	return m_renderer->GetLiveObjectCount();
}
