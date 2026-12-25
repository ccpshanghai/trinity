// Copyright © 2026 CCP ehf.

#include "Tr2UiLayout.h"

#include <algorithm>
#include <cmath>

namespace
{

enum class Axis
{
	X,
	Y,
};

// What an alignment means in one direction.
enum class Role
{
	Unplaced,
	Near, // left or top of the whole parent
	Middle,
	Far,
	SideNear, // left or top of the free area
	SideFar,
	PushNear, // the same, and takes the space
	PushFar,
	ShareNear, // the same, sized as a share of the parent
	ShareFar,
	Balance, // around the middle of the free area
	Stretch,
	Fill,
	Aspect,
};

Role GetRole( Tr2UiAlign align, Axis axis )
{
	const bool x = axis == Axis::X;
	switch( align )
	{
	case Tr2UiAlign::NoAlign:
		return Role::Unplaced;
	case Tr2UiAlign::TopLeft:
		return Role::Near;
	case Tr2UiAlign::TopRight:
		return x ? Role::Far : Role::Near;
	case Tr2UiAlign::BottomRight:
		return Role::Far;
	case Tr2UiAlign::BottomLeft:
		return x ? Role::Near : Role::Far;
	case Tr2UiAlign::CenterLeft:
		return x ? Role::Near : Role::Middle;
	case Tr2UiAlign::CenterRight:
		return x ? Role::Far : Role::Middle;
	case Tr2UiAlign::CenterTop:
		return x ? Role::Middle : Role::Near;
	case Tr2UiAlign::CenterBottom:
		return x ? Role::Middle : Role::Far;
	case Tr2UiAlign::Center:
		return Role::Middle;
	case Tr2UiAlign::CenterPreserveAspect:
	case Tr2UiAlign::CenterPreserveAspectClip:
		return Role::Aspect;
	case Tr2UiAlign::ToLeft:
		return x ? Role::PushNear : Role::Stretch;
	case Tr2UiAlign::ToTop:
		return x ? Role::Stretch : Role::PushNear;
	case Tr2UiAlign::ToRight:
		return x ? Role::PushFar : Role::Stretch;
	case Tr2UiAlign::ToBottom:
		return x ? Role::Stretch : Role::PushFar;
	case Tr2UiAlign::ToAll:
		return Role::Fill;
	case Tr2UiAlign::ToLeftProp:
		return x ? Role::ShareNear : Role::Stretch;
	case Tr2UiAlign::ToTopProp:
		return x ? Role::Stretch : Role::ShareNear;
	case Tr2UiAlign::ToRightProp:
		return x ? Role::ShareFar : Role::Stretch;
	case Tr2UiAlign::ToBottomProp:
		return x ? Role::Stretch : Role::ShareFar;
	case Tr2UiAlign::ToLeftNoPush:
		return x ? Role::SideNear : Role::Stretch;
	case Tr2UiAlign::ToTopNoPush:
		return x ? Role::Stretch : Role::SideNear;
	case Tr2UiAlign::ToRightNoPush:
		return x ? Role::SideFar : Role::Stretch;
	case Tr2UiAlign::ToBottomNoPush:
		return x ? Role::Stretch : Role::SideFar;
	case Tr2UiAlign::HorizontallyCentered:
		return x ? Role::Balance : Role::Stretch;
	case Tr2UiAlign::VerticallyCentered:
		return x ? Role::Stretch : Role::Balance;
	}
	return Role::Unplaced;
}

bool IsStretched( Role role )
{
	return role == Role::Stretch || role == Role::Fill || role == Role::Aspect;
}

bool IsShare( Role role )
{
	return role == Role::ShareNear || role == Role::ShareFar;
}

bool IncludesPadding( Role role )
{
	return role == Role::Near || role == Role::Middle || role == Role::Far || IsShare( role );
}

// Whether a control in this role can take its size from its content.
bool CanFitContent( Role role )
{
	return !IsStretched( role ) && !IsShare( role );
}

// Whether a container can take its size from children in this role.
bool CountsTowardsContent( Role role )
{
	return CanFitContent( role ) && role != Role::Unplaced;
}

bool IsArranged( const Tr2UiLayoutComponent& component )
{
	return component.kind != Tr2UiLayoutKind::None && component.props.display;
}

bool IsSame( float a, float b )
{
	return a == b || ( std::isnan( a ) && std::isnan( b ) );
}

// Whole pixels, rounding down. A share like 0.7 of 10 comes out just below 7, hence the margin.
float FloorPixels( float value )
{
	return std::floor( value + 0.01f );
}

float ShareOf( float space, float share )
{
	// A statement of its own, see Tr2UiToPixels.
	const float value = space * share;
	return FloorPixels( value );
}

// The props of one control in one direction.
struct AxisProps
{
	AxisProps( const Tr2UiLayoutComponent& component, Axis axis, float scale ) :
		scale( scale ),
		role( GetRole( component.props.align, axis ) )
	{
		const Tr2UiLayoutProps& props = component.props;
		if( axis == Axis::X )
		{
			offset = props.left;
			size = props.width;
			padNear = Tr2UiToPixels( props.padding.left, scale );
			padFar = Tr2UiToPixels( props.padding.right, scale );
			minSize = props.minMax.minWidth;
			maxSize = props.minMax.maxWidth;
			fitsContent = ( component.contentAxes & TR2UI_AXIS_X ) != 0;
			desired = component.desiredWidth;
		}
		else
		{
			offset = props.top;
			size = props.height;
			padNear = Tr2UiToPixels( props.padding.top, scale );
			padFar = Tr2UiToPixels( props.padding.bottom, scale );
			minSize = props.minMax.minHeight;
			maxSize = props.minMax.maxHeight;
			fitsContent = ( component.contentAxes & TR2UI_AXIS_Y ) != 0;
			desired = component.desiredHeight;
		}
	}

	float GetOffset() const
	{
		return Tr2UiToPixels( offset, scale );
	}

	// The size without padding. shareSpace is what a share is a share of.
	float GetSize( float shareSpace ) const
	{
		const float padding = IncludesPadding( role ) ? padNear + padFar : 0.0f;
		float result;
		if( fitsContent )
		{
			result = desired + padding;
		}
		else if( IsShare( role ) || ( role == Role::Balance && size < 1.0f ) )
		{
			result = ShareOf( shareSpace, size );
		}
		else
		{
			result = Tr2UiToPixels( size, scale );
		}
		if( !std::isnan( minSize ) )
		{
			result = std::max( result, Tr2UiToPixels( minSize, scale ) );
		}
		if( !std::isnan( maxSize ) )
		{
			result = std::min( result, Tr2UiToPixels( maxSize, scale ) );
		}
		return std::max( result - padding, 0.0f );
	}

	float scale;
	Role role;
	float offset;
	float size;
	float padNear;
	float padFar;
	float minSize;
	float maxSize;
	float desired;
	bool fitsContent;
};

void ArrangeAxis( Axis axis, float containerSize, float scale, Tr2UiArrangeItem* items, size_t count )
{
	float freeBegin = 0.0f;
	float freeSize = containerSize;
	for( size_t i = 0; i < count; ++i )
	{
		if( !IsArranged( *items[i].layout ) )
		{
			continue;
		}
		const AxisProps props( *items[i].layout, axis, scale );
		const float padding = props.padNear + props.padFar;
		float& position = axis == Axis::X ? items[i].rect.x : items[i].rect.y;
		float& size = axis == Axis::X ? items[i].rect.width : items[i].rect.height;

		switch( props.role )
		{
		case Role::Unplaced:
			size = props.GetSize( containerSize );
			break;
		case Role::Near:
			size = props.GetSize( containerSize );
			position = props.GetOffset() + props.padNear;
			break;
		case Role::Middle:
			size = props.GetSize( containerSize );
			position = std::floor( ( containerSize - size - padding ) * 0.5f ) + props.GetOffset() + props.padNear;
			break;
		case Role::Far:
			size = props.GetSize( containerSize );
			position = containerSize - props.GetOffset() - props.padFar - size;
			break;
		case Role::SideNear:
		case Role::PushNear:
		case Role::ShareNear:
		case Role::SideFar:
		case Role::PushFar:
		case Role::ShareFar: {
			size = props.GetSize( containerSize );
			const float offset = IsShare( props.role ) ? ShareOf( containerSize, props.offset ) : props.GetOffset();
			const float used = offset + padding + size;
			const bool isNear = props.role == Role::SideNear || props.role == Role::PushNear || props.role == Role::ShareNear;
			position = isNear ? freeBegin + offset + props.padNear : freeBegin + freeSize - offset - props.padFar - size;
			if( props.role != Role::SideNear && props.role != Role::SideFar )
			{
				freeBegin += isNear ? used : 0.0f;
				freeSize -= used;
			}
			break;
		}
		case Role::Balance:
			size = props.GetSize( freeSize );
			position = freeBegin + ShareOf( freeSize - size, 0.5f * ( 1.0f + props.offset ) );
			break;
		case Role::Stretch:
			size = std::max( freeSize - padding, 0.0f );
			position = freeBegin + props.GetOffset() + props.padNear;
			break;
		case Role::Fill:
			size = std::max( freeSize - padding - props.GetOffset() - Tr2UiToPixels( props.size, scale ), 0.0f );
			position = freeBegin + props.GetOffset() + props.padNear;
			break;
		case Role::Aspect:
			// The space there is; ArrangeAspect does the rest once both directions are known.
			size = std::max( containerSize - padding, 0.0f );
			position = props.GetOffset() + props.padNear;
			break;
		}
	}
}

// Shrinks or grows a control that has all of its parent to its aspect ratio, around the middle.
void ArrangeAspect( const Tr2UiLayoutProps& props, float containerWidth, Tr2UiLayoutResult& rect, float scale )
{
	const Tr2UiEdges& padding = props.padding;
	const float spaceX = std::max( containerWidth - Tr2UiToPixels( padding.left, scale ) - Tr2UiToPixels( padding.right, scale ), 0.0f );
	const float spaceY = rect.height;
	const float ratio = props.aspectRatio > 0.0f ? props.aspectRatio : 1.0f;
	const bool clip = props.align == Tr2UiAlign::CenterPreserveAspectClip;
	const bool isSpaceWider = spaceX > spaceY * ratio;

	rect.width = spaceX;
	if( isSpaceWider != clip )
	{
		const float width = spaceY * ratio;
		rect.width = clip ? std::ceil( width - 0.01f ) : FloorPixels( width );
	}
	else
	{
		const float height = spaceX / ratio;
		rect.height = clip ? std::ceil( height - 0.01f ) : FloorPixels( height );
	}
	rect.x = Tr2UiToPixels( props.left, scale ) + Tr2UiToPixels( padding.left, scale ) + std::floor( ( spaceX - rect.width ) * 0.5f );
	rect.y = Tr2UiToPixels( props.top, scale ) + Tr2UiToPixels( padding.top, scale ) + std::floor( ( spaceY - rect.height ) * 0.5f );
}

int GetChildrenAlign( const Tr2UiArrangeProps& arrange, const Tr2UiLayoutComponent* firstChild )
{
	if( arrange.alignMode != TR2UI_ALIGN_MODE_FIRST_CHILD )
	{
		return arrange.alignMode;
	}
	return firstChild ? static_cast<int>( firstChild->props.align ) : TR2UI_ALIGN_MODE_FIRST_CHILD;
}

float MeasureContent( Axis axis, const Tr2UiArrangeProps& arrange, float scale, const Tr2UiArrangeItem* items, size_t count )
{
	const int childrenAlign = GetChildrenAlign( arrange, count ? items[0].layout : nullptr );
	float content = 0.0f;
	for( size_t i = 0; i < count; ++i )
	{
		const Tr2UiLayoutComponent& child = *items[i].layout;
		if( !IsArranged( child ) || static_cast<int>( child.props.align ) != childrenAlign )
		{
			continue;
		}
		const AxisProps props( child, axis, scale );
		if( !CountsTowardsContent( props.role ) )
		{
			break; // the same for all of them
		}
		if( props.role == Role::Balance )
		{
			// A share of a size that is not known yet counts as nothing.
			content = std::max( content, props.GetSize( 0.0f ) );
			continue;
		}
		const float used = props.GetOffset() + props.padNear + props.GetSize( 0.0f ) + props.padFar;
		const bool pushes = props.role == Role::PushNear || props.role == Role::PushFar;
		content = pushes ? content + used : std::max( content, used );
	}
	return std::max( content, 0.0f );
}

}

float Tr2UiToPixels( float length, float scale )
{
	// Two statements, so that no compiler merges them into one operation that rounds differently.
	const float pixels = length * scale;
	return std::floor( pixels + 0.5f );
}

uint8_t Tr2UiSetLayout( Tr2UiLayoutComponent& component, Tr2UiLayoutKind kind, const Tr2UiLayoutProps& props )
{
	const Tr2UiLayoutProps& old = component.props;
	uint8_t change = TR2UI_CHANGE_NONE;
	if( component.kind != kind )
	{
		change = TR2UI_CHANGE_BOX | TR2UI_CHANGE_CONTENT;
	}
	if( old.text != props.text )
	{
		change |= TR2UI_CHANGE_CONTENT;
	}
	const bool isSameBox =
		IsSame( old.left, props.left ) &&
		IsSame( old.top, props.top ) &&
		IsSame( old.width, props.width ) &&
		IsSame( old.height, props.height ) &&
		IsSame( old.padding.left, props.padding.left ) &&
		IsSame( old.padding.top, props.padding.top ) &&
		IsSame( old.padding.right, props.padding.right ) &&
		IsSame( old.padding.bottom, props.padding.bottom ) &&
		IsSame( old.minMax.minWidth, props.minMax.minWidth ) &&
		IsSame( old.minMax.minHeight, props.minMax.minHeight ) &&
		IsSame( old.minMax.maxWidth, props.minMax.maxWidth ) &&
		IsSame( old.minMax.maxHeight, props.minMax.maxHeight ) &&
		IsSame( old.aspectRatio, props.aspectRatio ) &&
		old.align == props.align &&
		old.display == props.display;
	if( !isSameBox )
	{
		change |= TR2UI_CHANGE_BOX;
	}
	component.kind = kind;
	component.props = props;
	return change;
}

void Tr2UiUpdateContentAxes( Tr2UiLayoutComponent& component, const Tr2UiArrangeProps& arrange, const Tr2UiLayoutComponent* firstChild )
{
	bool x = false;
	bool y = false;
	if( component.kind == Tr2UiLayoutKind::Text )
	{
		x = component.props.width <= 0.0f;
		y = component.props.height <= 0.0f;
	}
	else if( component.kind == Tr2UiLayoutKind::AutoSize && arrange.autoSizeEnabled )
	{
		const int childrenAlign = GetChildrenAlign( arrange, firstChild );
		if( childrenAlign != TR2UI_ALIGN_MODE_FIRST_CHILD )
		{
			x = CountsTowardsContent( GetRole( static_cast<Tr2UiAlign>( childrenAlign ), Axis::X ) );
			y = CountsTowardsContent( GetRole( static_cast<Tr2UiAlign>( childrenAlign ), Axis::Y ) );
		}
	}
	x = x && CanFitContent( GetRole( component.props.align, Axis::X ) );
	y = y && CanFitContent( GetRole( component.props.align, Axis::Y ) );
	component.contentAxes = ( x ? TR2UI_AXIS_X : 0 ) | ( y ? TR2UI_AXIS_Y : 0 );
}

bool Tr2UiInvalidate( Tr2UiLayoutComponent& component, const Tr2UiArrangeProps& arrange, const Tr2UiLayoutComponent* firstChild )
{
	const uint8_t oldAxes = component.contentAxes;
	Tr2UiUpdateContentAxes( component, arrange, firstChild );
	component.dirty = true;
	component.desiredWidth = TR2UI_UNSET;
	component.desiredHeight = TR2UI_UNSET;
	component.measuredForWidth = TR2UI_UNSET;
	return ( oldAxes | component.contentAxes ) != TR2UI_AXIS_NONE;
}

bool Tr2UiNeedsWidth( const Tr2UiLayoutComponent& component )
{
	return IsArranged( component ) && ( component.contentAxes & TR2UI_AXIS_X ) && std::isnan( component.desiredWidth );
}

bool Tr2UiNeedsHeight( const Tr2UiLayoutComponent& component, float width )
{
	return IsArranged( component ) && ( component.contentAxes & TR2UI_AXIS_Y ) &&
		( std::isnan( component.desiredHeight ) || component.measuredForWidth != width );
}

float Tr2UiMeasureContentWidth( const Tr2UiArrangeProps& arrange, float scale, const Tr2UiArrangeItem* items, size_t count )
{
	return MeasureContent( Axis::X, arrange, scale, items, count );
}

float Tr2UiMeasureContentHeight( const Tr2UiArrangeProps& arrange, float scale, const Tr2UiArrangeItem* items, size_t count )
{
	return MeasureContent( Axis::Y, arrange, scale, items, count );
}

void Tr2UiArrangeWidths( float containerWidth, float scale, Tr2UiArrangeItem* items, size_t count )
{
	ArrangeAxis( Axis::X, containerWidth, scale, items, count );
}

void Tr2UiArrangeHeights( float containerWidth, float containerHeight, float scale, Tr2UiArrangeItem* items, size_t count )
{
	ArrangeAxis( Axis::Y, containerHeight, scale, items, count );
	for( size_t i = 0; i < count; ++i )
	{
		const Tr2UiLayoutComponent& child = *items[i].layout;
		if( IsArranged( child ) && GetRole( child.props.align, Axis::X ) == Role::Aspect )
		{
			ArrangeAspect( child.props, containerWidth, items[i].rect, scale );
		}
	}
}

void Tr2UiArrangeChildren( float containerWidth, float containerHeight, float scale, Tr2UiArrangeItem* items, size_t count )
{
	Tr2UiArrangeWidths( containerWidth, scale, items, count );
	Tr2UiArrangeHeights( containerWidth, containerHeight, scale, items, count );
}

bool Tr2UiNeedsLayout( const Tr2UiLayoutComponent& component, const Tr2UiLayoutResult& before, const Tr2UiLayoutResult& after )
{
	return component.dirty ||
		before.width != after.width ||
		before.height != after.height ||
		( component.kind == Tr2UiLayoutKind::Text && component.measuredForWidth != after.width );
}
