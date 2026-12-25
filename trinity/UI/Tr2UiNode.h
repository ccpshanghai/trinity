// Copyright © 2026 CCP ehf.

#pragma once

#ifndef Tr2UiNode_h
#define Tr2UiNode_h

#include "ITr2UiRenderer.h"

BLUE_DECLARE( Tr2UiNode );
BLUE_DECLARE_VECTOR( Tr2UiNode );

class Tr2UiScene;

// What has to be copied to the renderer.
enum Tr2UiDirtyBits : uint8_t
{
	TR2UI_DIRTY_STRUCTURE = 1, // the list of children
	TR2UI_DIRTY_LAYOUT = 2, // what the layout depends on
	TR2UI_DIRTY_PAINT = 4, // what only the drawing depends on
	TR2UI_DIRTY_RECT = 8, // the display rectangle, written by code
	TR2UI_DIRTY_BELOW = 16, // something in a node below this one

	TR2UI_DIRTY_SELF = TR2UI_DIRTY_STRUCTURE | TR2UI_DIRTY_LAYOUT | TR2UI_DIRTY_PAINT,
};

// The base class of what a user interface is made of. A node keeps what code sets on it, and next to
// it where the layout put it. Setting something only marks the node; Tr2UiScene does the rest.
//
// A parent keeps its children alive, and children do not keep their parent alive. Nothing else in the
// engine keeps a node, so it goes away with the last reference from Python. Blue objects are not part
// of Python's garbage collection: Python objects may refer to nodes in any way, but anything a node
// referred to in turn would be a cycle that is never collected.
BLUE_CLASS( Tr2UiNode ) :
	public INotify
{
public:
	EXPOSE_TO_BLUE();

	Tr2UiNode( IRoot* lockobj = nullptr );
	~Tr2UiNode();

	int32_t GetAlign() const;
	void SetAlign( int32_t align );

	// Lays out what this node's size depends on, if that has changed, and returns the size in UI units.
	std::pair<float, float> GetAbsoluteSize();

	//////////////////////////////////////////////////////////////////////////
	// INotify
	bool OnModified( Be::Var* value ) override;

	// For the scene and the parent
	bool IsDirty() const;
	virtual void Commit( ITr2UiRenderer& renderer );
	ITr2UiRenderObject* GetRenderObject( ITr2UiRenderer& renderer );

	// Takes the layout's result. Returns whether the node now has to be told of a new size: not if
	// it is waiting for that already.
	bool SetResult( const Tr2UiLayoutResult& result );
	const Tr2UiLayoutResult& GetResult() const;
	void ClearSizeChange();

	Tr2UiNode* GetParent() const;
	void SetParent( Tr2UiNode* parent );

	// The scene that the topmost node belongs to, if any
	Tr2UiScene* GetScene() const;
	void SetScene( Tr2UiScene* scene );

	static int32_t GetLiveCount();

protected:
	virtual Tr2UiRenderObjectType GetRenderObjectType() const = 0;
	virtual void CommitLayout( ITr2UiRenderObject& object );
	virtual void CommitPaint( ITr2UiRenderObject& object ) = 0;

	void MarkDirty( uint8_t bits );

	Tr2UiLayoutProps m_layout;
	uint8_t m_dirty; // Tr2UiDirtyBits

private:
	bool m_isSizeChanged;
	std::wstring m_name;
	Tr2UiLayoutResult m_result;
	Tr2UiNode* m_parent; // not counted
	Tr2UiScene* m_scene; // not counted; only set in a root
	ITr2UiRenderObjectPtr m_renderObject;
};

#endif // Tr2UiNode_h
