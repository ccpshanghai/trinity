// Copyright © 2026 CCP ehf.

#include <gtest/gtest.h>

#include <limits>
#include <utility>

#include "TestTree.h"

namespace
{

constexpr float UNLIMITED = std::numeric_limits<float>::infinity();

// Breaks text whose Latin characters are 1 wide and Chinese ones 2, and returns the lines.
std::vector<std::u32string> Break( const std::u32string& text, float maxWidth, uint32_t maxLines = 0 )
{
	std::vector<float> advances;
	for( char32_t c : text )
	{
		advances.push_back( c >= 0x2E80 ? 2.0f : 1.0f );
	}
	std::vector<Tr2UiTextLine> lines;
	Tr2UiBreakLines( text, advances.data(), maxWidth, maxLines, lines );

	std::vector<std::u32string> result;
	for( const Tr2UiTextLine& line : lines )
	{
		result.push_back( text.substr( line.begin, line.end - line.begin ) );
		float width = 0.0f;
		for( uint32_t i = line.begin; i < line.end; ++i )
		{
			width += advances[i];
		}
		EXPECT_EQ( line.width, width );
	}
	return result;
}

using Lines = std::vector<std::u32string>;

}

TEST( UiBreakLines, OneLineWithoutALimit )
{
	EXPECT_EQ( Break( U"one two three", UNLIMITED ), Lines{ U"one two three" } );
}

TEST( UiBreakLines, NewlinesAlwaysBreak )
{
	EXPECT_EQ( Break( U"one\ntwo\n\nthree\n", UNLIMITED ), ( Lines{ U"one", U"two", U"", U"three", U"" } ) );
}

TEST( UiBreakLines, LatinBreaksAtSpaces )
{
	EXPECT_EQ( Break( U"one two three", 7 ), ( Lines{ U"one two", U"three" } ) );
	EXPECT_EQ( Break( U"one two three", 6 ), ( Lines{ U"one", U"two", U"three" } ) );
}

TEST( UiBreakLines, ChineseBreaksAnywhere )
{
	EXPECT_EQ( Break( U"\u6b22\u8fce\u6765\u5230\u65b0", 4 ), ( Lines{ U"\u6b22\u8fce", U"\u6765\u5230", U"\u65b0" } ) );
	EXPECT_EQ( Break( U"\u6b22\u8fce\u6765\u5230\u65b0", 5 ), ( Lines{ U"\u6b22\u8fce", U"\u6765\u5230", U"\u65b0" } ) );
	// No rules for punctuation: a full stop can start a line.
	EXPECT_EQ( Break( U"\u6b22\u8fce\u3002", 4 ), ( Lines{ U"\u6b22\u8fce", U"\u3002" } ) );
	// Ideographs outside the basic plane.
	EXPECT_EQ( Break( U"\U00020000\U00020001", 2 ), ( Lines{ U"\U00020000", U"\U00020001" } ) );
}

TEST( UiBreakLines, MixedTextKeepsWordsWhole )
{
	EXPECT_EQ( Break( U"\u6b22\u8fce\u6765\u5230EVE\u5b87\u5b99", 10 ), ( Lines{ U"\u6b22\u8fce\u6765\u5230", U"EVE\u5b87\u5b99" } ) );
	EXPECT_EQ( Break( U"\u6b22\u8fce\u6765\u5230EVE\u5b87\u5b99", 11 ), ( Lines{ U"\u6b22\u8fce\u6765\u5230EVE", U"\u5b87\u5b99" } ) );
}

TEST( UiBreakLines, LongWordsBreakByCharacter )
{
	// It moves to a line of its own first, and what follows continues on its last line.
	EXPECT_EQ( Break( U"ab 0123456789 cd", 6 ), ( Lines{ U"ab", U"012345", U"6789", U"cd" } ) );
	EXPECT_EQ( Break( U"0123456789 c", 6 ), ( Lines{ U"012345", U"6789 c" } ) );
}

TEST( UiBreakLines, AtLeastOneCharacterToALine )
{
	EXPECT_EQ( Break( U"abc", 0 ), ( Lines{ U"a", U"b", U"c" } ) );
	EXPECT_EQ( Break( U"\u6b22\u8fce", 1 ), ( Lines{ U"\u6b22", U"\u8fce" } ) );
}

TEST( UiBreakLines, SpacesAtTheEndOfALineAreLeftOut )
{
	EXPECT_EQ( Break( U"one   two  ", 5 ), ( Lines{ U"one", U"two" } ) );
	EXPECT_EQ( Break( U"one ", 3 ), Lines{ U"one" } );
	EXPECT_EQ( Break( U"  one", UNLIMITED ), Lines{ U"  one" } );
	EXPECT_EQ( Break( U"   ", UNLIMITED ), Lines{ U"" } );
}

TEST( UiBreakLines, StopsAtMaxLines )
{
	EXPECT_EQ( Break( U"one two three", 5, 2 ), ( Lines{ U"one", U"two" } ) );
	EXPECT_EQ( Break( U"one\ntwo\nthree", UNLIMITED, 2 ), ( Lines{ U"one", U"two" } ) );
}

TEST( UiBreakLines, EmptyTextHasNoLines )
{
	EXPECT_EQ( Break( U"", 10 ), Lines{} );
}

TEST( UiLayoutText, MeasuresInWholePixels )
{
	FakeTextMeasurer measurer;
	Tr2UiTextContent content;
	content.text = U"abc\nd";
	content.fontSize = 15.0f;
	content.lineSpacing = 3.0f;
	Tr2UiTextLayout layout;
	Tr2UiLayoutText( content, 1.0f, UNLIMITED, measurer, layout );
	// 22.5 wide, lines of 18.75.
	EXPECT_EQ( layout.width, 23 );
	EXPECT_EQ( layout.linePitch, 22 );
	EXPECT_EQ( layout.height, 41 );
	EXPECT_EQ( layout.ascent, 15 );
}

TEST( UiLayoutText, FitsInTheSizeItAskedFor )
{
	FakeTextMeasurer measurer;
	Tr2UiTextContent content;
	content.text = U"some words \u6b22\u8fce and more words";
	for( float fontSize = 7.0f; fontSize < 40.0f; fontSize += 0.37f )
	{
		content.fontSize = fontSize;
		Tr2UiTextLayout natural;
		Tr2UiLayoutText( content, 1.1f, UNLIMITED, measurer, natural );
		Tr2UiTextLayout again;
		Tr2UiLayoutText( content, 1.1f, natural.width, measurer, again );
		ASSERT_EQ( again.lines.size(), 1u ) << "font size " << fontSize;
	}
}

TEST( UiLayoutText, WrapNoneOnlyBreaksAtNewlines )
{
	FakeTextMeasurer measurer;
	Tr2UiTextContent content;
	content.text = U"one two\nthree";
	content.fontSize = 20.0f;
	content.wrap = Tr2UiTextWrap::None;
	Tr2UiTextLayout layout;
	Tr2UiLayoutText( content, 1.0f, 10.0f, measurer, layout );
	EXPECT_EQ( layout.lines.size(), 2u );
	EXPECT_EQ( layout.width, 70 );
}

TEST( UiLayoutText, EmptyTextHasNoSize )
{
	FakeTextMeasurer measurer;
	Tr2UiTextContent content;
	content.fontSize = 20.0f;
	content.lineSpacing = 3.0f;
	Tr2UiTextLayout layout;
	Tr2UiLayoutText( content, 1.0f, 100.0f, measurer, layout );
	EXPECT_EQ( layout.width, 0 );
	EXPECT_EQ( layout.height, 0 );
	EXPECT_TRUE( layout.lines.empty() );
}

TEST( UiTextRef, SharesTheContent )
{
	const Tr2UiTextRef a = MakeText( U"abc" );
	Tr2UiTextRef b = a;
	EXPECT_EQ( a, b );
	EXPECT_EQ( &*a, &*b );
	EXPECT_NE( a, MakeText( U"abc" ) );

	const Tr2UiTextRef c = std::move( b );
	EXPECT_FALSE( b );
	EXPECT_EQ( a, c );
	b = c;
	b = *&b;
	EXPECT_EQ( b->text, U"abc" );

	EXPECT_FALSE( Tr2UiTextRef() );
	EXPECT_TRUE( Tr2UiTextRef()->text.empty() );
}
