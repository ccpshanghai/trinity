// Copyright © 2026 CCP ehf.

#pragma once

#ifndef Tr2UiLayout_h
#define Tr2UiLayout_h

#include <cstddef>
#include <cstdint>
#include <limits>

#include "Tr2UiText.h"

// The data and the arithmetic of UI layout. It knows nothing about the objects it lays out: the
// owner of the tree walks it, keeps one Tr2UiLayoutComponent per control, and calls the functions
// below with the numbers. See "Laying out a tree" further down for the order of the calls.
//
// Units. What code sets (Tr2UiLayoutProps) is in UI units. What the layout works out
// (Tr2UiLayoutResult, the desired size) is in pixels, relative to the parent's top left corner.
// The DPI scale is the number of pixels in one UI unit.
//
// Rounding. Every length becomes a whole number of pixels by itself, with Tr2UiToPixels, before it
// is added to anything; from there on the layout only adds and subtracts whole numbers. So
// - controls that touch in UI units touch in pixels, with no gap and no overlap;
// - the size of a control never depends on where it is, so moving it cannot change its size, and
//   rows of the same height have the same height on screen;
// - a container that takes its size from its children is exactly as big as they are.
// The price is that a long row of children can end up some pixels longer or shorter than its
// length in UI units times the scale. Three things are not lengths and round their own way: a share
// of the parent and the space left of a centred control round down, and text rounds up.

// "Not set", for the size limits and the cached sizes.
constexpr float TR2UI_UNSET = std::numeric_limits<float>::quiet_NaN();

// How a control is placed in its parent. The numbers are the ones Python uses.
//
// Children are placed in order. The parent starts with all of its area free; the ones that push
// take a strip off one side of it, and what comes later gets the rest.
enum class Tr2UiAlign : int8_t
{
	// Only the size is worked out. Whoever set the control's position keeps it.
	NoAlign = -1,

	// At a corner, the middle of an edge, or the centre of the whole parent; pushing does not matter.
	// left and top move the control away from the edge it is at, or right and down from the middle.
	TopLeft = 0,
	TopRight = 1,
	BottomRight = 2,
	BottomLeft = 3,
	CenterLeft = 9,
	CenterRight = 10,
	CenterTop = 11,
	CenterBottom = 12,
	Center = 13,

	// As big as fits in the whole parent (or, Clip, as small as covers it) with the given aspect ratio.
	CenterPreserveAspect = 15,
	CenterPreserveAspectClip = 16,

	// Against one side of the free area, filling it in the other direction. Pushes.
	ToLeft = 4,
	ToTop = 5,
	ToRight = 6,
	ToBottom = 7,

	// Fills the free area. Here width and height are margins on the right and bottom.
	ToAll = 8,

	// Like ToLeft and the others, but the size and the offset in that direction are shares (0 to 1)
	// of the whole parent.
	ToLeftProp = 20,
	ToTopProp = 21,
	ToRightProp = 22,
	ToBottomProp = 23,

	// Like ToLeft and the others, but does not push.
	ToLeftNoPush = 25,
	ToTopNoPush = 26,
	ToRightNoPush = 27,
	ToBottomNoPush = 28,

	// In the middle of the free area in one direction, filling it in the other. A size below 1 is a
	// share of the free area. left (or top) moves it from the middle: -1 is all the way to the near
	// side, 1 to the far side.
	HorizontallyCentered = 29,
	VerticallyCentered = 30,
};

struct Tr2UiEdges
{
	float left = 0.0f;
	float top = 0.0f;
	float right = 0.0f;
	float bottom = 0.0f;
};

// Limits on the size a control has by itself. A side that is stretched to fill the parent ignores
// them. If they contradict each other, the maximum wins.
struct Tr2UiSizeRange
{
	float minWidth = TR2UI_UNSET;
	float minHeight = TR2UI_UNSET;
	float maxWidth = TR2UI_UNSET;
	float maxHeight = TR2UI_UNSET;
};

// What code sets on a control. Padding is outside the control: it keeps the control away from what
// is around it. For the corner, edge, centre and proportional alignments, width and height include it.
struct Tr2UiLayoutProps
{
	float left = 0.0f;
	float top = 0.0f;
	float width = 0.0f;
	float height = 0.0f;
	Tr2UiEdges padding;
	Tr2UiSizeRange minMax;
	float aspectRatio = 1.0f; // width / height, for the PreserveAspect alignments
	Tr2UiAlign align = Tr2UiAlign::TopLeft;
	bool display = true; // a hidden control takes no space
	Tr2UiTextRef text; // for Tr2UiLayoutKind::Text
};

enum class Tr2UiLayoutKind : uint8_t
{
	None, // not laid out here; skipped
	Push, // a container that places its children by their alignment, or a control without children
	AutoSize, // the same, but takes its size from its children
	Flow, // not implemented; the same as Push
	Grid, // not implemented; the same as Push
	Text, // width or height 0 means as big as the text
};

enum class Tr2UiAxisAlign : uint8_t
{
	Start,
	Center,
	End,
};

// Tr2UiArrangeProps::alignMode: count the children that are aligned like the first one.
constexpr int8_t TR2UI_ALIGN_MODE_FIRST_CHILD = -128;

// How a container places its children.
struct Tr2UiArrangeProps
{
	// For Flow and Grid, which are not implemented. Ignored.
	float spacingX = 0.0f;
	float spacingY = 0.0f;
	uint16_t columns = 0;
	uint16_t rows = 0;
	Tr2UiAxisAlign contentAlign = Tr2UiAxisAlign::Start;
	Tr2UiAxisAlign crossAlign = Tr2UiAxisAlign::Start;

	// For AutoSize: a Tr2UiAlign. Only children with this alignment count towards the size.
	int8_t alignMode = TR2UI_ALIGN_MODE_FIRST_CHILD;

	uint8_t autoHeight : 1; // for Flow. Ignored.
	uint8_t autoSizeEnabled : 1; // for AutoSize; when off, width and height are used as for Push

	Tr2UiArrangeProps() :
		autoHeight( 0 ),
		autoSizeEnabled( 1 )
	{
	}
};

enum Tr2UiAxes : uint8_t
{
	TR2UI_AXIS_NONE = 0,
	TR2UI_AXIS_X = 1,
	TR2UI_AXIS_Y = 2,
};

// What the layout keeps for a control.
struct Tr2UiLayoutComponent
{
	Tr2UiLayoutKind kind = Tr2UiLayoutKind::None;
	bool dirty = true; // the inside has to be laid out again
	uint8_t contentAxes = TR2UI_AXIS_NONE; // Tr2UiAxes in which the size comes from the content

	// The size of the content, without padding and limits. Unset if not known. The width does not
	// depend on anything outside the control; the height is the one for measuredForWidth.
	float desiredWidth = TR2UI_UNSET;
	float desiredHeight = TR2UI_UNSET;
	float measuredForWidth = TR2UI_UNSET;

	Tr2UiLayoutProps props;
};

struct Tr2UiLayoutResult
{
	float x = 0.0f;
	float y = 0.0f;
	float width = 0.0f;
	float height = 0.0f;

	bool operator==( const Tr2UiLayoutResult& other ) const
	{
		return x == other.x && y == other.y && width == other.width && height == other.height;
	}
	bool operator!=( const Tr2UiLayoutResult& other ) const
	{
		return !( *this == other );
	}
};

static_assert( sizeof( void* ) != 8 || sizeof( Tr2UiLayoutProps ) == 64, "Every control has two of these" );
static_assert( sizeof( void* ) != 8 || sizeof( Tr2UiLayoutComponent ) == 80, "Every control has one of these" );
static_assert( sizeof( Tr2UiArrangeProps ) == 16, "Every container has two of these" );

// A length in UI units as whole pixels, halves up.
float Tr2UiToPixels( float length, float scale );


// ---------------------------------------------------------------------------------------------
// What a change affects
// ---------------------------------------------------------------------------------------------
//
// A change goes up from the control to the nearest container whose size does not depend on what is
// in it, and only that container is laid out again:
//
//   change = Tr2UiSetLayout( control, ... )
//   Tr2UiUpdateContentAxes( control, ... )
//   if change has TR2UI_CHANGE_CONTENT: invalidate the control
//   if change has TR2UI_CHANGE_BOX: invalidate its parent
//   children added, removed or reordered, Tr2UiArrangeProps changed: invalidate the container
//   the DPI scale changed: invalidate everything
//
//   invalidate( control ):
//     while Tr2UiInvalidate( control, ... ) and control has a parent: control = parent
//     remember control as one to start laying out from

enum Tr2UiLayoutChange : uint8_t
{
	TR2UI_CHANGE_NONE = 0,
	TR2UI_CHANGE_BOX = 1, // the control's place or size in its parent
	TR2UI_CHANGE_CONTENT = 2, // the inside of the control
};

// Sets the kind and the props. Returns the Tr2UiLayoutChange flags.
uint8_t Tr2UiSetLayout( Tr2UiLayoutComponent& component, Tr2UiLayoutKind kind, const Tr2UiLayoutProps& props );

// Works out contentAxes again, which depends on the props, the arrange props and the first child
// (null if there is none).
void Tr2UiUpdateContentAxes( Tr2UiLayoutComponent& component, const Tr2UiArrangeProps& arrange, const Tr2UiLayoutComponent* firstChild );

// Marks the inside of a control as changed. Returns whether that can change the size of the control,
// so that its parent has to be invalidated as well.
bool Tr2UiInvalidate( Tr2UiLayoutComponent& component, const Tr2UiArrangeProps& arrange, const Tr2UiLayoutComponent* firstChild );


// ---------------------------------------------------------------------------------------------
// Laying out a tree
// ---------------------------------------------------------------------------------------------
//
// Widths come first, because the height of text depends on its width.
//
//   layOut( control ), whose own size is known:
//     dirty = false
//     text: Tr2UiLayoutText for its width, unless measuredForWidth is that width already;
//       store desiredHeight and measuredForWidth
//     container:
//       measureWidth( child ) for every child
//       Tr2UiArrangeWidths
//       measureHeight( child, its new width ) for every child
//       Tr2UiArrangeHeights
//       layOut( child ) for every displayed child for which Tr2UiNeedsLayout
//
//   measureWidth( control ), if Tr2UiNeedsWidth:
//     text: Tr2UiLayoutText without a limit, not into the lines that are drawn
//     container: measureWidth( child ) for every child, then Tr2UiMeasureContentWidth
//     store desiredWidth
//
//   measureHeight( control, width ), if Tr2UiNeedsHeight:
//     text: Tr2UiLayoutText for that width
//     container: as in layOut up to the heights of the children, then Tr2UiMeasureContentHeight
//     store desiredHeight and measuredForWidth
//
// Start from the remembered containers that are still dirty, the ones nearest the root first.

struct Tr2UiArrangeItem
{
	const Tr2UiLayoutComponent* layout = nullptr;
	Tr2UiLayoutResult rect; // in: the present one, which is what a skipped child keeps
};

// Whether the control has to be measured before its parent can place it.
bool Tr2UiNeedsWidth( const Tr2UiLayoutComponent& component );
bool Tr2UiNeedsHeight( const Tr2UiLayoutComponent& component, float width );

// The desired size of a container from its children, all of them and in order. The widths need the
// children's desired widths, the heights their desired heights.
float Tr2UiMeasureContentWidth( const Tr2UiArrangeProps& arrange, float scale, const Tr2UiArrangeItem* items, size_t count );
float Tr2UiMeasureContentHeight( const Tr2UiArrangeProps& arrange, float scale, const Tr2UiArrangeItem* items, size_t count );

// Places the children of a container of the given size in pixels, first x and width, then y and height.
void Tr2UiArrangeWidths( float containerWidth, float scale, Tr2UiArrangeItem* items, size_t count );
void Tr2UiArrangeHeights( float containerWidth, float containerHeight, float scale, Tr2UiArrangeItem* items, size_t count );

// Both of the above, for children whose heights are known already.
void Tr2UiArrangeChildren( float containerWidth, float containerHeight, float scale, Tr2UiArrangeItem* items, size_t count );

// Whether the inside of a control has to be laid out again after its parent placed it. False for a
// control that only moved.
bool Tr2UiNeedsLayout( const Tr2UiLayoutComponent& component, const Tr2UiLayoutResult& before, const Tr2UiLayoutResult& after );

#endif // Tr2UiLayout_h
