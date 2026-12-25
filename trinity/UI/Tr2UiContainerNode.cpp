// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2UiContainerNode.h"

Tr2UiContainerNode::Tr2UiContainerNode( IRoot* lockobj ) :
	Tr2UiNode( lockobj ),
	PARENTLOCK( m_children ),
	m_opacity( 1.0f ),
	m_clipChildren( false )
{
	m_children.SetNotify( this );
}

Tr2UiContainerNode::~Tr2UiContainerNode()
{
	for( Tr2UiNode* child : m_children )
	{
		child->SetParent( nullptr );
	}
}

void Tr2UiContainerNode::OnListModified( long event, ssize_t key, ssize_t key2, IRoot* value, const IList* theList )
{
	switch( event )
	{
	case BELIST_INSERTED:
		if( Tr2UiNodePtr child = BlueCastPtr( value ) )
		{
			// Appending passes the size of the list instead of the key.
			OnChildInserted( *child, std::min( key, m_children.GetSize() - 1 ) );
		}
		break;
	case BELIST_REMOVED:
		if( Tr2UiNodePtr child = BlueCastPtr( value ) )
		{
			child->SetParent( nullptr );
		}
		break;
	case BELIST_UNLOADSTART:
		for( Tr2UiNode* child : m_children )
		{
			child->SetParent( nullptr );
		}
		break;
	default:
		break;
	}
	MarkDirty( TR2UI_DIRTY_STRUCTURE );
}

void Tr2UiContainerNode::OnChildInserted( Tr2UiNode& child, ssize_t key )
{
	Tr2UiNode* const oldParent = child.GetParent();
	for( Tr2UiNode* node = this; node; node = node->GetParent() )
	{
		if( node == &child )
		{
			CCP_LOGERR( "%s: a node cannot be inside itself, it is not added", __FUNCTION__ );
			m_children.Remove( key );
			child.SetParent( oldParent );
			return;
		}
	}
	if( oldParent )
	{
		static_cast<Tr2UiContainerNode*>( oldParent )->RemoveChild( child, oldParent == this ? key : -1 );
	}
	child.SetParent( this );
}

void Tr2UiContainerNode::RemoveChild( Tr2UiNode& child, ssize_t exceptKey )
{
	for( ssize_t i = 0; i < m_children.GetSize(); ++i )
	{
		if( m_children[i] == &child && i != exceptKey )
		{
			m_children.Remove( i );
			return;
		}
	}
}

void Tr2UiContainerNode::Commit( ITr2UiRenderer& renderer )
{
	ITr2UiRenderObject& object = *GetRenderObject( renderer );
	const uint8_t dirty = m_dirty;
	if( dirty & TR2UI_DIRTY_STRUCTURE )
	{
		std::vector<ITr2UiRenderObject*> children;
		children.reserve( m_children.size() );
		for( Tr2UiNode* child : m_children )
		{
			children.push_back( child->GetRenderObject( renderer ) );
		}
		object.SetChildren( children.data(), children.size() );
	}
	Tr2UiNode::Commit( renderer );

	if( dirty & ( TR2UI_DIRTY_STRUCTURE | TR2UI_DIRTY_BELOW ) )
	{
		for( Tr2UiNode* child : m_children )
		{
			if( child->IsDirty() )
			{
				child->Commit( renderer );
			}
		}
	}
}

Tr2UiRenderObjectType Tr2UiContainerNode::GetRenderObjectType() const
{
	return Tr2UiRenderObjectType::Container;
}

void Tr2UiContainerNode::CommitPaint( ITr2UiRenderObject& object )
{
	object.SetContainer( m_opacity, m_clipChildren );
}

Tr2UiContainerAutoSizeNode::Tr2UiContainerAutoSizeNode( IRoot* lockobj ) :
	Tr2UiContainerNode( lockobj )
{
}

int32_t Tr2UiContainerAutoSizeNode::GetAlignMode() const
{
	return m_arrange.alignMode;
}

void Tr2UiContainerAutoSizeNode::SetAlignMode( int32_t alignMode )
{
	m_arrange.alignMode = static_cast<int8_t>( alignMode );
	MarkDirty( TR2UI_DIRTY_LAYOUT );
}

void Tr2UiContainerAutoSizeNode::CommitLayout( ITr2UiRenderObject& object )
{
	object.SetArrange( m_arrange );
	object.SetLayout( Tr2UiLayoutKind::AutoSize, m_layout );
}

Tr2UiTransformNode::Tr2UiTransformNode( IRoot* lockobj ) :
	Tr2UiContainerNode( lockobj )
{
}

Tr2UiRenderObjectType Tr2UiTransformNode::GetRenderObjectType() const
{
	return Tr2UiRenderObjectType::Transform;
}

void Tr2UiTransformNode::CommitPaint( ITr2UiRenderObject& object )
{
	Tr2UiContainerNode::CommitPaint( object );
	object.SetTransform( m_transform );
}
