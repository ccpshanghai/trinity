// Copyright © 2026 CCP ehf.

#pragma once

#ifndef Tr2UiSprite2dRenderer_h
#define Tr2UiSprite2dRenderer_h

#include "UI/ITr2UiRenderer.h"
#include "Tr2Sprite2dContainer.h"
#include "Tr2Sprite2dScene.h"

BLUE_DECLARE( Tr2FontMeasurer );
class Tr2Sprite2dTextObject;

// Lays out and draws the UI tree with the Sprite2d classes. The tree of sprites is the only one
// here: every sprite has its own layout data, and this class walks them in the order that
// UI/Layout/Tr2UiLayout.h asks for.
BLUE_CLASS( Tr2UiSprite2dRenderer ) :
	public ITr2UiRenderer,
	private ITr2UiTextMeasurer
{
public:
	EXPOSE_TO_BLUE();

	Tr2UiSprite2dRenderer( IRoot* lockobj = nullptr );

	//////////////////////////////////////////////////////////////////////////
	// ITr2UiRenderer
	ITr2UiRenderObjectPtr CreateRenderObject( Tr2UiRenderObjectType type, Tr2UiNode* node ) override;
	void SetRoot( ITr2UiRenderObject* root ) override;
	void SetViewport( float width, float height, float dpiScale ) override;
	bool Layout( ITr2UiRenderObject* scope ) override;
	const std::vector<Tr2UiPlacement>& GetLayoutChanges() const override;
	bool NeedsLayout() const override;
	void Render( Tr2RenderContext& renderContext ) override;
	int32_t GetLiveObjectCount() const override;

	// The inside of the sprite has changed. Also invalidates the containers whose size depends on it.
	void Invalidate( Tr2SpriteObjectBase& sprite );
	// Everything in the sprite has to be laid out again. Its parent has to be invalidated as well.
	void InvalidateAll( Tr2SpriteObjectBase& sprite );
	// The size of the sprite was set from outside.
	void InvalidateInside( Tr2SpriteObjectBase& sprite );
	void UpdateContentAxes( Tr2SpriteObjectBase& sprite );

private:
	typedef std::vector<Tr2UiArrangeItem> Items;

	static const Tr2UiArrangeProps& GetArrange( Tr2SpriteObjectBase& sprite );
	static const Tr2UiLayoutComponent* GetFirstChild( Tr2SpriteObjectBase& sprite );

	//////////////////////////////////////////////////////////////////////////
	// ITr2UiTextMeasurer
	void GetFontMetrics( const Tr2UiTextContent& content, float scale, Tr2UiFontMetrics& result ) override;
	void GetAdvances( const Tr2UiTextContent& content, float scale, float* advances ) override;

	void MeasureWidth( Tr2SpriteObjectBase& sprite );
	void MeasureHeight( Tr2SpriteObjectBase& sprite, float width );
	Items ArrangeWidths( Tr2Sprite2dContainerBase& container, float width );
	void LayOut( Tr2SpriteObjectBase& sprite );
	void LayOutText( Tr2Sprite2dTextObject& text, float width );
	void Place( Tr2SpriteObjectBase& sprite, const Tr2UiLayoutResult& rect );

	Tr2Sprite2dScenePtr m_scene;
	Tr2FontMeasurerPtr m_measurer; // to measure with; every text also has one to draw with
	ITr2SpriteObjectPtr m_root;

	float m_width;
	float m_height;
	float m_scale;

	// Where to start laying out: the containers that Invalidate stopped at
	std::vector<ITr2SpriteObjectPtr> m_invalidated;
	std::vector<Tr2UiPlacement> m_changes;
};

TYPEDEF_BLUECLASS( Tr2UiSprite2dRenderer );

// Passes what is set on a node on to its sprite.
BLUE_CLASS( Tr2UiSprite2dObject ) :
	public ITr2UiRenderObject
{
public:
	EXPOSE_TO_BLUE();

	Tr2UiSprite2dObject( IRoot* lockobj = nullptr );
	~Tr2UiSprite2dObject();

	void Initialize( Tr2UiSprite2dRenderer& renderer, Tr2UiRenderObjectType type, Tr2UiNode* node );
	Tr2SpriteObjectBase& GetSprite() const;

	//////////////////////////////////////////////////////////////////////////
	// ITr2UiRenderObject
	ITr2UiRenderer* GetRenderer() const override;
	void SetLayout( Tr2UiLayoutKind kind, const Tr2UiLayoutProps& props ) override;
	void SetPaint( const Tr2UiPaintProps& props ) override;
	void SetRect( const Tr2UiLayoutResult& rect ) override;
	void SetChildren( ITr2UiRenderObject* const* children, size_t count ) override;
	void SetArrange( const Tr2UiArrangeProps& arrange ) override;
	void SetContainer( float opacity, bool clipChildren ) override;
	void SetTransform( const Tr2UiTransformProps& props ) override;
	void SetTexture( const std::string& path ) override;
	void SetFrame( const Tr2UiFrameProps& props ) override;

private:
	Tr2UiSprite2dRendererPtr m_renderer;
	Tr2UiRenderObjectType m_type;
	ITr2SpriteObjectPtr m_sprite;
};

TYPEDEF_BLUECLASS( Tr2UiSprite2dObject );

#endif // Tr2UiSprite2dRenderer_h
