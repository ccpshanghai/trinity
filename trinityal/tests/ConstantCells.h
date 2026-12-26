// Copyright © 2026 CCP ehf.

// Shows on screen which constants a draw read: a render target divided into small cells, where one
// draw fills one cell from its constant buffers alone. Vulkan only, because the pixel shaders that
// read a color from constants exist only in Shaders.vulkan.

#pragma once
#ifndef ConstantCells_H
#define ConstantCells_H

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include <cstring>
#include <vector>

// The vertex shader's constants (b0 of the vertex stage).
struct CellPosition
{
	float x; // ConstantCells::WHOLE_CELL or ConstantCells::RIGHT_HALF
	float y;
	float padding[2];
};

// The pixel shader's constants (b0 of the pixel stage).
struct CellColor
{
	float r, g, b, a;
};

// The pixel shader's constants for ConstantCells::POSITION_AND_LARGE_COLOR, which takes red and
// green from the first element and blue from the last.
struct CellLargeColor
{
	CellColor colors[1024];
};

inline CellColor MakeCellColor( uint32_t argb )
{
	return { float( ( argb >> 16 ) & 0xff ) / 255.0f, float( ( argb >> 8 ) & 0xff ) / 255.0f, float( argb & 0xff ) / 255.0f, 1.0f };
}

// A color that no other index below 256 and no other frame below 12 has, and that is neither
// ConstantCells::CLEAR_ARGB nor ConstantCells::POSITION_ARGB.
inline uint32_t MakeTestArgb( uint32_t frame, uint32_t index )
{
	return 0xff000000u | ( ( 10 + frame * 20 ) << 16 ) | ( index << 8 ) | 0xc8u;
}

// Creates `buffer` holding `contents`.
template <typename T>
ALResult CreateConstants( Tr2ConstantBufferAL& buffer, const T& contents, Tr2PrimaryRenderContextAL& renderContext, Tr2ConstantUsageAL::Type usage = Tr2ConstantUsageAL::REUSABLE )
{
	return buffer.Create( sizeof( T ), usage, &contents, renderContext );
}

// Locks `buffer`, overwrites its first sizeof( T ) bytes and unlocks it.
template <typename T>
ALResult WriteConstants( Tr2ConstantBufferAL& buffer, const T& contents, Tr2RenderContextAL& renderContext )
{
	void* data = nullptr;
	FORWARD_HR( buffer.Lock( &data, renderContext ) );
	memcpy( data, &contents, sizeof( T ) );
	return buffer.Unlock( renderContext );
}

// Locks a `buffer` of at least sizeof( CellLargeColor ) bytes, writes only the two elements the
// shader reads and unlocks it.
inline ALResult WriteLargeColor( Tr2ConstantBufferAL& buffer, uint32_t argb, Tr2RenderContextAL& renderContext )
{
	const CellColor color = MakeCellColor( argb );
	void* data = nullptr;
	FORWARD_HR( buffer.Lock( &data, renderContext ) );
	CellColor* colors = static_cast<CellLargeColor*>( data )->colors;
	colors[0] = { color.r, color.g, 0.0f, 0.0f };
	colors[1023] = { 0.0f, 0.0f, color.b, color.a };
	return buffer.Unlock( renderContext );
}

class ConstantCells
{
public:
	enum ProgramId
	{
		POSITION, // reads CellPosition and draws POSITION_ARGB
		POSITION_AND_COLOR, // reads CellPosition and CellColor
		POSITION_AND_LARGE_COLOR, // reads CellPosition and CellLargeColor
		PROGRAM_COUNT
	};

	static constexpr uint32_t CLEAR_ARGB = 0xff204060u;
	static constexpr uint32_t POSITION_ARGB = 0xffff0000u;

	// CellPosition::x: the draw covers all of its cell, or only the right half.
	static constexpr float WHOLE_CELL = 0.0f;
	static constexpr float RIGHT_HALF = 1.0f;

	ConstantCells() = default;
	ConstantCells( const ConstantCells& ) = delete;
	ConstantCells& operator=( const ConstantCells& ) = delete;

	// Unbinds everything the cells and their draws bound, constant buffers included.
	~ConstantCells()
	{
		if( !m_renderContext || !m_renderContext->IsRecordingFrameVulkan() )
		{
			return;
		}
		m_renderContext->SetConstants( Tr2ConstantBufferAL(), Tr2RenderContextEnum::VERTEX_SHADER, 0 );
		m_renderContext->SetConstants( Tr2ConstantBufferAL(), Tr2RenderContextEnum::PIXEL_SHADER, 0 );
		m_renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 );
		m_renderContext->SetShaderProgram( Tr2ShaderProgramAL() );
	}

	ALResult Create( uint32_t columns, uint32_t rows, Tr2PrimaryRenderContextAL& renderContext )
	{
		using namespace Tr2RenderContextEnum;

		m_renderContext = &renderContext;
		m_columns = columns;
		m_rows = rows;

		uint8_t positionBytecode[] = {
#include INCLUDE_SHADER_CODE( PositionOnlyWithPerObjectData.vs )
		};
		uint8_t redBytecode[] = {
#include INCLUDE_SHADER_CODE( ConstantColor.ps )
		};
		uint8_t colorBytecode[] = {
#include INCLUDE_SHADER_CODE( ColorFromConstant.ps )
		};
		uint8_t largeColorBytecode[] = {
#include INCLUDE_SHADER_CODE( ColorFromLargeConstants.ps )
		};
		const auto positionInput = Tr2ShaderSignatureAL()
									   .Add( Tr2VertexDefinition::POSITION, 0, 0, Tr2ShaderPipelineInputAL::FLOAT, 3 )
									   .Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 );
		const auto colorInput = Tr2ShaderSignatureAL().Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 );

		FORWARD_HR( m_vertexShader.Create( VERTEX_SHADER, positionBytecode, positionInput, "", renderContext ) );
		FORWARD_HR( m_pixelShaders[POSITION].Create( PIXEL_SHADER, redBytecode, Tr2ShaderSignatureAL(), "", renderContext ) );
		FORWARD_HR( m_pixelShaders[POSITION_AND_COLOR].Create( PIXEL_SHADER, colorBytecode, colorInput, "", renderContext ) );
		FORWARD_HR( m_pixelShaders[POSITION_AND_LARGE_COLOR].Create( PIXEL_SHADER, largeColorBytecode, colorInput, "", renderContext ) );
		for( int i = 0; i < PROGRAM_COUNT; ++i )
		{
			FORWARD_HR( CreateProgram( ProgramId( i ) ) );
		}

		// Covers the whole viewport, whose edges cut off the rest. CellPosition::x of 1 moves its
		// left edge to the middle of the viewport.
		const float vertices[] = {
			-1.0f, -1.0f, 0.0f,
			-1.0f, 3.0f, 0.0f,
			3.0f, -1.0f, 0.0f,
		};
		FORWARD_HR( m_vertices.Create( VERTEX_STRIDE, 3, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, renderContext ) );
		Tr2VertexDefinition definition;
		definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
		FORWARD_HR( m_vertexLayout.Create( definition, renderContext ) );

		return m_target.Create( Tr2BitmapDimensions( columns * CELL_SIZE, rows * CELL_SIZE, 1, PIXEL_FORMAT_B8G8R8A8_UNORM ),
			Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::READ, renderContext );
	}

	// Starts drawing into the cells with POSITION_AND_COLOR. Without `clear` they keep what earlier
	// draws left in them, also those of earlier frames. Leaves the bound constant buffers alone.
	ALResult Begin( bool clear )
	{
		using namespace Tr2RenderContextEnum;

		FORWARD_HR( m_renderContext->BeginScene() );
		FORWARD_HR( m_renderContext->PushRenderTarget() );
		FORWARD_HR( m_renderContext->SetRenderTarget( m_target ) );
		FORWARD_HR( m_renderContext->PushDepthStencil() );
		FORWARD_HR( m_renderContext->SetDepthStencil( Tr2TextureAL() ) );
		if( clear )
		{
			FORWARD_HR( m_renderContext->Clear( CLEARFLAGS_TARGET, CLEAR_ARGB, 1.0f ) );
		}
		FORWARD_HR( m_renderContext->SetStreamSource( 0, m_vertices, 0, VERTEX_STRIDE ) );
		FORWARD_HR( m_renderContext->SetVertexLayout( m_vertexLayout ) );
		FORWARD_HR( m_renderContext->SetRenderState( RS_ZENABLE, 0 ) );
		FORWARD_HR( m_renderContext->SetRenderState( RS_ALPHABLENDENABLE, 0 ) );
		FORWARD_HR( m_renderContext->SetRenderState( RS_CULLMODE, CULLMODE_NONE ) );
		FORWARD_HR( m_renderContext->SetTopology( TOP_TRIANGLES ) );
		return Use( POSITION_AND_COLOR );
	}

	// The program of the draws that follow.
	ALResult Use( ProgramId program )
	{
		return m_renderContext->SetShaderProgram( m_programs[program] );
	}

	// Releases every program and makes this one again from the same shaders, so that it can get the
	// memory of another. The others cannot be drawn with until they are made again too, and the
	// render context has no program until Use.
	ALResult Recreate( ProgramId program )
	{
		FORWARD_HR( m_renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
		for( Tr2ShaderProgramAL& old : m_programs )
		{
			old = Tr2ShaderProgramAL();
		}
		return CreateProgram( program );
	}

	// Where the program's object is in memory.
	const void* AddressOf( ProgramId program ) const
	{
		return m_programs[program].TrinityALImpl_GetObject();
	}

	// Fills one cell with the constants bound now.
	ALResult Draw( uint32_t column, uint32_t row )
	{
		Tr2Viewport viewport( CELL_SIZE, CELL_SIZE );
		viewport.m_x = float( column * CELL_SIZE );
		viewport.m_y = float( row * CELL_SIZE );
		FORWARD_HR( m_renderContext->SetViewport( viewport ) );
		return m_renderContext->DrawPrimitive( 0, 1 );
	}

	ALResult End()
	{
		FORWARD_HR( m_renderContext->PopDepthStencil() );
		FORWARD_HR( m_renderContext->PopRenderTarget() );
		return m_renderContext->EndScene();
	}

	// Copies the cells' pixels for Expect. Submits what the frame has recorded so far and waits
	// for it; the frame goes on recording afterwards. Call it after End.
	ALResult Read()
	{
		const void* mapped = nullptr;
		uint32_t pitch = 0;
		FORWARD_HR( m_target.MapForReading( Tr2TextureSubresource( 0 ), mapped, pitch, *m_renderContext ) );
		const uint32_t width = m_columns * CELL_SIZE;
		const uint32_t height = m_rows * CELL_SIZE;
		m_pixels.resize( size_t( width ) * height );
		for( uint32_t y = 0; y < height; ++y )
		{
			memcpy( &m_pixels[size_t( y ) * width], static_cast<const uint8_t*>( mapped ) + size_t( y ) * pitch, width * sizeof( uint32_t ) );
		}
		m_target.UnmapForReading( *m_renderContext );
		return S_OK;
	}

	// Checks, in the pixels of the last Read, that the draw into the cell read a CellPosition with
	// this `x` and a color of `argb`.
	void Expect( uint32_t column, uint32_t row, uint32_t argb, float x, const char* what ) const
	{
		EXPECT_EQ( x == RIGHT_HALF ? CLEAR_ARGB : argb, PixelAt( column, row, 0 ) ) << what << ": left edge of column " << column << ", row " << row;
		EXPECT_EQ( argb, PixelAt( column, row, CELL_SIZE - 1 ) ) << what << ": right edge of column " << column << ", row " << row;
	}

private:
	static constexpr uint32_t CELL_SIZE = 4;
	static constexpr uint32_t VERTEX_STRIDE = 3 * sizeof( float );

	ALResult CreateProgram( ProgramId program )
	{
		Tr2ShaderAL shaders[] = { m_vertexShader, m_pixelShaders[program] };
		return m_programs[program].Create( shaders, 2, *m_renderContext );
	}

	uint32_t PixelAt( uint32_t column, uint32_t row, uint32_t x ) const
	{
		const size_t y = size_t( row ) * CELL_SIZE + CELL_SIZE / 2;
		return 0xff000000u | m_pixels[y * m_columns * CELL_SIZE + column * CELL_SIZE + x];
	}

	Tr2PrimaryRenderContextAL* m_renderContext = nullptr;
	uint32_t m_columns = 0;
	uint32_t m_rows = 0;
	Tr2ShaderAL m_vertexShader;
	Tr2ShaderAL m_pixelShaders[PROGRAM_COUNT];
	Tr2ShaderProgramAL m_programs[PROGRAM_COUNT];
	Tr2BufferAL m_vertices;
	Tr2VertexLayoutAL m_vertexLayout;
	Tr2TextureAL m_target;
	std::vector<uint32_t> m_pixels;
};

#endif

#endif
