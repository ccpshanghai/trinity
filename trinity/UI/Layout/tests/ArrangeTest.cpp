// Copyright © 2026 CCP ehf.

#include <cmath>

#include <gtest/gtest.h>

#include "TestTree.h"

namespace
{

// Places children in a box and returns their rectangles.
std::vector<Tr2UiLayoutResult> Arrange( float width, float height, const std::vector<Tr2UiLayoutProps>& children, float scale = 1.0f )
{
	std::vector<Tr2UiLayoutComponent> components( children.size() );
	std::vector<Tr2UiArrangeItem> items( children.size() );
	for( size_t i = 0; i < children.size(); ++i )
	{
		Tr2UiSetLayout( components[i], Tr2UiLayoutKind::Push, children[i] );
		items[i].layout = &components[i];
	}
	Tr2UiArrangeChildren( width, height, scale, items.data(), items.size() );

	std::vector<Tr2UiLayoutResult> rects;
	for( const Tr2UiArrangeItem& item : items )
	{
		rects.push_back( item.rect );
	}
	return rects;
}

Tr2UiLayoutResult ArrangeOne( float width, float height, const Tr2UiLayoutProps& child, float scale = 1.0f )
{
	return Arrange( width, height, { child }, scale )[0];
}

}

TEST( UiArrange, CornersEdgesAndCentre )
{
	// A 40 x 20 child with an offset of 5, 3 in a 200 x 100 parent.
	const struct
	{
		Tr2UiAlign align;
		float x;
		float y;
	} cases[] = {
		{ Tr2UiAlign::TopLeft, 5, 3 },
		{ Tr2UiAlign::TopRight, 155, 3 },
		{ Tr2UiAlign::BottomRight, 155, 77 },
		{ Tr2UiAlign::BottomLeft, 5, 77 },
		{ Tr2UiAlign::CenterLeft, 5, 43 },
		{ Tr2UiAlign::CenterRight, 155, 43 },
		{ Tr2UiAlign::CenterTop, 85, 3 },
		{ Tr2UiAlign::CenterBottom, 85, 77 },
		{ Tr2UiAlign::Center, 85, 43 },
	};
	for( const auto& c : cases )
	{
		EXPECT_EQ( ArrangeOne( 200, 100, Props( c.align, 5, 3, 40, 20 ) ), Rect( c.x, c.y, 40, 20 ) ) << "align " << int( c.align );
	}
}

TEST( UiArrange, CornersIncludePaddingInTheSize )
{
	const auto padded = []( Tr2UiAlign align ) {
		return ArrangeOne( 200, 100, Pad( Props( align, 0, 0, 40, 20 ), 1, 2, 3, 4 ) );
	};
	EXPECT_EQ( padded( Tr2UiAlign::TopLeft ), Rect( 1, 2, 36, 14 ) );
	EXPECT_EQ( padded( Tr2UiAlign::BottomRight ), Rect( 161, 82, 36, 14 ) );
	EXPECT_EQ( padded( Tr2UiAlign::Center ), Rect( 81, 42, 36, 14 ) );
}

TEST( UiArrange, CornersIgnorePushing )
{
	const auto rects = Arrange( 200, 100, { Props( Tr2UiAlign::ToTop, 0, 0, 0, 30 ), Props( Tr2UiAlign::TopLeft, 0, 0, 10, 10 ) } );
	EXPECT_EQ( rects[1], Rect( 0, 0, 10, 10 ) );
}

TEST( UiArrange, PushTakesStripsOffTheFreeArea )
{
	const auto rects = Arrange( 200, 100, {
											  Props( Tr2UiAlign::ToTop, 0, 0, 0, 10 ),
											  Props( Tr2UiAlign::ToLeft, 0, 0, 30, 0 ),
											  Props( Tr2UiAlign::ToBottom, 0, 0, 0, 20 ),
											  Props( Tr2UiAlign::ToRight, 0, 0, 40, 0 ),
											  Props( Tr2UiAlign::ToAll ),
										  } );
	EXPECT_EQ( rects[0], Rect( 0, 0, 200, 10 ) );
	EXPECT_EQ( rects[1], Rect( 0, 10, 30, 90 ) );
	EXPECT_EQ( rects[2], Rect( 30, 80, 170, 20 ) );
	EXPECT_EQ( rects[3], Rect( 160, 10, 40, 70 ) );
	EXPECT_EQ( rects[4], Rect( 30, 10, 130, 70 ) );
}

TEST( UiArrange, PushCountsOffsetAndPadding )
{
	// left moves a ToTop child without making it narrower.
	EXPECT_EQ( ArrangeOne( 200, 100, Pad( Props( Tr2UiAlign::ToTop, 7, 5, 0, 10 ), 1, 2, 3, 4 ) ), Rect( 8, 7, 196, 10 ) );

	const Tr2UiLayoutProps rest = Props( Tr2UiAlign::ToAll );
	EXPECT_EQ( Arrange( 200, 100, { Pad( Props( Tr2UiAlign::ToTop, 0, 5, 0, 10 ), 1, 2, 3, 4 ), rest } )[1], Rect( 0, 21, 200, 79 ) );
	EXPECT_EQ( Arrange( 200, 100, { Pad( Props( Tr2UiAlign::ToLeft, 5, 0, 10, 0 ), 1, 2, 3, 4 ), rest } )[1], Rect( 19, 0, 181, 100 ) );

	const auto right = Arrange( 200, 100, { Pad( Props( Tr2UiAlign::ToRight, 5, 0, 10, 0 ), 1, 2, 3, 4 ), rest } );
	EXPECT_EQ( right[0], Rect( 182, 2, 10, 94 ) );
	EXPECT_EQ( right[1], Rect( 0, 0, 181, 100 ) );

	const auto bottom = Arrange( 200, 100, { Pad( Props( Tr2UiAlign::ToBottom, 0, 5, 0, 10 ), 1, 2, 3, 4 ), rest } );
	EXPECT_EQ( bottom[0], Rect( 1, 81, 196, 10 ) );
	EXPECT_EQ( bottom[1], Rect( 0, 0, 200, 79 ) );
}

TEST( UiArrange, ToAllTakesSizeAsMargins )
{
	EXPECT_EQ( ArrangeOne( 200, 100, Pad( Props( Tr2UiAlign::ToAll, 5, 6, 7, 8 ), 1, 2, 3, 4 ) ), Rect( 6, 8, 184, 80 ) );
}

TEST( UiArrange, NoPushLeavesTheFreeAreaAlone )
{
	const auto rects = Arrange( 200, 100, {
											  Props( Tr2UiAlign::ToTop, 0, 0, 0, 10 ),
											  Props( Tr2UiAlign::ToLeftNoPush, 0, 0, 30, 0 ),
											  Props( Tr2UiAlign::ToTopNoPush, 0, 0, 0, 20 ),
											  Props( Tr2UiAlign::ToRightNoPush, 0, 0, 40, 0 ),
											  Props( Tr2UiAlign::ToBottomNoPush, 0, 0, 0, 15 ),
											  Props( Tr2UiAlign::ToAll ),
										  } );
	EXPECT_EQ( rects[1], Rect( 0, 10, 30, 90 ) );
	EXPECT_EQ( rects[2], Rect( 0, 10, 200, 20 ) );
	EXPECT_EQ( rects[3], Rect( 160, 10, 40, 90 ) );
	EXPECT_EQ( rects[4], Rect( 0, 85, 200, 15 ) );
	EXPECT_EQ( rects[5], Rect( 0, 10, 200, 90 ) );
}

TEST( UiArrange, ProportionalIsAShareOfTheWholeParent )
{
	const auto rects = Arrange( 200, 100, {
											  Props( Tr2UiAlign::ToLeftProp, 0, 0, 0.25f, 0 ),
											  Props( Tr2UiAlign::ToRightProp, 0.1f, 0, 0.25f, 0 ),
											  Props( Tr2UiAlign::ToTopProp, 0, 0, 0, 0.5f ),
											  Props( Tr2UiAlign::ToBottomProp, 0, 0.1f, 0, 0.2f ),
											  Props( Tr2UiAlign::ToAll ),
										  } );
	EXPECT_EQ( rects[0], Rect( 0, 0, 50, 100 ) );
	EXPECT_EQ( rects[1], Rect( 130, 0, 50, 100 ) );
	EXPECT_EQ( rects[2], Rect( 50, 0, 80, 50 ) );
	EXPECT_EQ( rects[3], Rect( 50, 70, 80, 20 ) );
	EXPECT_EQ( rects[4], Rect( 50, 50, 80, 20 ) );
}

TEST( UiArrange, ProportionalIncludesPaddingInTheSize )
{
	const auto rects = Arrange( 200, 100, { Pad( Props( Tr2UiAlign::ToLeftProp, 0, 0, 0.5f, 0 ), 10, 0, 20, 0 ), Pad( Props( Tr2UiAlign::ToRightProp, 0, 0, 0.5f, 0 ), 10, 0, 20, 0 ) } );
	EXPECT_EQ( rects[0], Rect( 10, 0, 70, 100 ) );
	EXPECT_EQ( rects[1], Rect( 110, 0, 70, 100 ) );
}

TEST( UiArrange, CenteredInTheFreeArea )
{
	const auto rects = Arrange( 200, 100, {
											  Props( Tr2UiAlign::ToLeft, 0, 0, 100, 0 ),
											  Props( Tr2UiAlign::HorizontallyCentered, 0, 0, 20, 0 ),
											  Props( Tr2UiAlign::HorizontallyCentered, 0, 0, 0.5f, 0 ),
											  Props( Tr2UiAlign::HorizontallyCentered, -1, 0, 20, 0 ),
											  Props( Tr2UiAlign::HorizontallyCentered, 1, 0, 20, 0 ),
											  Props( Tr2UiAlign::VerticallyCentered, 0, 0, 0, 40 ),
										  } );
	EXPECT_EQ( rects[1], Rect( 140, 0, 20, 100 ) );
	EXPECT_EQ( rects[2], Rect( 125, 0, 50, 100 ) );
	EXPECT_EQ( rects[3], Rect( 100, 0, 20, 100 ) );
	EXPECT_EQ( rects[4], Rect( 180, 0, 20, 100 ) );
	EXPECT_EQ( rects[5], Rect( 100, 30, 100, 40 ) );
}

TEST( UiArrange, PreserveAspectFitsOrCovers )
{
	Tr2UiLayoutProps props = Props( Tr2UiAlign::CenterPreserveAspect );
	props.aspectRatio = 1.5f;
	EXPECT_EQ( ArrangeOne( 200, 100, props ), Rect( 25, 0, 150, 100 ) );
	EXPECT_EQ( ArrangeOne( 150, 200, props ), Rect( 0, 50, 150, 100 ) );
	EXPECT_EQ( ArrangeOne( 200, 100, Pad( props, 0, 20, 20, 0 ) ), Rect( 30, 20, 120, 80 ) );

	props.align = Tr2UiAlign::CenterPreserveAspectClip;
	EXPECT_EQ( ArrangeOne( 150, 80, props ), Rect( 0, -10, 150, 100 ) );
	EXPECT_EQ( ArrangeOne( 120, 100, props ), Rect( -15, 0, 150, 100 ) );
}

TEST( UiArrange, MinAndMaxLimitTheControlsOwnSize )
{
	Tr2UiLayoutProps props = Props( Tr2UiAlign::TopLeft, 0, 0, 40, 20 );
	props.minMax.minWidth = 60;
	props.minMax.maxHeight = 10;
	EXPECT_EQ( ArrangeOne( 200, 100, props ), Rect( 0, 0, 60, 10 ) );

	props = Props( Tr2UiAlign::ToLeftProp, 0, 0, 0.5f, 0 );
	props.minMax.maxWidth = 30;
	EXPECT_EQ( ArrangeOne( 200, 100, props ), Rect( 0, 0, 30, 100 ) );

	// The stretched side is as big as the parent whatever the limits say.
	props = Props( Tr2UiAlign::ToTop, 0, 0, 0, 20 );
	props.minMax.maxWidth = 30;
	props.minMax.minHeight = 25;
	EXPECT_EQ( ArrangeOne( 200, 100, props ), Rect( 0, 0, 200, 25 ) );

	props = Props( Tr2UiAlign::TopLeft, 0, 0, 40, 20 );
	props.minMax.minWidth = 60;
	props.minMax.maxWidth = 50;
	EXPECT_EQ( ArrangeOne( 200, 100, props ).width, 50 );
}

TEST( UiArrange, SizesAreNeverNegative )
{
	EXPECT_EQ( ArrangeOne( 10, 10, Pad( Props( Tr2UiAlign::ToAll ), 8, 8, 8, 8 ) ), Rect( 8, 8, 0, 0 ) );
	EXPECT_EQ( ArrangeOne( 10, 10, Pad( Props( Tr2UiAlign::TopLeft, 0, 0, 4, 4 ), 8, 8, 8, 8 ) ), Rect( 8, 8, 0, 0 ) );

	// What does not fit goes past the end of the parent.
	const auto rects = Arrange( 10, 10, { Props( Tr2UiAlign::ToTop, 0, 0, 0, 8 ), Props( Tr2UiAlign::ToTop, 0, 0, 0, 8 ), Props( Tr2UiAlign::ToAll ) } );
	EXPECT_EQ( rects[1], Rect( 0, 8, 10, 8 ) );
	EXPECT_EQ( rects[2], Rect( 0, 16, 10, 0 ) );
}

TEST( UiArrange, HiddenAndForeignChildrenTakeNoSpace )
{
	Tr2UiLayoutProps strip = Props( Tr2UiAlign::ToTop, 0, 0, 0, 10 );
	Tr2UiLayoutProps hidden = strip;
	hidden.display = false;

	Tr2UiLayoutComponent components[3];
	Tr2UiSetLayout( components[0], Tr2UiLayoutKind::Push, hidden );
	Tr2UiSetLayout( components[1], Tr2UiLayoutKind::None, strip );
	Tr2UiSetLayout( components[2], Tr2UiLayoutKind::Push, strip );
	Tr2UiArrangeItem items[3];
	for( int i = 0; i < 3; ++i )
	{
		items[i].layout = &components[i];
		items[i].rect = Rect( 1, 2, 3, 4 );
	}
	Tr2UiArrangeChildren( 200, 100, 1, items, 3 );
	EXPECT_EQ( items[0].rect, Rect( 1, 2, 3, 4 ) );
	EXPECT_EQ( items[1].rect, Rect( 1, 2, 3, 4 ) );
	EXPECT_EQ( items[2].rect, Rect( 0, 0, 200, 10 ) );
}

TEST( UiArrange, NoAlignKeepsItsPosition )
{
	Tr2UiLayoutComponent component;
	Tr2UiSetLayout( component, Tr2UiLayoutKind::Push, Props( Tr2UiAlign::NoAlign, 5, 5, 40, 20 ) );
	Tr2UiArrangeItem item;
	item.layout = &component;
	item.rect = Rect( 70, 80, 0, 0 );
	Tr2UiArrangeChildren( 200, 100, 2, &item, 1 );
	EXPECT_EQ( item.rect, Rect( 70, 80, 80, 40 ) );
}

TEST( UiRounding, HalvesGoUp )
{
	EXPECT_EQ( Tr2UiToPixels( 1, 1.5f ), 2 );
	EXPECT_EQ( Tr2UiToPixels( 3, 1.5f ), 5 );
	EXPECT_EQ( Tr2UiToPixels( -1, 1.5f ), -1 );
	EXPECT_EQ( Tr2UiToPixels( 10, 1.25f ), 13 );
	EXPECT_EQ( Tr2UiToPixels( 10, 1.24f ), 12 );
}

TEST( UiRounding, RowsAreAllTheSameHeightAndTouch )
{
	// 33 units are 41.25 pixels.
	const std::vector<Tr2UiLayoutProps> rows( 100, Props( Tr2UiAlign::ToTop, 0, 0, 0, 33 ) );
	const auto rects = Arrange( 200, 10000, rows, 1.25f );
	for( size_t i = 0; i < rects.size(); ++i )
	{
		ASSERT_EQ( rects[i], Rect( 0, 41.0f * i, 200, 41 ) );
	}
}

TEST( UiRounding, EverythingIsWholePixels )
{
	for( float scale : { 0.75f, 1.0f, 1.1f, 1.333f, 1.5f, 2.625f, 3.0f } )
	{
		for( int align = -1; align <= 30; ++align )
		{
			Tr2UiLayoutProps props = Pad( Props( Tr2UiAlign( align ), 0.3f, 0.7f, 33.3f, 17.7f ), 1.1f, 2.3f, 3.7f, 4.9f );
			props.aspectRatio = 1.7f;
			const auto rects = Arrange( 401, 203, { Props( Tr2UiAlign::ToLeft, 0, 0, 7.7f, 0 ), props }, scale );
			for( float value : { rects[1].x, rects[1].y, rects[1].width, rects[1].height } )
			{
				ASSERT_EQ( value, std::floor( value ) ) << "align " << align << " scale " << scale;
			}
		}
	}
}

TEST( UiRounding, SharesNeverAddUpToMoreThanTheParent )
{
	const Tr2UiLayoutProps third = Props( Tr2UiAlign::ToLeftProp, 0, 0, 1.0f / 3.0f, 0 );
	for( int width = 1; width < 2000; ++width )
	{
		const auto rects = Arrange( static_cast<float>( width ), 10, { third, third, third } );
		const float used = rects[2].x + rects[2].width;
		ASSERT_LE( used, width );
		ASSERT_GT( used, width - 3 );
	}
	// 0.7 is stored as a little less than 0.7.
	EXPECT_EQ( ArrangeOne( 10, 10, Props( Tr2UiAlign::ToLeftProp, 0, 0, 0.7f, 0 ) ).width, 7 );
}

TEST( UiRounding, ALineOneUnitWideStaysVisible )
{
	EXPECT_EQ( ArrangeOne( 200, 100, Props( Tr2UiAlign::ToTop, 0, 0, 0, 1 ), 0.75f ).height, 1 );
	EXPECT_EQ( ArrangeOne( 200, 100, Props( Tr2UiAlign::ToTop, 0, 0, 0, 1 ), 0.5f ).height, 1 );
}
