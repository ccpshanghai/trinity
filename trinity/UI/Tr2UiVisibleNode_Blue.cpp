// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2UiVisibleNode.h"

BLUE_DEFINE_ABSTRACT( Tr2UiVisibleNode );
BLUE_DEFINE_ABSTRACT( Tr2UiTexturedNode );
BLUE_DEFINE( Tr2UiSpriteNode );
BLUE_DEFINE( Tr2UiFrameNode );
BLUE_DEFINE( Tr2UiLabelNode );

const Be::ClassInfo* Tr2UiVisibleNode::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2UiVisibleNode, "The base class of the nodes that draw something themselves" )

		MAP_ATTRIBUTE(
			"color",
			m_paint.color,
			"Color, multiplied with the texture if there is one",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"blendMode",
			m_paint.blendMode,
			"How this node blends with what is behind it, a Tr2SpriteObjectBlendMode",
			Be::READWRITE | Be::NOTIFY )

	EXPOSURE_CHAINTO( Tr2UiNode )
}

const Be::ClassInfo* Tr2UiTexturedNode::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2UiTexturedNode, "The base class of the nodes with a texture" )

		MAP_ATTRIBUTE(
			"spriteEffect",
			m_paint.spriteEffect,
			"How the texture is used, a Tr2SpriteObjectEffect",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"texturePath",
			m_texturePath,
			"Resource path of the texture. Nothing is drawn until it has loaded.",
			Be::READWRITE | Be::NOTIFY )

	EXPOSURE_CHAINTO( Tr2UiVisibleNode )
}

const Be::ClassInfo* Tr2UiSpriteNode::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2UiSpriteNode, "A rectangle with a texture or a color" )
	EXPOSURE_CHAINTO( Tr2UiTexturedNode )
}

const Be::ClassInfo* Tr2UiFrameNode::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2UiFrameNode, "A texture cut into nine pieces, whose corners keep their size" )

		MAP_ATTRIBUTE(
			"cornerSize",
			m_frame.cornerSize,
			"Width and height of a corner in the texture",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"cornerScale",
			m_frame.cornerScale,
			"How many pixels a corner gets for each one it has in the texture",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"offset",
			m_frame.offset,
			"Makes the frame smaller by this many pixels on every side, or bigger if it is negative",
			Be::READWRITE | Be::NOTIFY )

		MAP_ATTRIBUTE(
			"fillCenter",
			m_frame.fillCenter,
			"If false, the piece in the middle is left out.",
			Be::READWRITE | Be::NOTIFY )

	EXPOSURE_CHAINTO( Tr2UiTexturedNode )
}

const Be::ClassInfo* Tr2UiLabelNode::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2UiLabelNode, "Text in one font and one color. A width or height of 0 means as big as the text." )

		MAP_PROPERTY(
			"text",
			GetText,
			SetText,
			"The text" )

		MAP_PROPERTY(
			"fontPath",
			GetFontPath,
			SetFontPath,
			"Resource path of the font. Characters it does not have come from the fallback font." )

		MAP_PROPERTY(
			"fontsize",
			GetFontSize,
			SetFontSize,
			"Font size in UI units" )

		MAP_PROPERTY(
			"lineSpacing",
			GetLineSpacing,
			SetLineSpacing,
			"Extra space between lines, in UI units" )

		MAP_PROPERTY(
			"maxLines",
			GetMaxLines,
			SetMaxLines,
			"Lines after this many are left out; 0 means no limit." )

		MAP_PROPERTY(
			"wrapMode",
			GetWrapMode,
			SetWrapMode,
			"3 breaks lines only at newlines, anything else also at words and between Chinese characters." )

	EXPOSURE_CHAINTO( Tr2UiVisibleNode )
}
