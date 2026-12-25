// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2UiNode.h"
#include "Tr2UiScene.h"

namespace
{

int32_t s_liveCount = 0;

template <typename T>
bool IsPartOf( Be::Var* value, const T& props )
{
	const uintptr_t address = reinterpret_cast<uintptr_t>( value );
	const uintptr_t begin = reinterpret_cast<uintptr_t>( &props );
	return address >= begin && address < begin + sizeof( T );
}

}

Tr2UiNode::Tr2UiNode( IRoot* lockobj ) :
	m_dirty( TR2UI_DIRTY_SELF ),
	m_isSizeChanged( false ),
	m_parent( nullptr ),
	m_scene( nullptr )
{
	++s_liveCount;
}

Tr2UiNode::~Tr2UiNode()
{
	--s_liveCount;
}

int32_t Tr2UiNode::GetLiveCount()
{
	return s_liveCount;
}

int32_t Tr2UiNode::GetAlign() const
{
	return static_cast<int32_t>( m_layout.align );
}

void Tr2UiNode::SetAlign( int32_t align )
{
	m_layout.align = static_cast<Tr2UiAlign>( align );
	MarkDirty( TR2UI_DIRTY_LAYOUT );
}

std::pair<float, float> Tr2UiNode::GetAbsoluteSize()
{
	float scale = 1.0f;
	if( Tr2UiScene* scene = GetScene() )
	{
		scene->LayOutNow( this );
		scale = scene->GetDpiScale();
	}
	return std::make_pair( m_result.width / scale, m_result.height / scale );
}

bool Tr2UiNode::OnModified( Be::Var* value )
{
	// Whatever a derived class adds is for the drawing, or has a setter that says otherwise.
	if( IsPartOf( value, m_layout ) )
	{
		MarkDirty( TR2UI_DIRTY_LAYOUT );
	}
	else if( IsPartOf( value, m_result ) )
	{
		// Everything sits on whole pixels, like what the layout places: between two pixels, text blurs.
		m_result.x = Tr2UiToPixels( m_result.x, 1.0f );
		m_result.y = Tr2UiToPixels( m_result.y, 1.0f );
		m_result.width = Tr2UiToPixels( m_result.width, 1.0f );
		m_result.height = Tr2UiToPixels( m_result.height, 1.0f );
		MarkDirty( TR2UI_DIRTY_RECT );
	}
	else
	{
		MarkDirty( TR2UI_DIRTY_PAINT );
	}
	return true;
}

bool Tr2UiNode::IsDirty() const
{
	return m_dirty != 0;
}

void Tr2UiNode::MarkDirty( uint8_t bits )
{
	m_dirty |= bits;
	for( Tr2UiNode* node = m_parent; node && !( node->m_dirty & TR2UI_DIRTY_BELOW ); node = node->m_parent )
	{
		node->m_dirty |= TR2UI_DIRTY_BELOW;
	}
}

void Tr2UiNode::Commit( ITr2UiRenderer& renderer )
{
	ITr2UiRenderObject& object = *GetRenderObject( renderer );
	if( m_dirty & TR2UI_DIRTY_LAYOUT )
	{
		CommitLayout( object );
	}
	if( m_dirty & TR2UI_DIRTY_PAINT )
	{
		CommitPaint( object );
	}
	if( m_dirty & TR2UI_DIRTY_RECT )
	{
		object.SetRect( m_result );
	}
	m_dirty = 0;
}

void Tr2UiNode::CommitLayout( ITr2UiRenderObject& object )
{
	object.SetLayout( Tr2UiLayoutKind::Push, m_layout );
}

ITr2UiRenderObject* Tr2UiNode::GetRenderObject( ITr2UiRenderer& renderer )
{
	if( !m_renderObject || m_renderObject->GetRenderer() != &renderer )
	{
		m_renderObject.Unlock();
		m_renderObject = renderer.CreateRenderObject( GetRenderObjectType(), this );
		m_dirty |= TR2UI_DIRTY_SELF;
	}
	return m_renderObject;
}

bool Tr2UiNode::SetResult( const Tr2UiLayoutResult& result )
{
	const bool isNewSize = result.width != m_result.width || result.height != m_result.height;
	const bool wasSizeChanged = m_isSizeChanged;
	m_result = result;
	m_isSizeChanged = isNewSize || wasSizeChanged;
	return isNewSize && !wasSizeChanged;
}

const Tr2UiLayoutResult& Tr2UiNode::GetResult() const
{
	return m_result;
}

void Tr2UiNode::ClearSizeChange()
{
	m_isSizeChanged = false;
}

Tr2UiNode* Tr2UiNode::GetParent() const
{
	return m_parent;
}

void Tr2UiNode::SetParent( Tr2UiNode* parent )
{
	m_parent = parent;
}

Tr2UiScene* Tr2UiNode::GetScene() const
{
	const Tr2UiNode* node = this;
	while( node->m_parent )
	{
		node = node->m_parent;
	}
	return node->m_scene;
}

void Tr2UiNode::SetScene( Tr2UiScene* scene )
{
	m_scene = scene;
}
