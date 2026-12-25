// Copyright © 2026 CCP ehf.

// Layouts of the kind that the first screens need, on a phone and on a desktop.

#include <gtest/gtest.h>

#include "TestTree.h"

using Kind = Tr2UiLayoutKind;
using Align = Tr2UiAlign;

namespace
{

// A column in the middle of the screen, 0.55 of its width but between 320 and 560, with rows of 64
// and gaps of 10.
struct Menu
{
	Menu( TestTree& tree, int rowCount )
	{
		Tr2UiLayoutProps props = Props( Align::HorizontallyCentered, 0, 0, 0.55f, 0 );
		props.minMax.minWidth = 320;
		props.minMax.maxWidth = 560;
		column = tree.Add( tree.GetRoot(), "column", Kind::Push, props );
		list = tree.Add( column, "list", Kind::AutoSize, Pad( Props( Align::VerticallyCentered ), 16, 0, 16, 0 ) );
		for( int i = 0; i < rowCount; ++i )
		{
			rows.push_back( tree.Add( list, "row", Kind::Push, Pad( Props( Align::ToTop, 0, 0, 0, 64 ), 0, i ? 10.0f : 0.0f, 0, 0 ) ) );
			labels.push_back( tree.Add( rows.back(), "label", Kind::Text, WithText( Props( Align::Center ), U"a scene" ) ) );
		}
		tree.Update();
	}

	TestNode* column;
	TestNode* list;
	std::vector<TestNode*> rows;
	std::vector<TestNode*> labels;
};

}

TEST( UiScreens, MenuColumnFollowsTheWidthOfTheScreen )
{
	TestTree tree( 390, 800 );
	Menu menu( tree, 5 );
	EXPECT_EQ( menu.column->rect, Rect( 35, 0, 320, 800 ) );
	EXPECT_EQ( menu.list->rect, Rect( 16, 220, 288, 360 ) );
	EXPECT_EQ( menu.rows[1]->rect, Rect( 0, 74, 288, 64 ) );
	EXPECT_EQ( menu.labels[1]->rect, Rect( 109, 19, 70, 25 ) );

	tree.SetScreen( 800, 800, 1 );
	tree.Update();
	EXPECT_EQ( menu.column->rect, Rect( 180, 0, 440, 800 ) );
	tree.SetScreen( 2560, 800, 1 );
	tree.Update();
	EXPECT_EQ( menu.column->rect, Rect( 1000, 0, 560, 800 ) );
}

TEST( UiScreens, MenuOnAPhoneWithAFractionalScale )
{
	TestTree tree( 1080, 2340, 2.625f );
	Menu menu( tree, 5 );
	// The rows are 168 and the gaps 26 pixels; the text of a row is 183.75 by 65.625.
	EXPECT_EQ( menu.column->rect, Rect( 120, 0, 840, 2340 ) );
	EXPECT_EQ( menu.list->rect, Rect( 42, 698, 756, 5 * 168 + 4 * 26 ) );
	EXPECT_EQ( menu.rows[4]->rect, Rect( 0, 4 * ( 168 + 26 ), 756, 168 ) );
	EXPECT_EQ( menu.labels[4]->rect, Rect( 286, 51, 184, 66 ) );
}

TEST( UiScreens, SafeAreaIsPaddingOnTheScreen )
{
	TestTree tree( 390, 800 );
	TestNode* safe = tree.Add( tree.GetRoot(), "safe", Kind::Push, Pad( Props( Align::ToAll ), 0, 47, 0, 34 ) );
	TestNode* back = tree.Add( safe, "back", Kind::Push, Props( Align::TopRight, 16, 16, 100, 40 ) );
	tree.Update();
	EXPECT_EQ( safe->rect, Rect( 0, 47, 390, 719 ) );
	EXPECT_EQ( back->rect, Rect( 274, 16, 100, 40 ) );

	// The phone turned on its side.
	tree.SetScreen( 800, 390, 1 );
	tree.Set( safe, Pad( Props( Align::ToAll ), 47, 0, 47, 21 ) );
	tree.Update();
	EXPECT_EQ( back->rect, Rect( 590, 16, 100, 40 ) );
}

TEST( UiScreens, HudGrowsWithItsLines )
{
	TestTree tree( 390, 800 );
	TestNode* hud = tree.Add( tree.GetRoot(), "hud", Kind::AutoSize, Props( Align::TopLeft, 12, 12, 300, 0 ) );
	TestNode* rate = tree.Add( hud, "rate", Kind::Text, Pad( WithText( Props( Align::ToTop ), U"60.0 fps" ), 8, 8, 8, 0 ) );
	tree.Add( hud, "line", Kind::Push, Pad( Props( Align::ToTop, 0, 0, 0, 1 ), 8, 4, 8, 4 ) );
	TestNode* misses = tree.Add( hud, "misses", Kind::Text, Pad( WithText( Props( Align::ToTop ), U"" ), 8, 0, 8, 8 ) );
	tree.Update();
	EXPECT_EQ( hud->rect, Rect( 12, 12, 300, 8 + 25 + 9 + 8 ) );

	// A new number every frame.
	tree.Set( rate, Pad( WithText( Props( Align::ToTop ), U"59.9 fps" ), 8, 8, 8, 0 ) );
	tree.Update();
	EXPECT_EQ( tree.laidOut, ( std::vector<std::string>{ "root", "hud", "rate" } ) );
	EXPECT_TRUE( tree.placed.empty() );

	tree.Set( misses, Pad( WithText( Props( Align::ToTop ), U"1 resource not found\n  res:/a" ), 8, 0, 8, 8 ) );
	tree.Update();
	EXPECT_EQ( hud->rect, Rect( 12, 12, 300, 8 + 25 + 9 + 50 + 8 ) );
}

TEST( UiScreens, SubtitleAndButtonAtTheBottom )
{
	TestTree tree( 390, 800 );
	TestNode* panel = tree.Add( tree.GetRoot(), "panel", Kind::Push, Props( Align::ToBottom, 0, 0, 0, 72 + 56 + 3 * 16 ) );
	TestNode* button = tree.Add( panel, "button", Kind::Push, Pad( Props( Align::ToBottom, 0, 0, 0, 56 ), 16, 16, 16, 16 ) );
	TestNode* subtitle = tree.Add( panel, "subtitle", Kind::Text, Pad( WithText( Props( Align::ToAll ), std::u32string( 40, U'\u6b22' ) ), 16, 16, 16, 0 ) );
	tree.Update();
	EXPECT_EQ( panel->rect, Rect( 0, 624, 390, 176 ) );
	EXPECT_EQ( button->rect, Rect( 16, 104, 358, 56 ) );
	EXPECT_EQ( subtitle->rect, Rect( 16, 16, 358, 72 ) );
	EXPECT_EQ( subtitle->text.lines.size(), 3u ); // 17 to a line
}

TEST( UiScreens, ListOfTwoHundredRowsScrolls )
{
	TestTree tree( 390, 800 );
	TestNode* window = tree.Add( tree.GetRoot(), "window", Kind::Push, Pad( Props( Align::ToAll ), 16, 16, 16, 16 ) );
	TestNode* content = tree.Add( window, "content", Kind::AutoSize, Props( Align::ToTop ) );
	TestNode* last = nullptr;
	for( int i = 0; i < 200; ++i )
	{
		last = tree.Add( content, "row", Kind::Push, Props( Align::ToTop, 0, 0, 0, 40 ) );
		tree.Add( last, "label", Kind::Text, WithText( Props( Align::CenterLeft, 8 ), U"row" ) );
	}
	tree.Update();
	EXPECT_EQ( content->rect, Rect( 0, 0, 358, 8000 ) );
	EXPECT_EQ( last->rect, Rect( 0, 7960, 358, 40 ) );

	tree.Set( content, Props( Align::ToTop, 0, -500 ) );
	tree.Update();
	EXPECT_EQ( tree.laidOut, std::vector<std::string>{ "window" } );
	EXPECT_EQ( content->rect, Rect( 0, -500, 358, 8000 ) );
}
