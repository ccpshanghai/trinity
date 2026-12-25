// Copyright © 2026 CCP ehf.

#pragma once

#ifndef ITr2UiRenderer_h
#define ITr2UiRenderer_h

#include "Layout/Tr2UiLayout.h"

// What the UI tree knows about drawing. The nodes and Tr2UiScene are used by the thread that runs
// Python; what is behind these interfaces is a second copy of the tree, which is laid out and drawn.
// The scene copies what changed into it and copies the places that the layout worked out back, so
// nothing behind the interface ever looks at a node.

class Tr2RenderContext;
class Tr2UiNode;

enum class Tr2UiRenderObjectType : uint8_t
{
	Container,
	Transform,
	Sprite,
	Frame,
	Text,
};

// The two defaults. All values are the ones of Tr2SpriteObjectBlendMode and Tr2SpriteObjectEffect.
constexpr int32_t TR2UI_BLEND_MODE_BLEND = 1;
constexpr int32_t TR2UI_SPRITE_EFFECT_COPY = 32;

struct Tr2UiPaintProps
{
	Color color = Color( 1.0f, 1.0f, 1.0f, 1.0f );
	int32_t blendMode = TR2UI_BLEND_MODE_BLEND;
	int32_t spriteEffect = TR2UI_SPRITE_EFFECT_COPY; // text has an effect of its own
};

struct Tr2UiTransformProps
{
	// The centers are shares of the size, (0.5, 0.5) is the middle.
	Vector2 scale = Vector2( 1.0f, 1.0f );
	Vector2 scalingCenter = Vector2( 0.0f, 0.0f );
	Vector2 rotationCenter = Vector2( 0.5f, 0.5f );
	float rotation = 0.0f; // in radians, counterclockwise
};

// A texture cut into nine pieces. The corners keep their size, in pixels.
struct Tr2UiFrameProps
{
	int32_t cornerSize = 0;
	float cornerScale = 1.0f;
	int32_t offset = 0; // makes the frame that much smaller on every side
	bool fillCenter = true;
};

// Where the layout put a node, in pixels and relative to its parent.
struct Tr2UiPlacement
{
	Tr2UiNode* node;
	Tr2UiLayoutResult rect;
};

BLUE_DECLARE_INTERFACE( ITr2UiRenderer );

// What draws one node. The node has the only reference to it. When the node goes away, what it drew
// stays until the parent's children are set the next time.
BLUE_INTERFACE( ITr2UiRenderObject ) :
	public IRoot
{
	virtual ITr2UiRenderer* GetRenderer() const = 0;

	virtual void SetLayout( Tr2UiLayoutKind kind, const Tr2UiLayoutProps& props ) = 0;
	virtual void SetPaint( const Tr2UiPaintProps& props ) = 0;

	// Puts the object somewhere, past the layout. Lasts until the layout places it the next time.
	virtual void SetRect( const Tr2UiLayoutResult& rect ) = 0;

	// Containers and transforms. The first child is drawn on top.
	virtual void SetChildren( ITr2UiRenderObject* const* children, size_t count ) = 0;
	virtual void SetArrange( const Tr2UiArrangeProps& arrange ) = 0;
	virtual void SetContainer( float opacity, bool clipChildren ) = 0;

	virtual void SetTransform( const Tr2UiTransformProps& props ) = 0;

	// Sprites and frames
	virtual void SetTexture( const std::string& path ) = 0;

	virtual void SetFrame( const Tr2UiFrameProps& props ) = 0;
};

BLUE_INTERFACE( ITr2UiRenderer ) :
	public IRoot
{
	virtual ITr2UiRenderObjectPtr CreateRenderObject( Tr2UiRenderObjectType type, Tr2UiNode * node ) = 0;

	// The root is always as big as the viewport.
	virtual void SetRoot( ITr2UiRenderObject * root ) = 0;
	virtual void SetViewport( float width, float height, float dpiScale ) = 0;

	// Lays out what has changed, or only the part of it that decides about the given object. Returns
	// whether anything has a new place or size; GetLayoutChanges says what, until the next Layout.
	virtual bool Layout( ITr2UiRenderObject * scope ) = 0;
	virtual const std::vector<Tr2UiPlacement>& GetLayoutChanges() const = 0;
	virtual bool NeedsLayout() const = 0;

	virtual void Render( Tr2RenderContext & renderContext ) = 0;

	// How many objects there are, in all renderers, with the ones whose nodes are gone.
	virtual int32_t GetLiveObjectCount() const = 0;
};

// Defined by the renderer that this build uses, so that the UI tree does not have to name it.
ITr2UiRendererPtr Tr2UiCreateRenderer();

#endif // ITr2UiRenderer_h
