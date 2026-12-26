// Copyright © 2023 CCP ehf.

#pragma once

#include "../Tr2RenderContextEnum.h"

#if ( TRINITY_PLATFORM == TRINITY_METAL )

#define TRINITY_PLATFORM_SUPPORTS_BUFFER_SHADER_RESOURCES 1
#define TRINITY_PLATFORM_SUPPORTS_BUFFER_COUNTERS 0
#define TRINITY_PLATFORM_SUPPORTS_UNORDERED_ACCESS 1
#define TRINITY_PLATFORM_SUPPORTS_COMPUTE 1
#define TRINITY_PLATFORM_SUPPORTS_TEXTURE_ARRAYS 1
#define TRINITY_PLATFORM_SUPPORTS_MSAA_SAMPLE 1
#define TRINITY_PLATFORM_SUPPORTS_RENDER_PASS_HINTS 1
#define TRINITY_PLATFORM_IS_LOW_PERFORMACE 0
#define TRINITY_PLATFORM_MAX_CONSTANT_BUFFER_SIZE ( 4 * 1024 )
#define TRINITY_PLATFORM_SUPPORTS_PARALLEL_CONTEXTS 1
#define TRINITY_PLATFORM_SUPPORTS_HEAP_VIEW 1
#define TRINITY_PLATFORM_SUPPORTS_RAY_TRACING 1
#define TRINITY_PLATFORM_SUPPORTS_ASTC_TEXTURES 1

class Tr2CapsAL
{
public:
	// Whether a texture of this format can be bound as a storage image (UAV). Formats that cannot
	// are written through a wider format instead.
	bool SupportsStorageImage( Tr2RenderContextEnum::PixelFormat format ) const
	{
		return format != Tr2RenderContextEnum::PIXEL_FORMAT_R11G11B10_FLOAT || m_supportsRg11b10StorageImage;
	}
	bool SupportsFloat16() const;
	bool SupportsGpuBuffer() const;
	bool SupportsStandaloneSwapChain() const;
	bool SupportsVertexShaderTextures() const;
	bool SupportsVariableRefreshRate() const;
	bool SupportsRaytracing() const;
	// ASTC sampling, the one M3 asks about. A capability, not a platform (spec D7): the answer
	// differs between two Metal devices, so a compile-time #if would be wrong even here.
	bool SupportsAstcTextures() const;

	bool m_supportsRaytracing;
	bool m_supportsAstcTextures;
	// Shaders can write RG11B10Float from Apple3 on and on every Mac GPU, but not in the iOS
	// Simulator, whose device is like an Apple2.
	bool m_supportsRg11b10StorageImage;

	Tr2CapsAL();
	Tr2CapsAL( const Tr2CapsAL& other );

	Tr2CapsAL& operator=( const Tr2CapsAL& other );
};

#endif
