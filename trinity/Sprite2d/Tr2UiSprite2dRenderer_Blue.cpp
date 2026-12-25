// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2UiSprite2dRenderer.h"

BLUE_DEFINE_NONEXPOSED( Tr2UiSprite2dRenderer );
BLUE_DEFINE_NONEXPOSED( Tr2UiSprite2dObject );

const Be::ClassInfo* Tr2UiSprite2dRenderer::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2UiSprite2dRenderer, "" )
		MAP_INTERFACE( ITr2UiRenderer )
	EXPOSURE_END()
}

const Be::ClassInfo* Tr2UiSprite2dObject::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2UiSprite2dObject, "" )
		MAP_INTERFACE( ITr2UiRenderObject )
	EXPOSURE_END()
}
