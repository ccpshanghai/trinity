// Copyright © 2026 CCP ehf.
//
// tr2c text (tr2c.h) over Tr2FontMeasurer, using the methods added to it for tr2c
// (AddCodepoints, GetPendingAdvances, GetFontMetrics, SetCursorX, SetLimit, SetLetterSpace).
//
// Each segment keeps the colour current when it was added (the measurer's per-run colour), and
// PrepareSprites multiplies it by the draw colour. The segments are also kept here, so a drop
// shadow can be drawn from a second, all-white measurer when the segment colours must not tint it.

#include "StdAfx.h"
#include "tr2c_internal.h"
#include "Font/Tr2FontMeasurer.h"
#include "Sprite2d/Tr2Sprite2dScene.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace
{
// Colour and drop shadow of one PrepareSprites call: rgba, then shadow rgba and offset.
// Shadow alpha 0 means no shadow.
struct DrawKey
{
	float v[10] = {};

	bool operator!=( const DrawKey& o ) const
	{
		return std::memcmp( v, o.v, sizeof( v ) ) != 0;
	}
};

constexpr uint32_t WHITE_ARGB = 0xffffffffu;
}

// A tr2c_text owns one reference to its OTr2FontMeasurer (and to the shadow measurer once a
// shadow needs it) plus what the draw calls need to prepare sprites only when something changed.
struct tr2c_text
{
	// One committed text_add_line / text_add_line2 call, kept to rebuild the shadow measurer.
	struct Segment
	{
		std::string font;
		int size = 0;
		int letterSpace = 0;
		int x = 0;
		int y = 0;
		std::vector<uint32_t> codepoints;
	};

	Tr2FontMeasurerPtr measurer;
	// The same segments, all white, for a shadow that segment colours must not tint. Null until
	// a draw needs it.
	Tr2FontMeasurerPtr shadow;
	std::vector<Segment> segments;
	uint32_t color = WHITE_ARGB;    // ARGB of segments added next
	int letterSpace = 0;            // px after each glyph of segments added next
	bool allWhite = true;           // every segment is white: the shadow can share the measurer
	bool dirty = true;              // lines, font or reset since the last PrepareSprites
	bool shadowDirty = true;        // segments changed since the shadow measurer was built
	DrawKey prepared;               // key of the measurer's last PrepareSprites
	DrawKey shadowPrepared;         // key of the shadow measurer's last PrepareSprites
	uint32_t generation = 0;        // device generation of the last PrepareSprites
};

namespace tr2c
{
namespace
{
tr2c_status CheckText( const char* fn, tr2c_text* t )
{
	if( tr2c_status s = Guard( fn ) )
	{
		return s;
	}
	if( !t || !t->measurer )
	{
		return Fail( TR2C_E_INVALID_ARG, "%s: null text", fn );
	}
	return TR2C_OK;
}

thread_local std::vector<uint32_t> t_codepoints;

// Tr2FontMeasurer's per-run colour setter is protected (it backs the Blue "color" attribute).
// A pointer to it taken through a derived class may be called on any measurer; the class is
// never instantiated.
class MeasurerColorAccess : public Tr2FontMeasurer
{
public:
	static void Set( Tr2FontMeasurer& m, uint32_t argb )
	{
		void ( Tr2FontMeasurer::*setColor )( int32_t ) = &MeasurerColorAccess::SetColor;
		( m.*setColor )( static_cast<int32_t>( argb ) );
	}
};

uint32_t PackArgb( float r, float g, float b, float a )
{
	auto channel = []( float c ) {
		return uint32_t( std::lround( std::min( std::max( c, 0.0f ), 1.0f ) * 255.0f ) );
	};
	return ( channel( a ) << 24 ) | ( channel( r ) << 16 ) | ( channel( g ) << 8 ) | channel( b );
}

// The face AddText draws with: the measurer's font, else the first face of the font manager's
// fallback chain that opens when no font is set or (with useFallback) when the font is not found.
// False when there is no face.
bool LookupFace( const Tr2FontMeasurer& m, bool useFallback, FaceID& face, FT_Face& ftFace )
{
	const std::string font = m.GetFont();
	if( !font.empty() )
	{
		face = g_fontManager->GetFaceID( font.c_str() );
		ftFace = g_fontManager->LookupFace( face );
		if( ftFace || !useFallback )
		{
			return ftFace != nullptr;
		}
	}
	ftFace = nullptr;
	face = g_fontManager->FirstFallbackFace( &ftFace );
	return ftFace != nullptr;
}

// Commits one segment at (x, y) with the measurer's current font, size, colour and letter space.
void CommitSegment( Tr2FontMeasurer& m, const uint32_t* codepoints, uint32_t count, int x, int y )
{
	// CommitText does not reset the cursor: without this every line after the first moves right.
	m.SetCursorX( 0 );
	m.AddCodepoints( codepoints, count );
	if( m.HasUncommittedText() )
	{
		// y is the baseline (line top + ascender).
		m.CommitText( x, y );
	}
}

tr2c_status AddSegment( const char* fn, tr2c_text* t, const char* utf8, uint32_t len, int x, int y )
{
	if( tr2c_status s = DecodeUtf8( fn, utf8, len, t_codepoints ) )
	{
		return s;
	}
	if( t_codepoints.empty() )
	{
		return Ok();
	}
	Tr2FontMeasurer* m = t->measurer;
	tr2c_text::Segment seg;
	seg.font = m->GetFont();
	seg.size = m->GetFontSize();
	seg.letterSpace = t->letterSpace;
	seg.x = x;
	seg.y = y;
	seg.codepoints = t_codepoints;
	t->segments.push_back( std::move( seg ) );
	NoteChanged( t );
	CommitSegment( *m, t_codepoints.data(), uint32_t( t_codepoints.size() ), x, y );
	t->allWhite = t->allWhite && t->color == WHITE_ARGB;
	t->dirty = true;
	t->shadowDirty = true;
	return Ok();
}

void RebuildShadow( tr2c_text* t )
{
	if( !t->shadow )
	{
		// O-type: constructed with one reference, which the text owns.
		t->shadow.Attach( new OTr2FontMeasurer );
		if( !t->shadow )
		{
			throw std::bad_alloc(); // Windows: new returns nullptr
		}
		t->shadow->SetLimit( 0 );
	}
	Tr2FontMeasurer& m = *t->shadow;
	m.Reset();
	for( const tr2c_text::Segment& seg : t->segments )
	{
		m.SetFont( seg.font );
		m.SetFontSize( seg.size );
		m.SetLetterSpace( seg.letterSpace );
		CommitSegment( m, seg.codepoints.data(), uint32_t( seg.codepoints.size() ), seg.x, seg.y );
	}
	t->shadowDirty = false;
	t->shadowPrepared = DrawKey{};
	m.ClearSprites();
}

void Prepare( Tr2FontMeasurer& m, Tr2Sprite2dScene* scene, const Vector2& translation, const Color& color, bool dropShadow, const Vector2& shadowOffset, const Color& shadowColor )
{
	// Position comes from push_translation: the scene applies it in ProcessVertices.
	m.PrepareSprites(
		scene,
		translation,
		color,
		TR2_SFX_FONT,
		TR2_SBM_BLEND,
		Tr2SpriteTarget::COLOR,
		1.0f,
		dropShadow,
		shadowOffset,
		shadowColor,
		TR2_SFX_FONT );
}

// text_draw and text_draw2. key.v[7] (shadow alpha) 0 draws no shadow. v2 selects the recorded kind.
tr2c_status DrawText( const char* fn, tr2c_frame* f, tr2c_text* t, const DrawKey& key, bool v2 )
{
	if( tr2c_status s = CheckFrame( fn, f ) )
	{
		return s;
	}
	if( !t || !t->measurer )
	{
		return Fail( TR2C_E_INVALID_ARG, "%s: null text", fn );
	}
	Tr2FontMeasurer* m = t->measurer;
	const uint32_t generation = DeviceGeneration();
	if( generation != t->generation )
	{
		// A device reset clears the glyph atlas: drop the prepared sprites (as
		// Tr2Sprite2dTextObject::ReleaseResources does).
		m->ClearSprites();
		if( t->shadow )
		{
			t->shadow->ClearSprites();
			t->shadowPrepared = DrawKey{};
		}
		t->generation = generation;
		t->dirty = true;
	}

	const float* v = key.v;
	const bool hasShadow = v[7] > 0.0f;
	// PrepareSprites multiplies the shadow by each segment's colour as well, so it can draw the
	// shadow itself only while every segment is white.
	const bool shadowInMain = hasShadow && t->allWhite;
	const Color shadowColor( v[4], v[5], v[6], v[7] );
	const Vector2 shadowOffset( v[8], v[9] );

	// The glyph sprites are single-texture FONT sprites; leave the scene in that state.
	f->scene->SetSpriteEffect( TR2_SFX_FONT );
	f->effect = TR2C_EFFECT_FONT;

	if( hasShadow && !shadowInMain )
	{
		if( t->shadowDirty || !t->shadow )
		{
			RebuildShadow( t );
		}
		DrawKey shadowKey;
		std::copy( v + 4, v + 10, shadowKey.v );
		if( t->shadowPrepared != shadowKey )
		{
			Prepare( *t->shadow, f->scene, shadowOffset, shadowColor, false, Vector2( 0.0f, 0.0f ), Color( 0.0f, 0.0f, 0.0f, 0.0f ) );
			t->shadowPrepared = shadowKey;
		}
		t->shadow->SubmitSprites( f->scene );
	}

	DrawKey mainKey;
	std::copy( v, v + 4, mainKey.v );
	if( shadowInMain )
	{
		std::copy( v + 4, v + 10, mainKey.v + 4 );
	}
	if( t->dirty || t->prepared != mainKey )
	{
		Prepare( *m, f->scene, Vector2( 0.0f, 0.0f ), Color( v[0], v[1], v[2], v[3] ), shadowInMain, shadowOffset, shadowColor );
		t->prepared = mainKey;
		t->dirty = false;
	}
	m->SubmitSprites( f->scene );

	if( f->rec )
	{
		// Inside a capture the glyphs went into the display list; only the effect change is
		// seen outside it.
		Recording::Op& op = f->rec->ops.emplace_back();
		if( f->capturing )
		{
			op.kind = Recording::SET_EFFECT;
			op.u = TR2C_EFFECT_FONT;
		}
		else
		{
			op.kind = v2 ? Recording::TEXT_DRAW2 : Recording::TEXT_DRAW;
			op.p = t;
			std::copy( v, v + 4, op.v );
			if( v2 )
			{
				op.off = uint32_t( f->rec->floats.size() );
				op.n = 6;
				f->rec->floats.insert( f->rec->floats.end(), v + 4, v + 10 );
			}
		}
	}
	return Ok();
}

bool IsFinite( std::initializer_list<float> values )
{
	for( float x : values )
	{
		if( !std::isfinite( x ) )
		{
			return false;
		}
	}
	return true;
}
}

tr2c_status TextCreate( tr2c_text** out )
{
	if( tr2c_status s = Guard( "text_create" ) )
	{
		return s;
	}
	if( !out )
	{
		return Fail( TR2C_E_INVALID_ARG, "text_create: null out" );
	}
	*out = nullptr;
	std::unique_ptr<tr2c_text> t( new( std::nothrow ) tr2c_text );
	if( !t )
	{
		return Fail( TR2C_E_OUT_OF_MEMORY, "text_create: out of memory" );
	}
	// O-type: constructed with one reference, which the wrapper owns. No extra Lock.
	// If this throws, t is freed and the table entry's catch reports TR2C_E_OUT_OF_MEMORY.
	t->measurer.Attach( new OTr2FontMeasurer );
	if( !t->measurer )
	{
		return Fail( TR2C_E_OUT_OF_MEMORY, "text_create: out of memory" ); // Windows: new returns nullptr
	}
	// m_limit is not initialised by the constructor; letter space as CarbonUI and Chrome (0).
	t->measurer->SetLimit( 0 );
	t->measurer->SetLetterSpace( 0 );
	t->generation = DeviceGeneration();
	*out = t.release();
	return Ok();
}

tr2c_status TextSetFont( tr2c_text* t, const char* res_path, uint32_t len, float size_px )
{
	if( tr2c_status s = CheckText( "text_set_font", t ) )
	{
		return s;
	}
	if( !res_path || !len )
	{
		return Fail( TR2C_E_INVALID_ARG, "text_set_font: null or empty font path" );
	}
	if( !std::isfinite( size_px ) || size_px < 0.5f || size_px > 4096.0f )
	{
		return Fail( TR2C_E_INVALID_ARG, "text_set_font: font size %g out of range", double( size_px ) );
	}
	const std::string path( res_path, len );
	if( path.find( '\0' ) != std::string::npos )
	{
		return Fail( TR2C_E_INVALID_ARG, "text_set_font: NUL in font path" );
	}
	NoteChanged( t );
	t->measurer->SetFont( path );
	t->measurer->SetFontSize( int( std::lround( size_px ) ) );
	t->dirty = true;
	return Ok();
}

tr2c_status TextMetrics( tr2c_text* t, tr2c_font_metrics* out )
{
	if( tr2c_status s = CheckText( "text_metrics", t ) )
	{
		return s;
	}
	if( !out )
	{
		return Fail( TR2C_E_INVALID_ARG, "text_metrics: null out" );
	}
	int ascender = 0;
	int descender = 0;
	if( !t->measurer->GetFontMetrics( ascender, descender ) )
	{
		return Fail( TR2C_E_NOT_FOUND, "text_metrics: font '%s' (and the fallback) not found", t->measurer->GetFont().c_str() );
	}
	out->ascender = float( ascender );
	out->descender = float( descender );
	out->line_height = float( ascender - descender );
	return Ok();
}

tr2c_status TextMeasure( tr2c_text* t, const char* utf8, uint32_t len, float* out_adv, uint32_t cap, uint32_t* out_count )
{
	if( tr2c_status s = CheckText( "text_measure", t ) )
	{
		return s;
	}
	if( !out_count || ( cap && !out_adv ) )
	{
		return Fail( TR2C_E_INVALID_ARG, "text_measure: null argument" );
	}
	*out_count = 0;
	if( tr2c_status s = DecodeUtf8( "text_measure", utf8, len, t_codepoints ) )
	{
		return s;
	}
	if( t_codepoints.empty() || !cap )
	{
		return Ok();
	}
	Tr2FontMeasurer* m = t->measurer;
	// Committed lines are untouched; the run is cancelled again (which restores the cursor).
	if( m->HasUncommittedText() )
	{
		// Not reached through tr2c (add_line commits, measure cancels). CancelLastText could
		// not tell our run from that one, so refuse.
		return Fail( TR2C_E_STATE, "text_measure: the measurer has uncommitted text" );
	}
	// Advances are measured without letter space (text_set_letter_space applies to drawn segments).
	m->SetLetterSpace( 0 );
	m->SetCursorX( 0 );
	m->AddCodepoints( t_codepoints.data(), uint32_t( t_codepoints.size() ) );
	// AddText can return before it builds a run (no face found), so check before reading.
	if( m->HasUncommittedText() )
	{
		*out_count = m->GetPendingAdvances( out_adv, cap );
		m->CancelLastText();
	}
	m->SetLetterSpace( t->letterSpace );
	return Ok();
}

tr2c_status TextReset( tr2c_text* t )
{
	if( tr2c_status s = CheckText( "text_reset", t ) )
	{
		return s;
	}
	NoteChanged( t );
	t->measurer->Reset();
	t->segments.clear();
	t->allWhite = true;
	t->dirty = true;
	t->shadowDirty = true;
	return Ok();
}

tr2c_status TextAddLine( tr2c_text* t, const char* utf8, uint32_t len, int32_t x, int32_t y )
{
	if( tr2c_status s = CheckText( "text_add_line", t ) )
	{
		return s;
	}
	return AddSegment( "text_add_line", t, utf8, len, x, y );
}

tr2c_status TextDraw( tr2c_frame* f, tr2c_text* t, float r, float g, float b, float a )
{
	DrawKey key;
	key.v[0] = r;
	key.v[1] = g;
	key.v[2] = b;
	key.v[3] = a;
	return DrawText( "text_draw", f, t, key, false );
}

tr2c_status TextRelease( tr2c_text* t )
{
	if( tr2c_status s = Guard( "text_release" ) )
	{
		return s;
	}
	NoteChanged( t );
	delete t; // drops the measurer's reference
	return Ok();
}

tr2c_status TextSetColor( tr2c_text* t, float r, float g, float b, float a )
{
	if( tr2c_status s = CheckText( "text_set_color", t ) )
	{
		return s;
	}
	if( !IsFinite( { r, g, b, a } ) )
	{
		return Fail( TR2C_E_INVALID_ARG, "text_set_color: colour is not finite" );
	}
	// Changes only segments added later, so nothing drawn changes.
	t->color = PackArgb( r, g, b, a );
	MeasurerColorAccess::Set( *t->measurer, t->color );
	return Ok();
}

tr2c_status TextSetLetterSpace( tr2c_text* t, float px )
{
	if( tr2c_status s = CheckText( "text_set_letter_space", t ) )
	{
		return s;
	}
	if( !std::isfinite( px ) || std::fabs( px ) > 4096.0f )
	{
		return Fail( TR2C_E_INVALID_ARG, "text_set_letter_space: %g px out of range", double( px ) );
	}
	// The measurer places glyphs on whole pixels.
	t->letterSpace = int( std::lround( px ) );
	t->measurer->SetLetterSpace( t->letterSpace );
	return Ok();
}

tr2c_status TextAddLine2( tr2c_text* t, const char* utf8, uint32_t len, float x, float y, float* out_start_x )
{
	if( tr2c_status s = CheckText( "text_add_line2", t ) )
	{
		return s;
	}
	constexpr float limit = float( INT_MAX / 2 );
	if( !IsFinite( { x, y } ) || std::fabs( x ) > limit || std::fabs( y ) > limit )
	{
		return Fail( TR2C_E_INVALID_ARG, "text_add_line2: position (%g, %g) out of range", double( x ), double( y ) );
	}
	// CommitText places the segment on whole pixels.
	const int xi = int( std::lround( x ) );
	const int yi = int( std::lround( y ) );
	if( tr2c_status s = AddSegment( "text_add_line2", t, utf8, len, xi, yi ) )
	{
		return s;
	}
	if( out_start_x )
	{
		*out_start_x = float( xi );
	}
	return Ok();
}

tr2c_status TextMetrics2( tr2c_text* t, tr2c_font_metrics2* out )
{
	if( tr2c_status s = CheckText( "text_metrics2", t ) )
	{
		return s;
	}
	if( !out )
	{
		return Fail( TR2C_E_INVALID_ARG, "text_metrics2: null out" );
	}
	FaceID face = 0;
	FT_Face ftFace = nullptr;
	if( !LookupFace( *t->measurer, true, face, ftFace ) )
	{
		return Fail( TR2C_E_NOT_FOUND, "text_metrics2: font '%s' (and the fallback) not found", t->measurer->GetFont().c_str() );
	}
	const int size = t->measurer->GetFontSize();
	const FT_Size_Metrics metrics = g_fontManager->LookupMetrics( face, size, size );
	const int ascender = int( metrics.ascender >> 6 );
	const int descender = int( metrics.descender >> 6 );
	out->ascender = float( ascender );
	out->descender = float( descender );
	out->line_height = float( ascender - descender );
	// The face's underline is in font units; y_scale converts them to 26.6 px at this size.
	// Bitmap-only faces have no underline data: position 0.
	float position = 0.0f;
	float thickness = 0.0f;
	if( FT_IS_SCALABLE( ftFace ) )
	{
		position = float( FT_MulFix( ftFace->underline_position, metrics.y_scale ) ) / 64.0f;
		thickness = float( FT_MulFix( ftFace->underline_thickness, metrics.y_scale ) ) / 64.0f;
	}
	out->underline_position = position;
	out->underline_thickness = std::max( thickness, 1.0f );
	return Ok();
}

tr2c_status TextHasGlyphs( tr2c_text* t, const uint32_t* cps, uint32_t count, uint8_t* out_mask )
{
	if( tr2c_status s = CheckText( "text_has_glyphs", t ) )
	{
		return s;
	}
	if( count && ( !cps || !out_mask ) )
	{
		return Fail( TR2C_E_INVALID_ARG, "text_has_glyphs: null array" );
	}
	if( !count )
	{
		return Ok();
	}
	std::fill( out_mask, out_mask + count, uint8_t( 0 ) );
	// A font that is not found has no glyphs; AddText would draw it with the built-in fallback.
	FaceID face = 0;
	FT_Face ftFace = nullptr;
	if( !LookupFace( *t->measurer, false, face, ftFace ) || !ftFace->charmap )
	{
		return Ok();
	}
	// Same lookup as AddText's for the current face.
	const int cmapIndex = FT_Get_Charmap_Index( ftFace->charmap );
	FTC_CMapCache cmCache = g_fontManager->GetCmCache();
	for( uint32_t k = 0; k < count; ++k )
	{
		const uint32_t cp = cps[k];
		if( cp && cp <= 0x10FFFF )
		{
			out_mask[k] = FTC_CMapCache_Lookup( cmCache, (FTC_FaceID)face, cmapIndex, cp ) ? 1 : 0;
		}
	}
	return Ok();
}

tr2c_status TextDraw2( tr2c_frame* f, tr2c_text* t, float r, float g, float b, float a,
					   float sr, float sg, float sb, float sa, float sdx, float sdy )
{
	if( !IsFinite( { r, g, b, a, sr, sg, sb, sa, sdx, sdy } ) )
	{
		if( tr2c_status s = CheckFrame( "text_draw2", f ) )
		{
			return s;
		}
		return Fail( TR2C_E_INVALID_ARG, "text_draw2: colour or shadow is not finite" );
	}
	DrawKey key;
	const float values[10] = { r, g, b, a, sr, sg, sb, sa, sdx, sdy };
	std::copy( values, values + 10, key.v );
	if( sa <= 0.0f )
	{
		std::fill( key.v + 4, key.v + 10, 0.0f );
	}
	return DrawText( "text_draw2", f, t, key, true );
}

tr2c_status FontSetFallback( const char* const* paths, const uint32_t* lens, uint32_t count )
{
	if( tr2c_status s = Guard( "font_set_fallback" ) )
	{
		return s;
	}
	if( count && ( !paths || !lens ) )
	{
		return Fail( TR2C_E_INVALID_ARG, "font_set_fallback: null paths or lens with count %u", count );
	}
	std::vector<std::string> fonts;
	fonts.reserve( count );
	for( uint32_t k = 0; k < count; ++k )
	{
		if( !paths[k] || !lens[k] )
		{
			return Fail( TR2C_E_INVALID_ARG, "font_set_fallback: path %u is null or empty", k );
		}
		// Rejects U+0000 too: the font manager keys faces by C string.
		if( tr2c_status s = DecodeUtf8( "font_set_fallback", paths[k], lens[k], t_codepoints ) )
		{
			return s;
		}
		fonts.emplace_back( paths[k], lens[k] );
	}
	g_fontManager->SetFallbackChain( fonts );
	return Ok();
}
}
