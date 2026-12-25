// Copyright © 2026 CCP ehf.

#pragma once

#ifndef Tr2UiVisibleNode_h
#define Tr2UiVisibleNode_h

#include "Tr2UiNode.h"

// The base class of the nodes that draw something themselves.
BLUE_CLASS( Tr2UiVisibleNode ) :
	public Tr2UiNode
{
public:
	EXPOSE_TO_BLUE();

	Tr2UiVisibleNode( IRoot* lockobj = nullptr );

protected:
	void CommitPaint( ITr2UiRenderObject& object ) override;

	Tr2UiPaintProps m_paint;
};

BLUE_CLASS( Tr2UiTexturedNode ) :
	public Tr2UiVisibleNode
{
public:
	EXPOSE_TO_BLUE();

	Tr2UiTexturedNode( IRoot* lockobj = nullptr );

protected:
	void CommitPaint( ITr2UiRenderObject& object ) override;

private:
	std::string m_texturePath;
};

// A rectangle with a texture or a colour.
BLUE_CLASS( Tr2UiSpriteNode ) :
	public Tr2UiTexturedNode
{
public:
	EXPOSE_TO_BLUE();

	Tr2UiSpriteNode( IRoot* lockobj = nullptr );

protected:
	Tr2UiRenderObjectType GetRenderObjectType() const override;
};

TYPEDEF_BLUECLASS( Tr2UiSpriteNode );

BLUE_CLASS( Tr2UiFrameNode ) :
	public Tr2UiTexturedNode
{
public:
	EXPOSE_TO_BLUE();

	Tr2UiFrameNode( IRoot* lockobj = nullptr );

protected:
	Tr2UiRenderObjectType GetRenderObjectType() const override;
	void CommitPaint( ITr2UiRenderObject& object ) override;

private:
	Tr2UiFrameProps m_frame;
};

TYPEDEF_BLUECLASS( Tr2UiFrameNode );

// Text in one font and one colour. A width or height of 0 means as big as the text; with a width,
// the text breaks into lines.
BLUE_CLASS( Tr2UiLabelNode ) :
	public Tr2UiVisibleNode
{
public:
	EXPOSE_TO_BLUE();

	Tr2UiLabelNode( IRoot* lockobj = nullptr );

	std::wstring GetText() const;
	void SetText( const std::wstring& text );

	std::string GetFontPath() const;
	void SetFontPath( const std::string& path );

	float GetFontSize() const;
	void SetFontSize( float size );

	float GetLineSpacing() const;
	void SetLineSpacing( float spacing );

	int32_t GetMaxLines() const;
	void SetMaxLines( int32_t count );

	int32_t GetWrapMode() const;
	void SetWrapMode( int32_t mode );

protected:
	Tr2UiRenderObjectType GetRenderObjectType() const override;
	void CommitLayout( ITr2UiRenderObject& object ) override;

private:
	template <typename T>
	void SetContent( T Tr2UiTextContent::*member, const T& value );
};

TYPEDEF_BLUECLASS( Tr2UiLabelNode );

#endif // Tr2UiVisibleNode_h
