// Copyright © 2024 CCP ehf.

#pragma once

#include <cstddef>
#include <cstdint>

// The attachment kinds that have a minimum pixel diameter of their own (the settings
// eveSpaceScene<Kind>MinPixelDiameter). OTHER is never culled by size.
enum class EveAttachmentKind : uint32_t
{
	OTHER,
	SPRITE,
	SPOTLIGHT,
	PLANE,
	COUNT
};

// The bit of a kind in a mask of kinds.
constexpr uint32_t EveAttachmentKindBit( EveAttachmentKind kind )
{
	return 1u << uint32_t( kind );
}

// Process-wide running totals of the quads and lights that sprite, spotlight and plane sets hand
// to the quad renderer and the light manager, by kind. They only grow; EveSpaceScene reports the
// difference between two of its frames. Safe to call from any thread.
namespace EveAttachmentStats
{
void AddQuads( EveAttachmentKind kind, size_t count );
void AddLights( EveAttachmentKind kind, size_t count );
uint64_t GetQuads( EveAttachmentKind kind );
uint64_t GetLights( EveAttachmentKind kind );
}

namespace EveSpaceObjectAttachmentUtils
{
enum FadeType
{
	FT_NONE,
	FT_BLINK,
	FT_FADEIN,
	FT_FADEOUT,
	FT_FADEINOUT
};

float Blink( float blinkRate, float blinkPhase, float minScale, float maxScale );
float FadeIn( float blinkRate, float blinkPhase );
float FadeOut( float blinkRate, float blinkPhase );
float FadeInOut( float blinkRate, float blinkPhase );

float Fade( FadeType type, float blinkRate, float blinkPhase );
}
