// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2UiSprite2dRenderer.h"

#include "Font/Tr2FontMeasurer.h"
#include "Tr2Sprite2d.h"
#include "Tr2Sprite2dFrame.h"
#include "Tr2Sprite2dTextObject.h"
#include "Tr2Sprite2dTexture.h"
#include "Tr2Sprite2dTransform.h"

static_assert( TR2UI_BLEND_MODE_BLEND == TR2_SBM_BLEND, "The UI tree has the same numbers" );
static_assert( TR2UI_SPRITE_EFFECT_COPY == TR2_SFX_COPY, "The UI tree has the same numbers" );

namespace
{

// Only sprites that were made here are in the tree, and they all have this base class.
Tr2SpriteObjectBase& ToSprite( ITr2SpriteObject* object )
{
	return *static_cast<Tr2SpriteObjectBase*>( object );
}

Tr2SpriteObjectBase& ToSprite( ITr2UiRenderObject* object )
{
	return static_cast<Tr2UiSprite2dObject*>( object )->GetSprite();
}

// One wchar_t for every code point, so that they can be counted. Where wchar_t has 16 bits, the font
// code has no way to ask for the others; they become the box that stands for a missing glyph.
std::wstring ToGlyphs( const std::u32string& text, size_t begin, size_t end )
{
	std::wstring result;
	result.reserve( end - begin );
	for( size_t i = begin; i < end; ++i )
	{
		result.push_back( static_cast<wchar_t>( sizeof( wchar_t ) == 2 && text[i] > 0xFFFF ? 0x25A1 : text[i] ) );
	}
	return result;
}

void SetFont( Tr2FontMeasurer& measurer, const Tr2UiTextContent& content, float scale )
{
	measurer.Reset();
	measurer.SetLetterSpace( 0 );
	measurer.SetFont( content.font );
	measurer.SetFontSize( std::max( static_cast<int>( Tr2UiToPixels( content.fontSize, scale ) ), 1 ) );
}

}

ITr2UiRendererPtr Tr2UiCreateRenderer()
{
	Tr2UiSprite2dRendererPtr renderer;
	renderer.CreateInstance();
	return ITr2UiRendererPtr( renderer.p );
}

//////////////////////////////////////////////////////////////////////////
// Tr2UiSprite2dRenderer

Tr2UiSprite2dRenderer::Tr2UiSprite2dRenderer( IRoot* lockobj ) :
	m_width( 0.0f ),
	m_height( 0.0f ),
	m_scale( 1.0f )
{
	m_scene.CreateInstance( GetTr2Sprite2dSceneClsid() );
	m_measurer.CreateInstance( GetTr2FontMeasurerClsid() );
}

ITr2UiRenderObjectPtr Tr2UiSprite2dRenderer::CreateRenderObject( Tr2UiRenderObjectType type, Tr2UiNode* node )
{
	Tr2UiSprite2dObjectPtr object;
	object.CreateInstance();
	object->Initialize( *this, type, node );
	return ITr2UiRenderObjectPtr( object.p );
}

void Tr2UiSprite2dRenderer::SetRoot( ITr2UiRenderObject* root )
{
	m_root = &ToSprite( root );
	m_scene->m_children.Remove( -1 );
	m_scene->m_children.Append( m_root );
	InvalidateAll( ToSprite( m_root ) );
	m_invalidated.push_back( m_root );
}

void Tr2UiSprite2dRenderer::SetViewport( float width, float height, float dpiScale )
{
	Tr2SpriteObjectBase& root = ToSprite( m_root );
	if( dpiScale != m_scale )
	{
		InvalidateAll( root );
	}
	m_width = width;
	m_height = height;
	m_scale = dpiScale;
	m_scene->m_displayWidth = width;
	m_scene->m_displayHeight = height;
	m_invalidated.push_back( m_root );
}

void Tr2UiSprite2dRenderer::Render( Tr2RenderContext& renderContext )
{
	m_scene->Render( renderContext );
}

int32_t Tr2UiSprite2dRenderer::GetLiveObjectCount() const
{
	return Tr2SpriteObjectBase::s_uiObjectCount;
}

const std::vector<Tr2UiPlacement>& Tr2UiSprite2dRenderer::GetLayoutChanges() const
{
	return m_changes;
}

bool Tr2UiSprite2dRenderer::NeedsLayout() const
{
	return !m_invalidated.empty();
}

const Tr2UiArrangeProps& Tr2UiSprite2dRenderer::GetArrange( Tr2SpriteObjectBase& sprite )
{
	static const Tr2UiArrangeProps s_noChildren;
	Tr2Sprite2dContainerBase* container = sprite.AsContainer();
	return container ? container->m_arrange : s_noChildren;
}

const Tr2UiLayoutComponent* Tr2UiSprite2dRenderer::GetFirstChild( Tr2SpriteObjectBase& sprite )
{
	Tr2Sprite2dContainerBase* container = sprite.AsContainer();
	return container && !container->m_children.empty() ? &ToSprite( container->m_children[0] ).m_layout : nullptr;
}

void Tr2UiSprite2dRenderer::UpdateContentAxes( Tr2SpriteObjectBase& sprite )
{
	Tr2UiUpdateContentAxes( sprite.m_layout, GetArrange( sprite ), GetFirstChild( sprite ) );
}

void Tr2UiSprite2dRenderer::Invalidate( Tr2SpriteObjectBase& sprite )
{
	Tr2SpriteObjectBase* current = &sprite;
	bool wasDirty = current->m_layout.dirty;
	while( Tr2UiInvalidate( current->m_layout, GetArrange( *current ), GetFirstChild( *current ) ) && current->m_parent )
	{
		current = &ToSprite( current->m_parent );
		wasDirty = current->m_layout.dirty;
	}
	// If it was dirty, it is in the list, or something around it still has to be laid out for the
	// first time and will come to it.
	if( !wasDirty )
	{
		m_invalidated.push_back( current );
	}
}

void Tr2UiSprite2dRenderer::InvalidateAll( Tr2SpriteObjectBase& sprite )
{
	Invalidate( sprite );
	if( Tr2Sprite2dContainerBase* container = sprite.AsContainer() )
	{
		for( ITr2SpriteObject* child : container->m_children )
		{
			InvalidateAll( ToSprite( child ) );
		}
	}
}

void Tr2UiSprite2dRenderer::InvalidateInside( Tr2SpriteObjectBase& sprite )
{
	sprite.m_layout.dirty = true;
	m_invalidated.push_back( &sprite );
}

bool Tr2UiSprite2dRenderer::Layout( ITr2UiRenderObject* scope )
{
	m_changes.clear();
	if( m_invalidated.empty() )
	{
		return false;
	}

	Tr2UiLayoutResult viewport;
	viewport.width = m_width;
	viewport.height = m_height;
	Place( ToSprite( m_root ), viewport );

	// The ones nearest the root first, because laying them out can include the others. One that is no
	// longer in the tree is left out: coming back invalidates all of it.
	const auto isInside = []( const ITr2SpriteObject* sprite, const ITr2SpriteObject* container ) {
		while( sprite && sprite != container )
		{
			sprite = static_cast<const Tr2SpriteObjectBase*>( sprite )->m_parent;
		}
		return sprite != nullptr;
	};
	std::vector<ITr2SpriteObjectPtr> invalidated;
	invalidated.swap( m_invalidated );
	std::vector<std::pair<int, Tr2SpriteObjectBase*>> starts;
	for( const ITr2SpriteObjectPtr& entry : invalidated )
	{
		Tr2SpriteObjectBase& sprite = ToSprite( entry );
		if( !sprite.m_layout.dirty || !isInside( &sprite, m_root ) )
		{
			continue;
		}
		if( scope && !isInside( &ToSprite( scope ), &sprite ) )
		{
			m_invalidated.push_back( entry );
			continue;
		}
		int depth = 0;
		for( const ITr2SpriteObject* parent = sprite.m_parent; parent; parent = static_cast<const Tr2SpriteObjectBase*>( parent )->m_parent )
		{
			++depth;
		}
		starts.emplace_back( depth, &sprite );
	}
	std::stable_sort( starts.begin(), starts.end(), []( const auto& a, const auto& b ) { return a.first < b.first; } );
	for( const auto& start : starts )
	{
		if( start.second->m_layout.dirty )
		{
			LayOut( *start.second );
		}
	}
	return !m_changes.empty();
}

void Tr2UiSprite2dRenderer::Place( Tr2SpriteObjectBase& sprite, const Tr2UiLayoutResult& rect )
{
	Tr2UiLayoutResult before;
	before.x = sprite.m_translation.x;
	before.y = sprite.m_translation.y;
	before.width = sprite.m_displayWidth;
	before.height = sprite.m_displayHeight;
	if( rect != before )
	{
		sprite.m_translation = Vector2( rect.x, rect.y );
		sprite.m_displayWidth = rect.width;
		sprite.m_displayHeight = rect.height;
		sprite.SetDirty();
		if( sprite.m_uiNode )
		{
			m_changes.push_back( { sprite.m_uiNode, rect } );
		}
	}
	if( Tr2UiNeedsLayout( sprite.m_layout, before, rect ) )
	{
		LayOut( sprite );
	}
}

void Tr2UiSprite2dRenderer::LayOut( Tr2SpriteObjectBase& sprite )
{
	const float width = sprite.m_displayWidth;
	const float height = sprite.m_displayHeight;
	sprite.m_layout.dirty = false;
	if( sprite.m_layout.kind == Tr2UiLayoutKind::Text )
	{
		// For a text that is neither dirty nor of a new size, this asks if it was broken for another
		// width.
		Tr2UiLayoutResult rect;
		rect.width = width;
		if( Tr2UiNeedsLayout( sprite.m_layout, rect, rect ) )
		{
			LayOutText( static_cast<Tr2Sprite2dTextObject&>( sprite ), width );
		}
		return;
	}
	Tr2Sprite2dContainerBase* container = sprite.AsContainer();
	if( !container )
	{
		return;
	}

	Items items = ArrangeWidths( *container, width );
	Tr2UiArrangeHeights( width, height, m_scale, items.data(), items.size() );
	for( size_t i = 0; i < items.size(); ++i )
	{
		Tr2SpriteObjectBase& child = ToSprite( container->m_children[i] );
		if( child.m_layout.props.display )
		{
			Place( child, items[i].rect );
		}
	}
}

// Everything that has to happen before the heights of the children can be used.
Tr2UiSprite2dRenderer::Items Tr2UiSprite2dRenderer::ArrangeWidths( Tr2Sprite2dContainerBase& container, float width )
{
	Items items;
	items.reserve( container.m_children.size() );
	for( ITr2SpriteObject* object : container.m_children )
	{
		Tr2SpriteObjectBase& child = ToSprite( object );
		MeasureWidth( child );

		Tr2UiArrangeItem item;
		item.layout = &child.m_layout;
		item.rect.x = child.m_translation.x;
		item.rect.y = child.m_translation.y;
		item.rect.width = child.m_displayWidth;
		item.rect.height = child.m_displayHeight;
		items.push_back( item );
	}
	Tr2UiArrangeWidths( width, m_scale, items.data(), items.size() );
	for( size_t i = 0; i < items.size(); ++i )
	{
		MeasureHeight( ToSprite( container.m_children[i] ), items[i].rect.width );
	}
	return items;
}

void Tr2UiSprite2dRenderer::MeasureWidth( Tr2SpriteObjectBase& sprite )
{
	Tr2UiLayoutComponent& layout = sprite.m_layout;
	if( !Tr2UiNeedsWidth( layout ) )
	{
		return;
	}
	if( layout.kind == Tr2UiLayoutKind::Text )
	{
		Tr2UiTextLayout natural;
		Tr2UiLayoutText( *layout.props.text, m_scale, std::numeric_limits<float>::infinity(), *this, natural );
		layout.desiredWidth = natural.width;
		return;
	}
	Tr2Sprite2dContainerBase& container = *sprite.AsContainer();
	Items items;
	items.reserve( container.m_children.size() );
	for( ITr2SpriteObject* object : container.m_children )
	{
		MeasureWidth( ToSprite( object ) );
		Tr2UiArrangeItem item;
		item.layout = &ToSprite( object ).m_layout;
		items.push_back( item );
	}
	layout.desiredWidth = Tr2UiMeasureContentWidth( container.m_arrange, m_scale, items.data(), items.size() );
}

void Tr2UiSprite2dRenderer::MeasureHeight( Tr2SpriteObjectBase& sprite, float width )
{
	Tr2UiLayoutComponent& layout = sprite.m_layout;
	if( !Tr2UiNeedsHeight( layout, width ) )
	{
		return;
	}
	if( layout.kind == Tr2UiLayoutKind::Text )
	{
		LayOutText( static_cast<Tr2Sprite2dTextObject&>( sprite ), width );
		return;
	}
	Tr2Sprite2dContainerBase& container = *sprite.AsContainer();
	const Items items = ArrangeWidths( container, width );
	layout.desiredHeight = Tr2UiMeasureContentHeight( container.m_arrange, m_scale, items.data(), items.size() );
	layout.measuredForWidth = width;
}

// Breaks the text into lines and hands them to the font code, each once and on whole pixels.
void Tr2UiSprite2dRenderer::LayOutText( Tr2Sprite2dTextObject& text, float width )
{
	const Tr2UiTextContent& content = *text.m_layout.props.text;
	Tr2UiTextLayout layout;
	Tr2UiLayoutText( content, m_scale, width, *this, layout );
	text.m_layout.desiredHeight = layout.height;
	text.m_layout.measuredForWidth = width;

	Tr2FontMeasurer& measurer = *text.m_fontMeasurer;
	SetFont( measurer, content, m_scale );
	for( size_t i = 0; i < layout.lines.size() && layout.ascent > 0.0f; ++i )
	{
		measurer.SetCursorX( 0 );
		const std::wstring line = ToGlyphs( content.text, layout.lines[i].begin, layout.lines[i].end );
		for( size_t added = 0; added < line.size(); ++added )
		{
			// Stops before a character that no font has; go on after it.
			added += measurer.AddText( line.substr( added ) );
		}
		measurer.CommitText( 0, static_cast<int>( layout.ascent + static_cast<float>( i ) * layout.linePitch ) );
	}
	text.m_textWidth = layout.width;
	text.m_textHeight = layout.height;
	text.SetDirty();
}

void Tr2UiSprite2dRenderer::GetFontMetrics( const Tr2UiTextContent& content, float scale, Tr2UiFontMetrics& result )
{
	SetFont( *m_measurer, content, scale );
	m_measurer->AddText( L"" );
	result.ascent = static_cast<float>( m_measurer->GetAscender() );
	result.lineHeight = static_cast<float>( m_measurer->GetAscender() - m_measurer->GetDescender() );
}

void Tr2UiSprite2dRenderer::GetAdvances( const Tr2UiTextContent& content, float scale, float* advances )
{
	SetFont( *m_measurer, content, scale );
	m_measurer->AddText( L"" );
	if( !m_measurer->GetAscender() )
	{
		// There is no font at all. The font code has logged that, and would again for every character.
		std::fill_n( advances, content.text.size(), 0.0f );
		return;
	}
	const std::wstring glyphs = ToGlyphs( content.text, 0, content.text.size() );
	int before = 0;
	for( wchar_t glyph : glyphs )
	{
		if( glyph != L'\n' )
		{
			m_measurer->AddText( std::wstring( 1, glyph ) );
		}
		const int after = m_measurer->GetCursorX();
		*advances++ = static_cast<float>( after - before );
		before = after;
	}
	m_measurer->Reset();
}

//////////////////////////////////////////////////////////////////////////
// Tr2UiSprite2dObject

Tr2UiSprite2dObject::Tr2UiSprite2dObject( IRoot* lockobj ) :
	m_type( Tr2UiRenderObjectType::Container )
{
}

Tr2UiSprite2dObject::~Tr2UiSprite2dObject()
{
	if( m_sprite )
	{
		GetSprite().m_uiNode = nullptr;
	}
}

void Tr2UiSprite2dObject::Initialize( Tr2UiSprite2dRenderer& renderer, Tr2UiRenderObjectType type, Tr2UiNode* node )
{
	m_renderer = &renderer;
	m_type = type;
	switch( type )
	{
	case Tr2UiRenderObjectType::Container:
		m_sprite.CreateInstance( GetTr2Sprite2dContainerClsid() );
		break;
	case Tr2UiRenderObjectType::Transform:
		m_sprite.CreateInstance( GetTr2Sprite2dTransformClsid() );
		break;
	case Tr2UiRenderObjectType::Sprite:
		m_sprite.CreateInstance( GetTr2Sprite2dClsid() );
		break;
	case Tr2UiRenderObjectType::Frame:
		m_sprite.CreateInstance( GetTr2Sprite2dFrameClsid() );
		break;
	case Tr2UiRenderObjectType::Text:
		m_sprite.CreateInstance( GetTr2Sprite2dTextObjectClsid() );
		static_cast<Tr2Sprite2dTextObject&>( GetSprite() ).SetFontMeasurer( Tr2FontMeasurerPtr( GetTr2FontMeasurerClsid() ) );
		break;
	}
	GetSprite().m_layout.kind = Tr2UiLayoutKind::Push;
	GetSprite().m_uiNode = node;
	++Tr2SpriteObjectBase::s_uiObjectCount;
}

Tr2SpriteObjectBase& Tr2UiSprite2dObject::GetSprite() const
{
	return ToSprite( m_sprite );
}

ITr2UiRenderer* Tr2UiSprite2dObject::GetRenderer() const
{
	return m_renderer;
}

void Tr2UiSprite2dObject::SetLayout( Tr2UiLayoutKind kind, const Tr2UiLayoutProps& props )
{
	Tr2SpriteObjectBase& sprite = GetSprite();
	const uint8_t change = Tr2UiSetLayout( sprite.m_layout, kind, props );
	sprite.SetDisplay( props.display );
	m_renderer->UpdateContentAxes( sprite );
	if( change & TR2UI_CHANGE_CONTENT )
	{
		m_renderer->Invalidate( sprite );
	}
	if( ( change & TR2UI_CHANGE_BOX ) && sprite.m_parent )
	{
		m_renderer->Invalidate( ToSprite( sprite.m_parent ) );
	}
}

void Tr2UiSprite2dObject::SetArrange( const Tr2UiArrangeProps& arrange )
{
	Tr2Sprite2dContainerBase& container = *GetSprite().AsContainer();
	if( container.m_arrange.alignMode != arrange.alignMode )
	{
		container.m_arrange = arrange;
		m_renderer->Invalidate( container );
	}
}

void Tr2UiSprite2dObject::SetRect( const Tr2UiLayoutResult& rect )
{
	Tr2SpriteObjectBase& sprite = GetSprite();
	const bool isNewSize = sprite.m_displayWidth != rect.width || sprite.m_displayHeight != rect.height;
	sprite.SetDisplayX( rect.x );
	sprite.SetDisplayY( rect.y );
	sprite.SetDisplayWidth( rect.width );
	sprite.SetDisplayHeight( rect.height );
	if( isNewSize )
	{
		m_renderer->InvalidateInside( sprite );
	}
}

void Tr2UiSprite2dObject::SetChildren( ITr2UiRenderObject* const* children, size_t count )
{
	Tr2Sprite2dContainerBase& container = *GetSprite().AsContainer();
	for( size_t i = 0; i < count; ++i )
	{
		Tr2SpriteObjectBase& child = ToSprite( children[i] );
		if( child.m_parent == &container )
		{
			continue;
		}
		if( child.m_parent )
		{
			// Its old parent has not been told yet
			PITr2SpriteObjectVector& siblings = ToSprite( child.m_parent ).AsContainer()->m_children;
			siblings.Remove( siblings.FindKey( static_cast<ITr2SpriteObject*>( &child ) ) );
		}
		m_renderer->InvalidateAll( child );
	}
	container.m_children.Remove( -1 );
	for( size_t i = 0; i < count; ++i )
	{
		container.m_children.Append( static_cast<ITr2SpriteObject*>( &ToSprite( children[i] ) ) );
	}
	m_renderer->Invalidate( container );
}

void Tr2UiSprite2dObject::SetContainer( float opacity, bool clipChildren )
{
	Tr2SpriteObjectBase& sprite = GetSprite();
	sprite.AsContainer()->m_opacity = opacity;
	if( m_type == Tr2UiRenderObjectType::Container )
	{
		static_cast<Tr2Sprite2dContainer&>( sprite ).m_clip = clipChildren;
	}
	sprite.SetDirty();
}

void Tr2UiSprite2dObject::SetTransform( const Tr2UiTransformProps& props )
{
	Tr2Sprite2dTransform& sprite = static_cast<Tr2Sprite2dTransform&>( GetSprite() );
	sprite.m_scale = props.scale;
	sprite.m_scalingCenter = props.scalingCenter;
	sprite.m_rotation = -props.rotation; // clockwise here
	sprite.m_rotationCenter = props.rotationCenter;
	sprite.SetDirty();
}

void Tr2UiSprite2dObject::SetPaint( const Tr2UiPaintProps& props )
{
	Tr2SpriteObject& sprite = static_cast<Tr2SpriteObject&>( GetSprite() );
	sprite.m_color = props.color;
	sprite.m_blendMode = static_cast<Tr2SpriteObjectBlendMode>( props.blendMode );
	if( m_type != Tr2UiRenderObjectType::Text )
	{
		sprite.m_spriteEffect = static_cast<Tr2SpriteObjectEffect>( props.spriteEffect );
	}
	sprite.SetDirty();
}

void Tr2UiSprite2dObject::SetTexture( const std::string& path )
{
	Tr2TexturedSpriteObject& sprite = static_cast<Tr2TexturedSpriteObject&>( GetSprite() );
	Tr2Sprite2dTexture* old = static_cast<Tr2Sprite2dTexture*>( sprite.GetTexturePrimary() );
	if( path == ( old ? old->GetResPath() : std::string() ) )
	{
		return;
	}
	Tr2Sprite2dTexturePtr texture;
	if( !path.empty() )
	{
		texture.CreateInstance( GetTr2Sprite2dTextureClsid() );
		texture->SetResPath( path );
	}
	sprite.SetTexturePrimary( texture );
}

void Tr2UiSprite2dObject::SetFrame( const Tr2UiFrameProps& props )
{
	Tr2Sprite2dFrame& sprite = static_cast<Tr2Sprite2dFrame&>( GetSprite() );
	sprite.m_cornerSize = static_cast<unsigned int>( std::max( props.cornerSize, 0 ) );
	sprite.m_cornerScale = props.cornerScale;
	sprite.m_offset = props.offset;
	sprite.m_fillCenter = props.fillCenter;
	sprite.SetDirty();
}
