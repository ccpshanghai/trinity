// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2UiContainerNode.h"

BLUE_DEFINE( Tr2UiContainerNode );
BLUE_DEFINE( Tr2UiContainerAutoSizeNode );
BLUE_DEFINE( Tr2UiTransformNode );

const Be::ClassInfo* Tr2UiContainerNode::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2UiContainerNode, "A node that places its children by their alignment" )
		MAP_INTERFACE( Tr2UiContainerNode )
		MAP_INTERFACE( IListNotify )

		MAP_ATTRIBUTE(
			"children",
			m_children,
			"The nodes in this one. The first is drawn on top.",
			Be::READ )

		MAP_ATTRIBUTE(
			"opacity",
			m_opacity,
			"Opacity of the children",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"clipChildren",
			m_clipChildren,
			"If set, the children are cut off at the edges of this node. A transform does not do that.",
			Be::READWRITE | Be::NOTIFY )

	EXPOSURE_CHAINTO( Tr2UiNode )
}

const Be::ClassInfo* Tr2UiContainerAutoSizeNode::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2UiContainerAutoSizeNode, "A container that takes its size from its children" )

		MAP_PROPERTY(
			"alignMode",
			GetAlignMode,
			SetAlignMode,
			"Only children with this alignment count towards the size. -128 stands for the alignment\n"
			"of the first child." )

	EXPOSURE_CHAINTO( Tr2UiContainerNode )
}

const Be::ClassInfo* Tr2UiTransformNode::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2UiTransformNode, "A container that scales and rotates its children" )

		MAP_ATTRIBUTE(
			"scale",
			m_transform.scale,
			"Horizontal and vertical scale",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"scalingCenter",
			m_transform.scalingCenter,
			"Center of scaling. (0,0) is the top left corner, (0.5,0.5) the middle.",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"rotation",
			m_transform.rotation,
			"Counterclockwise rotation in radians",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"rotationCenter",
			m_transform.rotationCenter,
			"Center of rotation. (0,0) is the top left corner, (0.5,0.5) the middle.",
			Be::READWRITE | Be::NOTIFY )

	EXPOSURE_CHAINTO( Tr2UiContainerNode )
}
