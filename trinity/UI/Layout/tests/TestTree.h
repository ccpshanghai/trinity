// Copyright © 2026 CCP ehf.

#pragma once

#ifndef TestTree_h
#define TestTree_h

#include <memory>
#include <ostream>
#include <string>
#include <vector>

#include "Tr2UiLayout.h"

// A made-up font whose every number is easy to work out: a character is half as wide as the font
// size, a Chinese one as wide as it, and a line is 1.25 times as high.
class FakeTextMeasurer : public ITr2UiTextMeasurer
{
public:
	void GetFontMetrics( const Tr2UiTextContent& content, float scale, Tr2UiFontMetrics& result ) override;
	void GetAdvances( const Tr2UiTextContent& content, float scale, float* advances ) override;

	int measuredTexts = 0;
};

Tr2UiTextRef MakeText( const std::u32string& text, float fontSize = 20.0f );

struct TestNode
{
	std::string name;
	Tr2UiLayoutComponent layout;
	Tr2UiArrangeProps arrange;
	Tr2UiLayoutResult rect;
	Tr2UiTextLayout text;
	TestNode* parent = nullptr;
	std::vector<std::unique_ptr<TestNode>> children;
};

// The smallest tree that can drive the layout functions, following the steps in Tr2UiLayout.h.
class TestTree
{
public:
	// The root is a container of the size of the screen, in pixels.
	TestTree( float width, float height, float scale = 1.0f );

	TestNode* GetRoot()
	{
		return m_root.get();
	}

	TestNode* Add( TestNode* parent, const std::string& name, Tr2UiLayoutKind kind, const Tr2UiLayoutProps& props );
	void Remove( TestNode* node );
	void Set( TestNode* node, const Tr2UiLayoutProps& props );
	void SetArrange( TestNode* node, const Tr2UiArrangeProps& arrange );
	void SetScreen( float width, float height, float scale );

	// Lays out what has changed.
	void Update();

	// What the last Update did, by name and in order.
	std::vector<std::string> laidOut; // the controls whose inside was laid out
	std::vector<std::string> placed; // the controls whose rectangle changed
	int measuredTexts = 0;

private:
	std::vector<Tr2UiArrangeItem> GetItems( const TestNode& node ) const;
	void UpdateAxes( TestNode& node );
	void Invalidate( TestNode* node );
	void InvalidateAll( TestNode& node );
	void MeasureWidth( TestNode& node );
	void MeasureHeight( TestNode& node, float width );
	void MeasureText( TestNode& node, float width );
	std::vector<Tr2UiArrangeItem> ArrangeWidths( TestNode& node, float width );
	void LayOut( TestNode& node );

	std::unique_ptr<TestNode> m_root;
	std::vector<TestNode*> m_changed;
	float m_scale;
	FakeTextMeasurer m_measurer;
};

inline std::ostream& operator<<( std::ostream& stream, const Tr2UiLayoutResult& rect )
{
	return stream << "{ " << rect.x << ", " << rect.y << ", " << rect.width << ", " << rect.height << " }";
}

inline Tr2UiLayoutResult Rect( float x, float y, float width, float height )
{
	Tr2UiLayoutResult rect;
	rect.x = x;
	rect.y = y;
	rect.width = width;
	rect.height = height;
	return rect;
}

inline Tr2UiLayoutProps Props( Tr2UiAlign align, float left = 0.0f, float top = 0.0f, float width = 0.0f, float height = 0.0f )
{
	Tr2UiLayoutProps props;
	props.align = align;
	props.left = left;
	props.top = top;
	props.width = width;
	props.height = height;
	return props;
}

inline Tr2UiLayoutProps Pad( Tr2UiLayoutProps props, float left, float top, float right, float bottom )
{
	props.padding.left = left;
	props.padding.top = top;
	props.padding.right = right;
	props.padding.bottom = bottom;
	return props;
}

inline Tr2UiLayoutProps WithText( Tr2UiLayoutProps props, const std::u32string& text, float fontSize = 20.0f )
{
	props.text = MakeText( text, fontSize );
	return props;
}

#endif // TestTree_h
