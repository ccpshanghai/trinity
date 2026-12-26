// Copyright © 2026 CCP ehf.
//
// tr2c textures (tr2c.h). A tr2c_texture* is a Tr2AtlasTexture* holding one reference.
//
// A wrapped render target is a stand-alone Tr2AtlasTexture pointing at the target's AL texture
// (SetRenderTarget, as Tr2Sprite2dScene's layers do). That pointer is raw, so the target is kept
// alive here for as long as anything (a handle, a display list, the scene) holds the atlas texture.

#include "StdAfx.h"
#include "tr2c_internal.h"
#include "Tr2TextureAtlasMan.h"
#include "Tr2TextureAtlas.h"
#include "Tr2AtlasTexture.h"
#include "Tr2RenderTarget.h"

#include <cstring>
#include <string>
#include <vector>

using namespace Tr2RenderContextEnum;

namespace tr2c
{
namespace
{
Tr2AtlasTexture* TexOf( tr2c_texture* t )
{
	return reinterpret_cast<Tr2AtlasTexture*>( t );
}

struct WrappedTexture
{
	// Declared first so the atlas texture, which points into it, goes first.
	Tr2RenderTargetPtr target;
	Tr2AtlasTexturePtr texture;
};

// Render thread only. Never destroyed: Blue objects must not be released by static
// destructors after the engine has shut down.
std::vector<WrappedTexture>& Wrapped()
{
	static auto* wrapped = new std::vector<WrappedTexture>;
	return *wrapped;
}

WrappedTexture* FindWrapped( Tr2AtlasTexture* tex )
{
	for( WrappedTexture& w : Wrapped() )
	{
		if( static_cast<Tr2AtlasTexture*>( w.texture ) == tex )
		{
			return &w;
		}
	}
	return nullptr;
}

// The target may switch between its own and an attached AL texture, and be recreated at another
// size; the atlas texture caches both pointer and size.
void Refresh( WrappedTexture& w )
{
	Tr2TextureAL& al = w.target->GetRenderTarget();
	if( !w.target->IsValid() )
	{
		return;
	}
	if( w.texture->GetRenderTarget() != &al || w.texture->GetWidth() != al.GetWidth() || w.texture->GetHeight() != al.GetHeight() )
	{
		w.texture->SetRenderTarget( &al );
	}
}
}

void ReapWrappedTextures()
{
	std::vector<WrappedTexture>& wrapped = Wrapped();
	for( size_t i = 0; i < wrapped.size(); )
	{
		// Only this list still references it. The atlas texture reaches IRoot through several bases;
		// the cast picks one and keeps the call virtual.
		const BlueAsyncRes* res = static_cast<Tr2AtlasTexture*>( wrapped[i].texture );
		if( res->GetRefCount() <= 1 )
		{
			wrapped.erase( wrapped.begin() + ptrdiff_t( i ) );
		}
		else
		{
			++i;
		}
	}
}

void RefreshWrappedTexture( tr2c_texture* t )
{
	if( t && !Wrapped().empty() )
	{
		if( WrappedTexture* w = FindWrapped( TexOf( t ) ) )
		{
			Refresh( *w );
		}
	}
}

tr2c_status TextureWrapNative( void* native, uint32_t flags, tr2c_texture** out )
{
	if( tr2c_status s = Guard( "texture_wrap_native" ) )
	{
		return s;
	}
	if( !out || !native )
	{
		return Fail( TR2C_E_INVALID_ARG, "texture_wrap_native: null argument" );
	}
	*out = nullptr;
	if( flags & TR2C_TEXTURE_WRAP_FLIP_V )
	{
		// The atlas texture's texture window cannot be flipped from here; callers flip their uvs.
		return Fail( TR2C_E_INVALID_ARG, "texture_wrap_native: TR2C_TEXTURE_WRAP_FLIP_V is not supported; flip the uvs instead" );
	}
	if( flags )
	{
		return Fail( TR2C_E_INVALID_ARG, "texture_wrap_native: unknown flags 0x%x", flags );
	}
	Tr2RenderTargetPtr target = BlueCastPtr( static_cast<IRoot*>( native ) );
	if( !target )
	{
		return Fail( TR2C_E_INVALID_ARG, "texture_wrap_native: the object is not a Tr2RenderTarget" );
	}
	ReapWrappedTextures();
	WrappedTexture w;
	w.target = target;
	w.texture.CreateInstance();
	if( !w.texture )
	{
		return Fail( TR2C_E_OUT_OF_MEMORY, "texture_wrap_native: out of memory" );
	}
	// Ready from the start, at the target's current size (0 x 0 until the target exists).
	w.texture->SetRenderTarget( &target->GetRenderTarget() );
	Wrapped().push_back( w );
	Tr2AtlasTexturePtr handle = w.texture;
	*out = reinterpret_cast<tr2c_texture*>( handle.Detach() );
	return Ok();
}

tr2c_status TextureLoad( const char* res_path, uint32_t len, tr2c_texture** out )
{
	if( tr2c_status s = Guard( "texture_load" ) )
	{
		return s;
	}
	if( !out || !res_path || !len )
	{
		return Fail( TR2C_E_INVALID_ARG, "texture_load: null or empty argument" );
	}
	*out = nullptr;
	const std::string path( res_path, len );
	if( path.find( '\0' ) != std::string::npos )
	{
		return Fail( TR2C_E_INVALID_ARG, "texture_load: NUL in path" );
	}
	// Asynchronous: texture_state reports LOADING until the resource manager is done.
	Tr2AtlasTexturePtr tex;
	BeResMan->GetResource( path, "atlas", tex );
	if( !tex )
	{
		return Fail( TR2C_E_NOT_FOUND, "texture_load: no resource for '%s'", path.c_str() );
	}
	*out = reinterpret_cast<tr2c_texture*>( tex.Detach() );
	return Ok();
}

tr2c_status TextureCreateBgra( uint32_t w, uint32_t h, const void* pixels, uint32_t pitch, tr2c_texture** out )
{
	if( tr2c_status s = Guard( "texture_create_bgra" ) )
	{
		return s;
	}
	if( !out || !pixels || !w || !h )
	{
		return Fail( TR2C_E_INVALID_ARG, "texture_create_bgra: null argument or empty size" );
	}
	*out = nullptr;
	if( uint64_t( pitch ) < uint64_t( w ) * 4 )
	{
		return Fail( TR2C_E_INVALID_ARG, "texture_create_bgra: pitch %u is less than width * 4 (%u)", pitch, w * 4 );
	}
	// Same path as Tr2FontManager's glyph upload.
	Tr2TextureAtlas* atlas = g_textureAtlasMan ? g_textureAtlasMan->FindAtlas( PIXEL_FORMAT_B8G8R8A8_UNORM ) : nullptr;
	if( !atlas )
	{
		return Fail( TR2C_E_ENGINE, "texture_create_bgra: no BGRA texture atlas" );
	}
	Tr2AtlasTexturePtr tex;
	atlas->CreateTexture( w, h, Tr2TextureAtlas::ATT_DEFAULT, &tex );
	if( !tex )
	{
		return Fail( TR2C_E_ENGINE, "texture_create_bgra: CreateTexture(%u, %u) failed", w, h );
	}
	// Lock the texture together with the atlas margin around it and fill the margin by
	// replicating the edge texels (clamp-to-edge). Bilinear sampling at the window edge
	// reads the margin; the atlas memory is not initialised (undefined on Metal).
	void* dest = nullptr;
	unsigned int destPitch = 0;
	unsigned int margin = 0;
	if( !tex->LockBufferAndMargin( dest, destPitch, margin ) || !dest )
	{
		return Fail( TR2C_E_ENGINE, "texture_create_bgra: LockBufferAndMargin failed" );
	}
	const size_t rowBytes = size_t( w ) * 4;
	const size_t fullW = size_t( w ) + 2 * size_t( margin );
	if( destPitch < fullW * 4 )
	{
		tex->UnlockBuffer();
		return Fail( TR2C_E_ENGINE, "texture_create_bgra: locked pitch %u is less than %zu", destPitch, fullW * 4 );
	}
	uint8_t* base = static_cast<uint8_t*>( dest );
	for( uint32_t y = 0; y < h; ++y )
	{
		uint8_t* row = base + ( size_t( y ) + margin ) * destPitch;
		std::memcpy( row + size_t( margin ) * 4, static_cast<const uint8_t*>( pixels ) + size_t( y ) * pitch, rowBytes );
		const uint8_t* first = row + size_t( margin ) * 4;
		const uint8_t* last = first + rowBytes - 4;
		for( uint32_t m = 0; m < margin; ++m )
		{
			std::memcpy( row + size_t( m ) * 4, first, 4 );
			std::memcpy( row + ( size_t( margin ) + w + m ) * 4, last, 4 );
		}
	}
	// Top and bottom margin rows (corners included) copy the first and last full rows.
	const size_t fullRowBytes = fullW * 4;
	for( uint32_t m = 0; m < margin; ++m )
	{
		std::memcpy( base + size_t( m ) * destPitch, base + size_t( margin ) * destPitch, fullRowBytes );
		std::memcpy( base + ( size_t( margin ) + h + m ) * destPitch, base + ( size_t( margin ) + h - 1 ) * destPitch, fullRowBytes );
	}
	tex->UnlockBuffer();
	*out = reinterpret_cast<tr2c_texture*>( tex.Detach() );
	return Ok();
}

tr2c_status TextureState( tr2c_texture* t, int32_t* out_state, uint32_t* out_w, uint32_t* out_h )
{
	if( tr2c_status s = Guard( "texture_state" ) )
	{
		return s;
	}
	if( !t || !out_state )
	{
		return Fail( TR2C_E_INVALID_ARG, "texture_state: null argument" );
	}
	Tr2AtlasTexture* tex = TexOf( t );
	uint32_t w = 0;
	uint32_t h = 0;
	WrappedTexture* wrapped = Wrapped().empty() ? nullptr : FindWrapped( tex );
	if( wrapped )
	{
		Refresh( *wrapped );
	}
	if( wrapped && !wrapped->target->IsValid() )
	{
		// The render target has no texture yet (or lost it with the device).
		*out_state = TR2C_TEXTURE_LOADING;
	}
	else if( tex->IsLoading() )
	{
		*out_state = TR2C_TEXTURE_LOADING;
	}
	else if( tex->IsGood() || ( tex->GetTexture() && tex->GetWidth() ) )
	{
		// A texture made with texture_create_bgra has its pixels without going through a load.
		*out_state = TR2C_TEXTURE_READY;
		w = tex->GetWidth();
		h = tex->GetHeight();
	}
	else
	{
		*out_state = TR2C_TEXTURE_FAILED;
	}
	if( out_w )
	{
		*out_w = w;
	}
	if( out_h )
	{
		*out_h = h;
	}
	return Ok();
}

tr2c_status TextureRelease( tr2c_texture* t )
{
	if( tr2c_status s = Guard( "texture_release" ) )
	{
		return s;
	}
	if( t )
	{
		NoteChanged( t );
		{
			Tr2AtlasTexturePtr tex;
			tex.Attach( TexOf( t ) ); // drops the handle's reference
		}
		ReapWrappedTextures();
	}
	return Ok();
}
}
