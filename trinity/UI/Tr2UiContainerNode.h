// Copyright © 2026 CCP ehf.

#pragma once

#ifndef Tr2UiContainerNode_h
#define Tr2UiContainerNode_h

#include "Tr2UiNode.h"

// Places its children by their alignment. The first child is drawn on top. A node is in one place at
// a time: adding it to a list takes it out of where it was.
BLUE_CLASS( Tr2UiContainerNode ) :
	public Tr2UiNode,
	public IListNotify
{
public:
	EXPOSE_TO_BLUE();

	Tr2UiContainerNode( IRoot* lockobj = nullptr );
	~Tr2UiContainerNode();

	void Commit( ITr2UiRenderer& renderer ) override;

	//////////////////////////////////////////////////////////////////////////
	// IListNotify
	void OnListModified( long event, ssize_t key, ssize_t key2, IRoot* value, const IList* theList ) override;

protected:
	Tr2UiRenderObjectType GetRenderObjectType() const override;
	void CommitPaint( ITr2UiRenderObject& object ) override;

private:
	void OnChildInserted( Tr2UiNode& child, ssize_t key );
	void RemoveChild( Tr2UiNode& child, ssize_t exceptKey );

	PTr2UiNodeVector m_children;
	float m_opacity;
	bool m_clipChildren;
};

TYPEDEF_BLUECLASS( Tr2UiContainerNode );

// Takes its size from its children.
BLUE_CLASS( Tr2UiContainerAutoSizeNode ) :
	public Tr2UiContainerNode
{
public:
	EXPOSE_TO_BLUE();

	Tr2UiContainerAutoSizeNode( IRoot* lockobj = nullptr );

	int32_t GetAlignMode() const;
	void SetAlignMode( int32_t alignMode );

protected:
	void CommitLayout( ITr2UiRenderObject& object ) override;

private:
	Tr2UiArrangeProps m_arrange;
};

TYPEDEF_BLUECLASS( Tr2UiContainerAutoSizeNode );

// Scales and rotates its children when they are drawn. The layout does not see that.
BLUE_CLASS( Tr2UiTransformNode ) :
	public Tr2UiContainerNode
{
public:
	EXPOSE_TO_BLUE();

	Tr2UiTransformNode( IRoot* lockobj = nullptr );

protected:
	Tr2UiRenderObjectType GetRenderObjectType() const override;
	void CommitPaint( ITr2UiRenderObject& object ) override;

private:
	Tr2UiTransformProps m_transform;
};

TYPEDEF_BLUECLASS( Tr2UiTransformNode );

#endif // Tr2UiContainerNode_h
