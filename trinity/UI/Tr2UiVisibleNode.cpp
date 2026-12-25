// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2UiVisibleNode.h"

namespace
{

// Python's number for text that only breaks at newlines. The other modes, which differ in where they
// break a line, all break it at words here.
const int32_t WRAP_MODE_WORD = 0;
const int32_t WRAP_MODE_NONE = 3;

// wchar_t is a UTF-16 unit on Windows and a code point elsewhere.
std::u32string ToCodePoints( const std::wstring& text )
{
	std::u32string result;
	result.reserve( text.size() );
	for( size_t i = 0; i < text.size(); ++i )
	{
		char32_t c = static_cast<char32_t>( text[i] );
		if( c >= 0xD800 && c < 0xDC00 && i + 1 < text.size() )
		{
			const char32_t low = static_cast<char32_t>( text[i + 1] );
			if( low >= 0xDC00 && low < 0xE000 )
			{
				c = 0x10000 + ( ( c - 0xD800 ) << 10 ) + ( low - 0xDC00 );
				++i;
			}
		}
		result.push_back( c );
	}
	return result;
}

std::wstring FromCodePoints( const std::u32string& text )
{
	std::wstring result;
	result.reserve( text.size() );
	for( char32_t c : text )
	{
		if( sizeof( wchar_t ) == 2 && c >= 0x10000 )
		{
			result.push_back( static_cast<wchar_t>( 0xD800 + ( ( c - 0x10000 ) >> 10 ) ) );
			result.push_back( static_cast<wchar_t>( 0xDC00 + ( ( c - 0x10000 ) & 0x3FF ) ) );
		}
		else
		{
			result.push_back( static_cast<wchar_t>( c ) );
		}
	}
	return result;
}

}

Tr2UiVisibleNode::Tr2UiVisibleNode( IRoot* lockobj ) :
	Tr2UiNode( lockobj )
{
}

void Tr2UiVisibleNode::CommitPaint( ITr2UiRenderObject& object )
{
	object.SetPaint( m_paint );
}

Tr2UiTexturedNode::Tr2UiTexturedNode( IRoot* lockobj ) :
	Tr2UiVisibleNode( lockobj )
{
}

void Tr2UiTexturedNode::CommitPaint( ITr2UiRenderObject& object )
{
	Tr2UiVisibleNode::CommitPaint( object );
	object.SetTexture( m_texturePath );
}

Tr2UiSpriteNode::Tr2UiSpriteNode( IRoot* lockobj ) :
	Tr2UiTexturedNode( lockobj )
{
}

Tr2UiRenderObjectType Tr2UiSpriteNode::GetRenderObjectType() const
{
	return Tr2UiRenderObjectType::Sprite;
}

Tr2UiFrameNode::Tr2UiFrameNode( IRoot* lockobj ) :
	Tr2UiTexturedNode( lockobj )
{
}

Tr2UiRenderObjectType Tr2UiFrameNode::GetRenderObjectType() const
{
	return Tr2UiRenderObjectType::Frame;
}

void Tr2UiFrameNode::CommitPaint( ITr2UiRenderObject& object )
{
	Tr2UiTexturedNode::CommitPaint( object );
	object.SetFrame( m_frame );
}

Tr2UiLabelNode::Tr2UiLabelNode( IRoot* lockobj ) :
	Tr2UiVisibleNode( lockobj )
{
}

Tr2UiRenderObjectType Tr2UiLabelNode::GetRenderObjectType() const
{
	return Tr2UiRenderObjectType::Text;
}

void Tr2UiLabelNode::CommitLayout( ITr2UiRenderObject& object )
{
	object.SetLayout( Tr2UiLayoutKind::Text, m_layout );
}

// The renderer shares the content, so a change makes a new one.
template <typename T>
void Tr2UiLabelNode::SetContent( T Tr2UiTextContent::*member, const T& value )
{
	if( ( *m_layout.text ).*member == value )
	{
		return;
	}
	Tr2UiTextContent content = *m_layout.text;
	content.*member = value;
	m_layout.text = Tr2UiTextRef( std::move( content ) );
	MarkDirty( TR2UI_DIRTY_LAYOUT );
}

std::wstring Tr2UiLabelNode::GetText() const
{
	return FromCodePoints( m_layout.text->text );
}

void Tr2UiLabelNode::SetText( const std::wstring& text )
{
	SetContent( &Tr2UiTextContent::text, ToCodePoints( text ) );
}

std::string Tr2UiLabelNode::GetFontPath() const
{
	return m_layout.text->font;
}

void Tr2UiLabelNode::SetFontPath( const std::string& path )
{
	SetContent( &Tr2UiTextContent::font, path );
}

float Tr2UiLabelNode::GetFontSize() const
{
	return m_layout.text->fontSize;
}

void Tr2UiLabelNode::SetFontSize( float size )
{
	SetContent( &Tr2UiTextContent::fontSize, size );
}

float Tr2UiLabelNode::GetLineSpacing() const
{
	return m_layout.text->lineSpacing;
}

void Tr2UiLabelNode::SetLineSpacing( float spacing )
{
	SetContent( &Tr2UiTextContent::lineSpacing, spacing );
}

int32_t Tr2UiLabelNode::GetMaxLines() const
{
	return static_cast<int32_t>( m_layout.text->maxLines );
}

void Tr2UiLabelNode::SetMaxLines( int32_t count )
{
	SetContent( &Tr2UiTextContent::maxLines, static_cast<uint32_t>( std::max( count, 0 ) ) );
}

int32_t Tr2UiLabelNode::GetWrapMode() const
{
	return m_layout.text->wrap == Tr2UiTextWrap::None ? WRAP_MODE_NONE : WRAP_MODE_WORD;
}

void Tr2UiLabelNode::SetWrapMode( int32_t mode )
{
	SetContent( &Tr2UiTextContent::wrap, mode == WRAP_MODE_NONE ? Tr2UiTextWrap::None : Tr2UiTextWrap::Word );
}
