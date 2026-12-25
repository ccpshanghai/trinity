// Copyright © 2026 CCP ehf.

#include <gtest/gtest.h>

#include <functional>

#include "TestTree.h"

using Kind = Tr2UiLayoutKind;
using Align = Tr2UiAlign;
using Names = std::vector<std::string>;

namespace
{

// root
//   title     ToTop, 40 high; titleText in it
//   list      ToAll
//     content   ToTop, as high as its rows
//       row0..row3   as high as their text; text0..text3 in them
//   footer    BottomLeft, 100 x 20; footerText in it
struct Page
{
	Page() :
		tree( 400, 300 )
	{
		title = tree.Add( tree.GetRoot(), "title", Kind::Push, Props( Align::ToTop, 0, 0, 0, 40 ) );
		tree.Add( title, "titleText", Kind::Text, WithText( Props( Align::CenterLeft ), U"title" ) );
		list = tree.Add( tree.GetRoot(), "list", Kind::Push, Props( Align::ToAll ) );
		content = tree.Add( list, "content", Kind::AutoSize, Props( Align::ToTop ) );
		for( int i = 0; i < 4; ++i )
		{
			rows[i] = tree.Add( content, "row" + std::to_string( i ), Kind::AutoSize, Props( Align::ToTop ) );
			texts[i] = tree.Add( rows[i], "text" + std::to_string( i ), Kind::Text, WithText( Props( Align::ToTop ), U"row" ) );
		}
		footer = tree.Add( tree.GetRoot(), "footer", Kind::Push, Props( Align::BottomLeft, 0, 0, 100, 20 ) );
		footerText = tree.Add( footer, "footerText", Kind::Text, WithText( Props( Align::Center ), U"footer" ) );
		tree.Update();
	}

	TestTree tree;
	TestNode* title;
	TestNode* list;
	TestNode* content;
	TestNode* rows[4];
	TestNode* texts[4];
	TestNode* footer;
	TestNode* footerText;
};

}

TEST( UiPartialLayout, TheFirstTimeEverythingIsLaidOutOnce )
{
	Page page;
	EXPECT_EQ( page.tree.laidOut.size(), 15u );
	// One look at a text is enough when it is given its width, and two when it is asked for it.
	EXPECT_EQ( page.tree.measuredTexts, 4 + 2 * 2 );
}

TEST( UiPartialLayout, NothingChangedMeansNoWork )
{
	Page page;
	page.tree.Update();
	EXPECT_EQ( page.tree.laidOut, Names{} );
	page.tree.Set( page.rows[1], page.rows[1]->layout.props );
	page.tree.Update();
	EXPECT_EQ( page.tree.laidOut, Names{} );
	EXPECT_EQ( page.tree.measuredTexts, 0 );
}

TEST( UiPartialLayout, StopsAtTheNearestContainerOfAFixedSize )
{
	Page page;
	page.tree.Set( page.footerText, WithText( Props( Align::Center ), U"new" ) );
	page.tree.Update();
	EXPECT_EQ( page.tree.laidOut, ( Names{ "footer", "footerText" } ) );
	EXPECT_EQ( page.footerText->rect, Rect( 35, -3, 30, 25 ) ); // 2.5 above the top, rounded down
}

TEST( UiPartialLayout, SiblingsThatOnlyMoveKeepTheirInsides )
{
	Page page;
	EXPECT_EQ( page.rows[2]->rect, Rect( 0, 50, 400, 25 ) );
	page.tree.Set( page.texts[1], WithText( Props( Align::ToTop ), U"one\ntwo" ) );
	page.tree.Update();
	EXPECT_EQ( page.tree.laidOut, ( Names{ "list", "content", "row1", "text1" } ) );
	EXPECT_EQ( page.tree.placed, ( Names{ "content", "row1", "text1", "row2", "row3" } ) );
	EXPECT_EQ( page.tree.measuredTexts, 1 );
	EXPECT_EQ( page.rows[2]->rect, Rect( 0, 75, 400, 25 ) );
	EXPECT_EQ( page.content->rect.height, 125 );
}

TEST( UiPartialLayout, ScrollingDoesNotTouchTheContent )
{
	Page page;
	page.tree.Set( page.content, Props( Align::ToTop, 0, -30 ) );
	page.tree.Update();
	EXPECT_EQ( page.tree.laidOut, Names{ "list" } );
	EXPECT_EQ( page.tree.placed, Names{ "content" } );
	EXPECT_EQ( page.content->rect, Rect( 0, -30, 400, 100 ) );
}

TEST( UiPartialLayout, AFixedTextDoesNotAffectItsParent )
{
	Page page;
	TestNode* box = page.tree.Add( page.footer, "fixed", Kind::Text, WithText( Props( Align::TopLeft, 0, 0, 50, 20 ), U"abc" ) );
	page.tree.Update();
	page.tree.Set( box, WithText( Props( Align::TopLeft, 0, 0, 50, 20 ), U"abcdefgh" ) );
	page.tree.Update();
	EXPECT_EQ( page.tree.laidOut, Names{ "fixed" } );
	EXPECT_EQ( box->text.lines.size(), 2u );
}

TEST( UiPartialLayout, OnlyTheHeightChangedTextIsNotMeasured )
{
	Page page;
	page.tree.SetScreen( 400, 200, 1 );
	page.tree.Update();
	EXPECT_EQ( page.tree.laidOut, ( Names{ "root", "list" } ) );
	EXPECT_EQ( page.tree.measuredTexts, 0 );
}

TEST( UiPartialLayout, ANewScaleLaysOutEverything )
{
	Page page;
	page.tree.SetScreen( 800, 600, 2 );
	page.tree.Update();
	EXPECT_EQ( page.tree.laidOut.size(), 15u );
	EXPECT_EQ( page.rows[2]->rect, Rect( 0, 100, 800, 50 ) );
}

TEST( UiPartialLayout, ChangesInAHiddenControlWaitUntilItShows )
{
	Page page;
	const Tr2UiLayoutProps shown = page.rows[1]->layout.props;
	Tr2UiLayoutProps hidden = shown;
	hidden.display = false;
	page.tree.Set( page.rows[1], hidden );
	page.tree.Update();
	EXPECT_EQ( page.rows[2]->rect.y, 25 );

	page.tree.Set( page.texts[1], WithText( Props( Align::ToTop ), U"one\ntwo" ) );
	page.tree.Update();
	EXPECT_EQ( page.tree.measuredTexts, 0 );

	page.tree.Set( page.rows[1], shown );
	page.tree.Update();
	EXPECT_EQ( page.rows[1]->rect, Rect( 0, 25, 400, 50 ) );
	EXPECT_EQ( page.texts[1]->rect, Rect( 0, 0, 400, 50 ) );
	EXPECT_EQ( page.rows[2]->rect.y, 75 );
}

// Random changes to a random tree: laying out only what changed has to give the same as laying out
// everything.
TEST( UiPartialLayout, GivesTheSameAsLayingOutEverything )
{
	const Align aligns[] = {
		Align::NoAlign, Align::TopLeft, Align::TopRight, Align::BottomRight, Align::CenterLeft, Align::Center, Align::CenterPreserveAspect, Align::ToLeft, Align::ToTop, Align::ToRight, Align::ToBottom, Align::ToAll, Align::ToLeftProp, Align::ToTopProp, Align::ToTopNoPush, Align::ToRightNoPush, Align::HorizontallyCentered, Align::VerticallyCentered, Align::ToTop, Align::ToTop, Align::ToLeft
	};
	uint32_t seed = 1;
	const auto random = [&seed]( uint32_t count ) {
		seed = seed * 1664525u + 1013904223u;
		return ( seed >> 8 ) % count;
	};
	const auto randomProps = [&]( Kind kind ) {
		Tr2UiLayoutProps props;
		props.align = aligns[random( sizeof( aligns ) / sizeof( aligns[0] ) )];
		const bool share = props.align == Align::ToLeftProp || props.align == Align::ToTopProp;
		props.width = share ? 0.3f : static_cast<float>( random( 3 ) * 45 );
		props.height = share ? 0.4f : static_cast<float>( random( 3 ) * 35 );
		props.top = share ? 0.0f : static_cast<float>( random( 3 ) );
		props.padding.left = static_cast<float>( random( 4 ) );
		props.padding.bottom = static_cast<float>( random( 4 ) );
		props.display = random( 6 ) != 0;
		if( random( 5 ) == 0 )
		{
			props.minMax.minHeight = 30.0f;
		}
		if( random( 5 ) == 0 )
		{
			props.minMax.maxWidth = 60.0f;
		}
		if( kind == Kind::Text )
		{
			props.text = MakeText( std::u32string( random( 30 ), U'a' ) + U" word \u6b22\u8fce", 10.0f );
		}
		return props;
	};

	for( int round = 0; round < 200; ++round )
	{
		TestTree tree( 500, 400, 1.25f );
		std::vector<TestNode*> containers{ tree.GetRoot() };
		std::vector<TestNode*> nodes;
		for( int i = 0; i < 25; ++i )
		{
			const Kind kind = random( 3 ) == 0 ? Kind::Text : random( 2 ) ? Kind::AutoSize :
																			Kind::Push;
			TestNode* node = tree.Add( containers[random( static_cast<uint32_t>( containers.size() ) )], std::to_string( i ), kind, randomProps( kind ) );
			nodes.push_back( node );
			if( kind != Kind::Text )
			{
				containers.push_back( node );
			}
		}
		tree.Update();

		for( int step = 0; step < 20; ++step )
		{
			for( uint32_t changes = 1 + random( 3 ); changes; --changes )
			{
				TestNode* node = nodes[random( static_cast<uint32_t>( nodes.size() ) )];
				tree.Set( node, randomProps( node->layout.kind ) );
			}
			tree.Update();

			std::vector<Tr2UiLayoutResult> rects;
			std::vector<size_t> lines;
			std::vector<TestNode*> visible;
			std::function<void( TestNode& )> collect = [&]( TestNode& node ) {
				if( !node.layout.props.display )
				{
					return;
				}
				EXPECT_FALSE( node.layout.dirty );
				visible.push_back( &node );
				rects.push_back( node.rect );
				lines.push_back( node.text.lines.size() );
				for( const auto& child : node.children )
				{
					collect( *child );
				}
			};
			collect( *tree.GetRoot() );

			// Go through another scale and back, which throws away everything that was kept.
			tree.SetScreen( 900, 700, 2.0f );
			tree.Update();
			tree.SetScreen( 500, 400, 1.25f );
			tree.Update();
			for( size_t i = 0; i < visible.size(); ++i )
			{
				ASSERT_EQ( visible[i]->rect, rects[i] ) << "round " << round << " step " << step << " node " << visible[i]->name;
				ASSERT_EQ( visible[i]->text.lines.size(), lines[i] ) << "round " << round << " step " << step << " node " << visible[i]->name;
			}
		}
	}
}
