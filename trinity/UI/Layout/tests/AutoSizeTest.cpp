// Copyright © 2026 CCP ehf.

#include <gtest/gtest.h>

#include "TestTree.h"

using Kind = Tr2UiLayoutKind;
using Align = Tr2UiAlign;

TEST( UiAutoSize, VerticalStackSetsTheHeight )
{
	TestTree tree( 400, 300 );
	TestNode* box = tree.Add( tree.GetRoot(), "box", Kind::AutoSize, Props( Align::TopLeft, 10, 20, 100, 999 ) );
	tree.Add( box, "a", Kind::Push, Pad( Props( Align::ToTop, 0, 1, 0, 30 ), 0, 2, 0, 3 ) );
	TestNode* b = tree.Add( box, "b", Kind::Push, Props( Align::ToTop, 0, 0, 0, 40 ) );
	tree.Update();
	EXPECT_EQ( box->rect, Rect( 10, 20, 100, 76 ) );
	EXPECT_EQ( b->rect, Rect( 0, 36, 100, 40 ) );
}

TEST( UiAutoSize, HorizontalStackSetsTheWidth )
{
	TestTree tree( 400, 300 );
	TestNode* box = tree.Add( tree.GetRoot(), "box", Kind::AutoSize, Props( Align::ToRight, 0, 0, 999, 0 ) );
	tree.Add( box, "a", Kind::Push, Props( Align::ToLeft, 5, 0, 30, 0 ) );
	tree.Add( box, "b", Kind::Push, Pad( Props( Align::ToLeft, 0, 0, 40, 0 ), 1, 0, 1, 0 ) );
	tree.Update();
	EXPECT_EQ( box->rect, Rect( 323, 0, 77, 300 ) );
}

TEST( UiAutoSize, CornerChildrenSetBoth )
{
	TestTree tree( 400, 300 );
	TestNode* box = tree.Add( tree.GetRoot(), "box", Kind::AutoSize, Pad( Props( Align::Center ), 1, 2, 3, 4 ) );
	tree.Add( box, "a", Kind::Push, Props( Align::TopLeft, 10, 0, 30, 20 ) );
	tree.Add( box, "b", Kind::Push, Props( Align::TopLeft, 0, 25, 20, 20 ) );
	tree.Update();
	// 40 x 45 and the padding around it, in the middle.
	EXPECT_EQ( box->rect, Rect( 179, 126, 40, 45 ) );
}

TEST( UiAutoSize, NoPushChildrenOverlap )
{
	TestTree tree( 400, 300 );
	TestNode* box = tree.Add( tree.GetRoot(), "box", Kind::AutoSize, Props( Align::ToTop ) );
	tree.Add( box, "a", Kind::Push, Props( Align::ToTopNoPush, 0, 0, 0, 30 ) );
	tree.Add( box, "b", Kind::Push, Props( Align::ToTopNoPush, 0, 0, 0, 40 ) );
	tree.Update();
	EXPECT_EQ( box->rect, Rect( 0, 0, 400, 40 ) );
}

TEST( UiAutoSize, OnlyChildrenAlignedLikeTheModeCount )
{
	TestTree tree( 400, 300 );
	TestNode* box = tree.Add( tree.GetRoot(), "box", Kind::AutoSize, Props( Align::ToTop ) );
	TestNode* background = tree.Add( box, "background", Kind::Push, Props( Align::ToAll ) );
	tree.Add( box, "a", Kind::Push, Props( Align::ToTop, 0, 0, 0, 30 ) );
	tree.Update();
	EXPECT_EQ( box->rect.height, 0 ) << "the first child decides, and ToAll has no size";

	Tr2UiArrangeProps arrange;
	arrange.alignMode = static_cast<int8_t>( Align::ToTop );
	tree.SetArrange( box, arrange );
	tree.Update();
	EXPECT_EQ( box->rect, Rect( 0, 0, 400, 30 ) );
	EXPECT_EQ( background->rect, Rect( 0, 0, 400, 30 ) );
}

TEST( UiAutoSize, HiddenChildrenDoNotCount )
{
	TestTree tree( 400, 300 );
	TestNode* box = tree.Add( tree.GetRoot(), "box", Kind::AutoSize, Props( Align::ToTop ) );
	const Tr2UiLayoutProps row = Props( Align::ToTop, 0, 0, 0, 30 );
	TestNode* a = tree.Add( box, "a", Kind::Push, row );
	tree.Add( box, "b", Kind::Push, row );
	tree.Update();
	EXPECT_EQ( box->rect.height, 60 );

	Tr2UiLayoutProps hidden = row;
	hidden.display = false;
	tree.Set( a, hidden );
	tree.Update();
	EXPECT_EQ( box->rect.height, 30 );
	tree.Set( a, row );
	tree.Update();
	EXPECT_EQ( box->rect.height, 60 );
}

TEST( UiAutoSize, LimitsApplyTogether )
{
	TestTree tree( 400, 300 );
	Tr2UiLayoutProps props = Props( Align::ToTop );
	props.minMax.minHeight = 50;
	props.minMax.maxHeight = 80;
	TestNode* box = tree.Add( tree.GetRoot(), "box", Kind::AutoSize, props );
	TestNode* row = tree.Add( box, "row", Kind::Push, Props( Align::ToTop, 0, 0, 0, 30 ) );
	tree.Update();
	EXPECT_EQ( box->rect.height, 50 );
	tree.Set( row, Props( Align::ToTop, 0, 0, 0, 60 ) );
	tree.Update();
	EXPECT_EQ( box->rect.height, 60 );
	tree.Set( row, Props( Align::ToTop, 0, 0, 0, 90 ) );
	tree.Update();
	EXPECT_EQ( box->rect.height, 80 );
}

TEST( UiAutoSize, SwitchedOffUsesTheSetSize )
{
	TestTree tree( 400, 300 );
	TestNode* box = tree.Add( tree.GetRoot(), "box", Kind::AutoSize, Props( Align::ToTop, 0, 0, 0, 100 ) );
	tree.Add( box, "row", Kind::Push, Props( Align::ToTop, 0, 0, 0, 30 ) );
	Tr2UiArrangeProps arrange;
	arrange.autoSizeEnabled = 0;
	tree.SetArrange( box, arrange );
	tree.Update();
	EXPECT_EQ( box->rect.height, 100 );
	tree.SetArrange( box, Tr2UiArrangeProps() );
	tree.Update();
	EXPECT_EQ( box->rect.height, 30 );
}

TEST( UiAutoSize, FillingTheParentWins )
{
	TestTree tree( 400, 300 );
	TestNode* box = tree.Add( tree.GetRoot(), "box", Kind::AutoSize, Props( Align::ToAll ) );
	tree.Add( box, "row", Kind::Push, Props( Align::ToTop, 0, 0, 0, 30 ) );
	tree.Update();
	EXPECT_EQ( box->rect, Rect( 0, 0, 400, 300 ) );
}

TEST( UiAutoSize, LosingAllChildrenLeavesTheSetSize )
{
	TestTree tree( 400, 300 );
	TestNode* box = tree.Add( tree.GetRoot(), "box", Kind::AutoSize, Props( Align::ToTop ) );
	TestNode* row = tree.Add( box, "row", Kind::Push, Props( Align::ToTop, 0, 0, 0, 30 ) );
	TestNode* below = tree.Add( tree.GetRoot(), "below", Kind::Push, Props( Align::ToTop, 0, 0, 0, 10 ) );
	tree.Update();
	EXPECT_EQ( below->rect.y, 30 );
	tree.Remove( row );
	tree.Update();
	EXPECT_EQ( box->rect.height, 0 );
	EXPECT_EQ( below->rect.y, 0 );
}

TEST( UiAutoSize, IsExactlyAsBigAsItsChildrenAtAnyScale )
{
	for( float scale : { 0.75f, 1.0f, 1.1f, 1.333f, 1.5f, 2.625f, 3.0f } )
	{
		TestTree tree( 1000, 1000, scale );
		TestNode* box = tree.Add( tree.GetRoot(), "box", Kind::AutoSize, Props( Align::TopLeft, 0, 0, 100, 0 ) );
		TestNode* last = nullptr;
		for( int i = 0; i < 7; ++i )
		{
			last = tree.Add( box, "row", Kind::Push, Pad( Props( Align::ToTop, 0, 0, 0, 11.3f ), 0, 1.4f, 0, 0 ) );
		}
		TestNode* rest = tree.Add( box, "rest", Kind::Push, Props( Align::ToAll ) );
		tree.Update();
		EXPECT_EQ( last->rect.y + last->rect.height, box->rect.height ) << "scale " << scale;
		EXPECT_EQ( rest->rect.height, 0 ) << "scale " << scale;
	}
}

TEST( UiAutoSize, TextWrapsAtTheWidthItGetsAndSetsTheHeight )
{
	TestTree tree( 400, 300 );
	TestNode* box = tree.Add( tree.GetRoot(), "box", Kind::AutoSize, Pad( Props( Align::ToTop ), 10, 0, 10, 0 ) );
	tree.Add( box, "icon", Kind::Push, Props( Align::ToLeft, 0, 0, 80, 0 ) );
	Tr2UiArrangeProps arrange;
	arrange.alignMode = static_cast<int8_t>( Align::ToTop );
	tree.SetArrange( box, arrange );
	// 10 pixels a character in the 300 that are left: three lines of "word word word word word word".
	std::u32string words;
	for( int i = 0; i < 18; ++i )
	{
		words += U"word ";
	}
	TestNode* text = tree.Add( box, "text", Kind::Text, WithText( Props( Align::ToTop ), words ) );
	TestNode* below = tree.Add( tree.GetRoot(), "below", Kind::Push, Props( Align::ToTop, 0, 0, 0, 10 ) );
	tree.Update();
	EXPECT_EQ( text->rect, Rect( 80, 0, 300, 75 ) );
	EXPECT_EQ( text->text.lines.size(), 3u );
	EXPECT_EQ( box->rect, Rect( 10, 0, 380, 75 ) );
	EXPECT_EQ( below->rect.y, 75 );

	tree.SetScreen( 260, 300, 1 );
	tree.Update();
	// 160 left: three words to a line.
	EXPECT_EQ( text->rect, Rect( 80, 0, 160, 150 ) );
	EXPECT_EQ( below->rect.y, 150 );
}

TEST( UiAutoSize, TextWithoutASizeIsAsBigAsItsText )
{
	TestTree tree( 400, 300 );
	TestNode* text = tree.Add( tree.GetRoot(), "text", Kind::Text, Pad( WithText( Props( Align::Center ), U"0123456789" ), 4, 4, 4, 4 ) );
	tree.Update();
	EXPECT_EQ( text->rect, Rect( 150, 137, 100, 25 ) );

	Tr2UiLayoutProps limited = text->layout.props;
	limited.minMax.maxWidth = 58; // with the padding
	tree.Set( text, limited );
	tree.Update();
	EXPECT_EQ( text->rect.width, 50 );
	EXPECT_EQ( text->rect.height, 50 );

	// A set width is where it wraps, a set height is just the height.
	tree.Set( text, WithText( Props( Align::TopLeft, 0, 0, 30, 20 ), U"0123456789" ) );
	tree.Update();
	EXPECT_EQ( text->rect, Rect( 0, 0, 30, 20 ) );
	EXPECT_EQ( text->text.lines.size(), 4u );
}

TEST( UiAutoSize, NestedContainersFollowTheText )
{
	TestTree tree( 400, 300 );
	TestNode* panel = tree.Add( tree.GetRoot(), "panel", Kind::AutoSize, Props( Align::TopLeft, 0, 0, 200, 0 ) );
	TestNode* row = tree.Add( panel, "row", Kind::AutoSize, Pad( Props( Align::ToTop ), 0, 5, 0, 5 ) );
	TestNode* text = tree.Add( row, "text", Kind::Text, WithText( Props( Align::ToTop ), U"0123456789" ) );
	tree.Update();
	EXPECT_EQ( panel->rect, Rect( 0, 0, 200, 35 ) );
	tree.Set( text, WithText( Props( Align::ToTop ), U"0123456789 0123456789" ) );
	tree.Update();
	EXPECT_EQ( panel->rect, Rect( 0, 0, 200, 60 ) );
	EXPECT_EQ( row->rect, Rect( 0, 5, 200, 50 ) );
	EXPECT_EQ( text->rect, Rect( 0, 0, 200, 50 ) );
}
