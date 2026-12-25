// Copyright © 2026 CCP ehf.

#pragma once

#ifndef Tr2UiText_h
#define Tr2UiText_h

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

enum class Tr2UiTextWrap : uint8_t
{
	None, // only explicit newlines break a line
	Word,
};

// Everything that decides how big a piece of text is. Sizes are in UI units, before the DPI scale.
struct Tr2UiTextContent
{
	std::u32string text;
	std::string font;
	float fontSize = 0.0f;
	float lineSpacing = 0.0f; // extra space between lines
	uint32_t maxLines = 0; // lines after this many are dropped; 0 means no limit
	Tr2UiTextWrap wrap = Tr2UiTextWrap::Word;
};

// A shared reference to a text content that can no longer change: to change the text, make a new
// one. Two references are equal when they share the same content, whatever the text says. An empty
// reference reads as an empty text.
class Tr2UiTextRef
{
public:
	Tr2UiTextRef() = default;
	explicit Tr2UiTextRef( Tr2UiTextContent content );
	Tr2UiTextRef( const Tr2UiTextRef& other );
	Tr2UiTextRef( Tr2UiTextRef&& other ) noexcept;
	Tr2UiTextRef& operator=( Tr2UiTextRef other ) noexcept;
	~Tr2UiTextRef();

	explicit operator bool() const
	{
		return m_shared != nullptr;
	}
	const Tr2UiTextContent& operator*() const;
	const Tr2UiTextContent* operator->() const;

	bool operator==( const Tr2UiTextRef& other ) const
	{
		return m_shared == other.m_shared;
	}
	bool operator!=( const Tr2UiTextRef& other ) const
	{
		return m_shared != other.m_shared;
	}

private:
	struct Shared;

	Shared* m_shared = nullptr;
};

// In pixels.
struct Tr2UiFontMetrics
{
	float ascent = 0.0f;
	float lineHeight = 0.0f;
};

// What the layout needs to know about fonts. All results are in pixels at the given DPI scale.
class ITr2UiTextMeasurer
{
public:
	virtual ~ITr2UiTextMeasurer() = default;

	virtual void GetFontMetrics( const Tr2UiTextContent& content, float scale, Tr2UiFontMetrics& result ) = 0;

	// Writes one advance per code point of content.text. Those of newlines are not used.
	virtual void GetAdvances( const Tr2UiTextContent& content, float scale, float* advances ) = 0;
};

// The code points [begin, end) of the text. Spaces at the end of a line and the newline are left out.
struct Tr2UiTextLine
{
	uint32_t begin;
	uint32_t end;
	float width;
};

// Text broken into lines, in pixels. The top of line n is at n * linePitch.
struct Tr2UiTextLayout
{
	std::vector<Tr2UiTextLine> lines;
	float ascent = 0.0f;
	float linePitch = 0.0f;
	float width = 0.0f;
	float height = 0.0f;
};

// Breaks text into lines no wider than maxWidth:
// - A newline always breaks.
// - Text can break at spaces and on either side of a Chinese or Japanese character.
// - A word that does not fit moves to the next line. If it does not fit there either, it breaks
//   between any two characters, with at least one character to a line.
// There are no rules about which punctuation may start or end a line.
void Tr2UiBreakLines( const std::u32string& text, const float* advances, float maxWidth, uint32_t maxLines, std::vector<Tr2UiTextLine>& lines );

// Measures and breaks a text. An infinite maxWidth gives its natural size. The width and height are
// rounded up to whole pixels, so text always fits a box of the size it asked for. Empty text has no
// lines and no size.
void Tr2UiLayoutText( const Tr2UiTextContent& content, float scale, float maxWidth, ITr2UiTextMeasurer& measurer, Tr2UiTextLayout& result );

#endif // Tr2UiText_h
