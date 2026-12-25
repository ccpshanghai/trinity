// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2UiNode.h"

BLUE_DEFINE_INTERFACE( ITr2UiRenderObject );
BLUE_DEFINE_INTERFACE( ITr2UiRenderer );

BLUE_DEFINE_ABSTRACT( Tr2UiNode );

const Be::ClassInfo* Tr2UiNode::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2UiNode, "The base class of the nodes of the UI tree. Lengths that code sets are in UI units, the display rectangle is in pixels." )
		MAP_INTERFACE( Tr2UiNode )
		MAP_INTERFACE( INotify )

		MAP_ATTRIBUTE(
			"name",
			m_name,
			"Name of this node",
			Be::READWRITE )

		MAP_PROPERTY(
			"align",
			GetAlign,
			SetAlign,
			"How this node is placed in its parent, a Tr2UiAlign" )

		MAP_ATTRIBUTE(
			"left",
			m_layout.left,
			"Distance from where the alignment puts this node",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"top",
			m_layout.top,
			"Distance from where the alignment puts this node",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"width",
			m_layout.width,
			"Width. What it means depends on the alignment.",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"height",
			m_layout.height,
			"Height. What it means depends on the alignment.",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"padLeft",
			m_layout.padding.left,
			"Space to keep free on the left",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"padTop",
			m_layout.padding.top,
			"Space to keep free at the top",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"padRight",
			m_layout.padding.right,
			"Space to keep free on the right",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"padBottom",
			m_layout.padding.bottom,
			"Space to keep free at the bottom",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"minWidth",
			m_layout.minMax.minWidth,
			"The least width, or nan for no limit",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"minHeight",
			m_layout.minMax.minHeight,
			"The least height, or nan for no limit",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"maxWidth",
			m_layout.minMax.maxWidth,
			"The most width, or nan for no limit",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"maxHeight",
			m_layout.minMax.maxHeight,
			"The most height, or nan for no limit",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"aspectRatio",
			m_layout.aspectRatio,
			"Width divided by height, for the alignments that keep it",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"display",
			m_layout.display,
			"If false, this node is not drawn and takes no space.",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"displayX",
			m_result.x,
			"Where this node is in its parent, in pixels. The layout sets it, except when the node\n"
			"has no alignment. A value set by code lasts until the next time the layout places the\n"
			"node, and is rounded to whole pixels.",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"displayY",
			m_result.y,
			"Where this node is in its parent, in pixels. See displayX.",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"displayWidth",
			m_result.width,
			"Width in pixels. See displayX.",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"displayHeight",
			m_result.height,
			"Height in pixels. See displayX.",
			Be::READWRITE | Be::NOTIFY )

		MAP_METHOD_AND_WRAP(
			"GetAbsoluteSize",
			GetAbsoluteSize,
			"Returns the width and height in UI units. If something they depend on has changed, that\n"
			"is laid out first; the size callback of the scene still waits for the next update.\n"
			":rtype: tuple[float, float]" )

	EXPOSURE_END()
}
