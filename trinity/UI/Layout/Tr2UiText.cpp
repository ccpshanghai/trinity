// Copyright © 2026 CCP ehf.

#include "Tr2UiText.h"
#include "Tr2UiLayout.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <utility>

struct Tr2UiTextRef::Shared
{
	explicit Shared( Tr2UiTextContent&& c ) :
		content( std::move( c ) )
	{
	}

	const Tr2UiTextContent content;
	std::atomic<uint32_t> references{ 1 };
};

Tr2UiTextRef::Tr2UiTextRef( Tr2UiTextContent content ) :
	m_shared( new Shared( std::move( content ) ) )
{
}

Tr2UiTextRef::Tr2UiTextRef( const Tr2UiTextRef& other ) :
	m_shared( other.m_shared )
{
	if( m_shared )
	{
		m_shared->references.fetch_add( 1, std::memory_order_relaxed );
	}
}

Tr2UiTextRef::Tr2UiTextRef( Tr2UiTextRef&& other ) noexcept :
	m_shared( std::exchange( other.m_shared, nullptr ) )
{
}

Tr2UiTextRef& Tr2UiTextRef::operator=( Tr2UiTextRef other ) noexcept
{
	std::swap( m_shared, other.m_shared );
	return *this;
}

Tr2UiTextRef::~Tr2UiTextRef()
{
	if( m_shared && m_shared->references.fetch_sub( 1, std::memory_order_acq_rel ) == 1 )
	{
		delete m_shared;
	}
}

const Tr2UiTextContent& Tr2UiTextRef::operator*() const
{
	static const Tr2UiTextContent s_empty;
	return m_shared ? m_shared->content : s_empty;
}

const Tr2UiTextContent* Tr2UiTextRef::operator->() const
{
	return &**this;
}

namespace
{

bool IsSpace( char32_t c )
{
	return c == U' ' || c == U'\t';
}

// Characters that lines may break on either side of.
bool IsIdeographic( char32_t c )
{
	return ( c >= 0x2E80 && c <= 0x9FFF ) || // radicals, CJK punctuation, kana, bopomofo, ideographs
		( c >= 0xF900 && c <= 0xFAFF ) || // compatibility ideographs
		( c >= 0xFE30 && c <= 0xFE4F ) || // compatibility punctuation
		( c >= 0xFF00 && c <= 0xFFEF ) || // full-width forms
		( c >= 0x20000 && c <= 0x3FFFF ); // the other ideographs
}

class LineBreaker
{
public:
	LineBreaker( const std::u32string& text, const float* advances, float maxWidth, uint32_t maxLines, std::vector<Tr2UiTextLine>& lines ) :
		m_text( text ),
		m_advances( advances ),
		m_maxWidth( maxWidth ),
		m_maxLines( maxLines ),
		m_lines( lines )
	{
	}

	bool IsFull() const
	{
		return m_maxLines && m_lines.size() >= m_maxLines;
	}

	void BreakParagraph( size_t begin, size_t end )
	{
		StartLine( begin );
		size_t position = begin;
		while( position < end && !IsFull() )
		{
			if( IsSpace( m_text[position] ) )
			{
				m_pen += m_advances[position++];
				continue;
			}

			size_t wordEnd = position + 1;
			float width = m_advances[position];
			if( !IsIdeographic( m_text[position] ) )
			{
				while( wordEnd < end && !IsSpace( m_text[wordEnd] ) && !IsIdeographic( m_text[wordEnd] ) )
				{
					width += m_advances[wordEnd++];
				}
			}

			if( !Fits( width ) && !IsLineEmpty() )
			{
				EndLine();
				StartLine( position );
			}
			if( Fits( width ) )
			{
				Append( wordEnd, width );
			}
			else
			{
				AppendByCharacter( position, wordEnd );
			}
			position = wordEnd;
		}
		EndLine();
	}

private:
	bool Fits( float width ) const
	{
		return m_pen + width <= m_maxWidth;
	}

	bool IsLineEmpty() const
	{
		return m_line.begin == m_line.end;
	}

	void StartLine( size_t begin )
	{
		m_line.begin = m_line.end = static_cast<uint32_t>( begin );
		m_line.width = 0.0f;
		m_pen = 0.0f;
	}

	void Append( size_t end, float width )
	{
		m_pen += width;
		m_line.end = static_cast<uint32_t>( end );
		m_line.width = m_pen;
	}

	void AppendByCharacter( size_t begin, size_t end )
	{
		for( size_t i = begin; i < end; ++i )
		{
			if( !Fits( m_advances[i] ) && !IsLineEmpty() )
			{
				EndLine();
				StartLine( i );
			}
			Append( i + 1, m_advances[i] );
		}
	}

	void EndLine()
	{
		if( !IsFull() )
		{
			m_lines.push_back( m_line );
		}
	}

	const std::u32string& m_text;
	const float* m_advances;
	const float m_maxWidth;
	const uint32_t m_maxLines;
	std::vector<Tr2UiTextLine>& m_lines;

	Tr2UiTextLine m_line = {};
	float m_pen = 0.0f; // the width so far, with the spaces after the last word
};

}

void Tr2UiBreakLines( const std::u32string& text, const float* advances, float maxWidth, uint32_t maxLines, std::vector<Tr2UiTextLine>& lines )
{
	lines.clear();
	if( text.empty() )
	{
		return;
	}

	LineBreaker breaker( text, advances, maxWidth, maxLines, lines );
	size_t begin = 0;
	while( !breaker.IsFull() )
	{
		const size_t newline = text.find( U'\n', begin );
		breaker.BreakParagraph( begin, std::min( newline, text.size() ) );
		if( newline == std::u32string::npos )
		{
			break;
		}
		begin = newline + 1;
	}
}

void Tr2UiLayoutText( const Tr2UiTextContent& content, float scale, float maxWidth, ITr2UiTextMeasurer& measurer, Tr2UiTextLayout& result )
{
	std::vector<float> advances( content.text.size() );
	if( !advances.empty() )
	{
		measurer.GetAdvances( content, scale, advances.data() );
	}
	const float breakWidth = content.wrap == Tr2UiTextWrap::None ? std::numeric_limits<float>::infinity() : maxWidth;
	Tr2UiBreakLines( content.text, advances.data(), breakWidth, content.maxLines, result.lines );

	Tr2UiFontMetrics metrics;
	measurer.GetFontMetrics( content, scale, metrics );
	const float lineHeight = std::ceil( metrics.lineHeight );
	const float spacing = Tr2UiToPixels( content.lineSpacing, scale );
	result.ascent = metrics.ascent;
	result.linePitch = lineHeight + spacing;

	result.width = 0.0f;
	for( const Tr2UiTextLine& line : result.lines )
	{
		result.width = std::max( result.width, std::ceil( line.width ) );
	}
	result.height = result.lines.empty() ? 0.0f : static_cast<float>( result.lines.size() ) * result.linePitch - spacing;
}
