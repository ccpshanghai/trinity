// Copyright © 2023 CCP ehf.

#pragma once
#ifndef Tr2ImageIOHelpers_H
#define Tr2ImageIOHelpers_H

#include <string>
#include <string_view>

class Tr2ImageHandler;
struct ICcpStream;

namespace Tr2ImageIOHelpers
{

bool CreateTexture(
	ImageIO::HostBitmap& ih,
	Tr2TextureAL& out,
	uint32_t& memoryUse,
	Tr2PrimaryRenderContext& renderContext,
	Tr2RenderContextEnum::BufferUsage usage = Tr2RenderContextEnum::USAGE_CPU_READ );

bool Create2DTexture(
	ImageIO::HostBitmap& ih,
	Tr2TextureAL& out,
	uint32_t& memoryUse,
	Tr2PrimaryRenderContext& renderContext,
	Tr2RenderContextEnum::BufferUsage usage = Tr2RenderContextEnum::USAGE_CPU_READ );

bool CopyToTexture(
	ImageIO::HostBitmap& ih,
	Tr2TextureAL& texture,
	unsigned int x,
	unsigned int y,
	unsigned int margin,
	Tr2RenderContext& renderContext );

void AddMargin( const Tr2RenderContextEnum::PixelFormat format,
				const unsigned char* source,
				const unsigned width,
				const unsigned height,
				const unsigned margin,
				std::vector<unsigned char>& output,
				unsigned& outputPitch );

// The file name's extension without the dot. Empty when the name has none. The view points into
// `path`.
std::wstring_view GetFileExtension( std::wstring_view path );

// The name to give ImageIO for decoding the file `path` read from `stream`. ImageIO picks its
// handler by the name's extension, while a res alias can keep an old name, such as a .png path
// whose file holds DDS data. When `path` names a dds, ktx2, ktx, png, jpg, jpeg, bmp or tga file and
// the stream starts with the signature of another of those formats, the result has that format's
// extension and an info line is logged. Otherwise it is `path`. TGA has no signature. Reads the
// stream's first bytes and leaves it at the position it had.
std::wstring GetDecodeName( const std::wstring& path, ICcpStream& stream );
}

#endif