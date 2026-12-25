// Copyright © 2026 CCP ehf.

#include "TestTree.h"

#include <algorithm>
#include <limits>

void FakeTextMeasurer::GetFontMetrics( const Tr2UiTextContent& content, float scale, Tr2UiFontMetrics& result )
{
	result.ascent = content.fontSize * scale;
	result.lineHeight = content.fontSize * scale * 1.25f;
}

void FakeTextMeasurer::GetAdvances( const Tr2UiTextContent& content, float scale, float* advances )
{
	++measuredTexts;
	for( char32_t c : content.text )
	{
		*advances++ = content.fontSize * scale * ( c >= 0x2E80 ? 1.0f : 0.5f );
	}
}

Tr2UiTextRef MakeText( const std::u32string& text, float fontSize )
{
	Tr2UiTextContent content;
	content.text = text;
	content.fontSize = fontSize;
	return Tr2UiTextRef( content );
}

TestTree::TestTree( float width, float height, float scale ) :
	m_root( new TestNode ),
	m_scale( scale )
{
	m_root->name = "root";
	Tr2UiSetLayout( m_root->layout, Tr2UiLayoutKind::Push, Tr2UiLayoutProps() );
	SetScreen( width, height, scale );
}

TestNode* TestTree::Add( TestNode* parent, const std::string& name, Tr2UiLayoutKind kind, const Tr2UiLayoutProps& props )
{
	parent->children.emplace_back( new TestNode );
	TestNode* node = parent->children.back().get();
	node->name = name;
	node->parent = parent;
	Tr2UiSetLayout( node->layout, kind, props );
	UpdateAxes( *node );
	Invalidate( parent );
	return node;
}

void TestTree::Remove( TestNode* node )
{
	TestNode* parent = node->parent;
	// Only for nodes without changes in them that were not laid out yet.
	m_changed.erase( std::remove( m_changed.begin(), m_changed.end(), node ), m_changed.end() );
	auto& children = parent->children;
	children.erase( std::find_if( children.begin(), children.end(), [node]( const auto& child ) { return child.get() == node; } ) );
	Invalidate( parent );
}

void TestTree::Set( TestNode* node, const Tr2UiLayoutProps& props )
{
	const uint8_t change = Tr2UiSetLayout( node->layout, node->layout.kind, props );
	UpdateAxes( *node );
	if( change & TR2UI_CHANGE_CONTENT )
	{
		Invalidate( node );
	}
	if( ( change & TR2UI_CHANGE_BOX ) && node->parent )
	{
		Invalidate( node->parent );
	}
}

void TestTree::SetArrange( TestNode* node, const Tr2UiArrangeProps& arrange )
{
	node->arrange = arrange;
	Invalidate( node );
}

void TestTree::SetScreen( float width, float height, float scale )
{
	m_root->rect = Rect( 0.0f, 0.0f, width, height );
	if( m_scale != scale )
	{
		m_scale = scale;
		InvalidateAll( *m_root );
	}
	Invalidate( m_root.get() );
}

void TestTree::Update()
{
	laidOut.clear();
	placed.clear();
	m_measurer.measuredTexts = 0;

	const auto depth = []( const TestNode* node ) {
		int result = 0;
		for( ; node->parent; node = node->parent )
		{
			++result;
		}
		return result;
	};
	std::vector<TestNode*> changed;
	changed.swap( m_changed );
	std::stable_sort( changed.begin(), changed.end(), [&]( const TestNode* a, const TestNode* b ) { return depth( a ) < depth( b ); } );
	for( TestNode* node : changed )
	{
		if( node->layout.dirty )
		{
			LayOut( *node );
		}
	}
	measuredTexts = m_measurer.measuredTexts;
}

std::vector<Tr2UiArrangeItem> TestTree::GetItems( const TestNode& node ) const
{
	std::vector<Tr2UiArrangeItem> items;
	for( const auto& child : node.children )
	{
		items.push_back( { &child->layout, child->rect } );
	}
	return items;
}

void TestTree::UpdateAxes( TestNode& node )
{
	Tr2UiUpdateContentAxes( node.layout, node.arrange, node.children.empty() ? nullptr : &node.children.front()->layout );
}

void TestTree::Invalidate( TestNode* node )
{
	while( Tr2UiInvalidate( node->layout, node->arrange, node->children.empty() ? nullptr : &node->children.front()->layout ) && node->parent )
	{
		node = node->parent;
	}
	m_changed.push_back( node );
}

void TestTree::InvalidateAll( TestNode& node )
{
	Invalidate( &node );
	for( const auto& child : node.children )
	{
		InvalidateAll( *child );
	}
}

void TestTree::MeasureText( TestNode& node, float width )
{
	Tr2UiLayoutText( *node.layout.props.text, m_scale, width, m_measurer, node.text );
	node.layout.desiredHeight = node.text.height;
	node.layout.measuredForWidth = width;
}

void TestTree::MeasureWidth( TestNode& node )
{
	if( !Tr2UiNeedsWidth( node.layout ) )
	{
		return;
	}
	if( node.layout.kind == Tr2UiLayoutKind::Text )
	{
		Tr2UiTextLayout natural;
		Tr2UiLayoutText( *node.layout.props.text, m_scale, std::numeric_limits<float>::infinity(), m_measurer, natural );
		node.layout.desiredWidth = natural.width;
		return;
	}
	for( const auto& child : node.children )
	{
		MeasureWidth( *child );
	}
	const std::vector<Tr2UiArrangeItem> items = GetItems( node );
	node.layout.desiredWidth = Tr2UiMeasureContentWidth( node.arrange, m_scale, items.data(), items.size() );
}

void TestTree::MeasureHeight( TestNode& node, float width )
{
	if( !Tr2UiNeedsHeight( node.layout, width ) )
	{
		return;
	}
	if( node.layout.kind == Tr2UiLayoutKind::Text )
	{
		MeasureText( node, width );
		return;
	}
	const std::vector<Tr2UiArrangeItem> items = ArrangeWidths( node, width );
	node.layout.desiredHeight = Tr2UiMeasureContentHeight( node.arrange, m_scale, items.data(), items.size() );
	node.layout.measuredForWidth = width;
}

// Everything that has to happen before the heights of the children can be used.
std::vector<Tr2UiArrangeItem> TestTree::ArrangeWidths( TestNode& node, float width )
{
	for( const auto& child : node.children )
	{
		MeasureWidth( *child );
	}
	std::vector<Tr2UiArrangeItem> items = GetItems( node );
	Tr2UiArrangeWidths( width, m_scale, items.data(), items.size() );
	for( size_t i = 0; i < items.size(); ++i )
	{
		MeasureHeight( *node.children[i], items[i].rect.width );
	}
	return items;
}

void TestTree::LayOut( TestNode& node )
{
	laidOut.push_back( node.name );
	node.layout.dirty = false;
	if( node.layout.kind == Tr2UiLayoutKind::Text )
	{
		if( node.layout.measuredForWidth != node.rect.width )
		{
			MeasureText( node, node.rect.width );
		}
		return;
	}

	std::vector<Tr2UiArrangeItem> items = ArrangeWidths( node, node.rect.width );
	Tr2UiArrangeHeights( node.rect.width, node.rect.height, m_scale, items.data(), items.size() );
	for( size_t i = 0; i < items.size(); ++i )
	{
		TestNode& child = *node.children[i];
		if( child.layout.kind == Tr2UiLayoutKind::None || !child.layout.props.display )
		{
			continue;
		}
		const Tr2UiLayoutResult before = child.rect;
		child.rect = items[i].rect;
		if( child.rect != before )
		{
			placed.push_back( child.name );
		}
		if( Tr2UiNeedsLayout( child.layout, before, child.rect ) )
		{
			LayOut( child );
		}
	}
}
