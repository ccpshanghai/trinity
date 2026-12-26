// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "WithValidRenderContextFixture.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN
#include "ConstantCells.h"
#include "vulkan/Tr2ConstantBufferALVulkan.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <map>
#include <numeric>
#include <ostream>
#include <string>
#include <thread>
#include <vector>
#endif

using namespace Tr2RenderContextEnum;

// Lock, write, Unlock, draw -- twice in one frame, on ONE constant buffer. Both draws must see
// the value that was written for them.
//
// That is how trinity feeds every object its constants: Tr2PerObjectData writes each object's
// matrices into the same Tr2ConstantBufferAL and draws, object after object, inside a single
// frame (FillAndSetConstants). D3D11 renames the buffer on every Lock (MAP_WRITE_DISCARD); dx12
// and metal copy the bytes into a per-frame ring at SetConstants. A backend whose Lock maps the
// same memory in place hands every draw of the frame the LAST object's constants when the GPU
// finally runs them -- and a hull drawn with a booster's matrix, or with the shadow cascade's
// projection, is a hull drawn nowhere. Every draw in the EVE scene on the S23 counted and not one
// pixel appeared (2026-09-10/11); this is the reason.
//
// Two draws with two x offsets: the triangle lands on the LEFT for the first and the RIGHT for
// the second, and both halves have to be red. An in-place Lock draws both on the right.
struct ConstantBufferRename : public WithValidRenderContext
{
};

namespace
{
const uint32_t RT_WIDTH = 64;
const uint32_t RT_HEIGHT = 8;
const uint32_t CLEAR_ARGB = 0xff000000u;
const uint32_t RED_ARGB = 0xffff0000u;

struct PerObjectData
{
	float x;
	float y;
	float padding[2];
};

ALResult CreatePerObjectVS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( PositionOnlyWithPerObjectData.vs )
	};
	auto input = Tr2ShaderSignatureAL()
					 .Add( Tr2VertexDefinition::POSITION, 0, 0, Tr2ShaderPipelineInputAL::FLOAT, 3 )
					 .Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 );
	return shader.Create( VERTEX_SHADER, bytecode, input, "", renderContext );
}

ALResult CreateConstantColorPSForRename( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( ConstantColor.ps )
	};
	return shader.Create( PIXEL_SHADER, bytecode, Tr2ShaderSignatureAL(), "", renderContext );
}

// A small triangle around the origin, x from -0.4 to 0.4; the constant moves it by +-0.5.
const float VERTICES[] = {
	-0.4f, -1.0f, 0.0f,
	 0.0f,  1.0f, 0.0f,
	 0.4f, -1.0f, 0.0f,
};
const uint32_t VB_STRIDE = 3 * sizeof( float );

uint32_t PixelAt( const uint8_t* data, uint32_t pitch, uint32_t x, uint32_t y )
{
	const uint8_t* row = data + size_t( y ) * pitch;
	return 0xff000000u | ( uint32_t( row[x * 4 + 2] ) << 16 ) | ( uint32_t( row[x * 4 + 1] ) << 8 ) | row[x * 4 + 0];
}
}

TEST_F( ConstantBufferRename, TwoDrawsInOneFrameEachSeeTheirOwnConstants )
{
	ENSURE_GPU_OR_SKIP

	Tr2ShaderAL vs, ps;
	ASSERT_HRESULT_SUCCEEDED( CreatePerObjectVS( vs, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPSForRename( ps, *renderContext ) );
	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( VB_STRIDE, sizeof( VERTICES ) / VB_STRIDE, Tr2GpuUsage::VERTEX_BUFFER,
		Tr2CpuUsage::NONE, VERTICES, *renderContext ) );
	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	Tr2ConstantBufferAL cb;
	ASSERT_HRESULT_SUCCEEDED( cb.Create( sizeof( PerObjectData ), *renderContext ) );

	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( RT_WIDTH, RT_HEIGHT, 1, PIXEL_FORMAT_B8G8R8A8_UNORM ),
		Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::READ, *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->PushRenderTarget() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( Tr2TextureAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetViewport( Tr2Viewport( RT_WIDTH, RT_HEIGHT ) ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( CLEARFLAGS_TARGET, CLEAR_ARGB, 1.0f ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, VB_STRIDE ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ZENABLE, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ALPHABLENDENABLE, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_CULLMODE, CULLMODE_NONE ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( TOP_TRIANGLES ) );

	// Object one: shifted left. Lock, write, Unlock, bind, draw -- FillAndSetConstants' exact
	// sequence.
	PerObjectData* data = nullptr;
	ASSERT_HRESULT_SUCCEEDED( cb.Lock( reinterpret_cast<void**>( &data ), *renderContext ) );
	ASSERT_NE( nullptr, data );
	data->x = -0.5f;
	data->y = 0.0f;
	ASSERT_HRESULT_SUCCEEDED( cb.Unlock( *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, VERTEX_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );

	// Object two: the same buffer, shifted right.
	ASSERT_HRESULT_SUCCEEDED( cb.Lock( reinterpret_cast<void**>( &data ), *renderContext ) );
	ASSERT_NE( nullptr, data );
	data->x = 0.5f;
	data->y = 0.0f;
	ASSERT_HRESULT_SUCCEEDED( cb.Unlock( *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, VERTEX_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->PopRenderTarget() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );

	const void* mapped = nullptr;
	uint32_t pitch = 0;
	ASSERT_HRESULT_SUCCEEDED( rt.MapForReading( Tr2TextureSubresource( 0 ), mapped, pitch, *renderContext ) );
	ASSERT_NE( nullptr, mapped );
	const uint8_t* pixels = static_cast<const uint8_t*>( mapped );
	// The triangle's base spans the bottom row; sample there, at the two centres it was moved to.
	const uint32_t y = RT_HEIGHT - 1;
	EXPECT_EQ( RED_ARGB, PixelAt( pixels, pitch, RT_WIDTH / 4, y ) )
		<< "the FIRST draw did not land at its own x: it saw the second object's constants";
	EXPECT_EQ( RED_ARGB, PixelAt( pixels, pitch, 3 * RT_WIDTH / 4, y ) )
		<< "the SECOND draw did not land at its own x";
	rt.UnmapForReading( *renderContext );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( Tr2ConstantBufferAL(), VERTEX_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

// More constant sets in one frame than one descriptor pool holds. The Vulkan AL gives every
// constant change a fresh descriptor set from the frame's pools, 1024 sets a pool; a frame that
// needs more takes another pool. Until 2026-12 it had one pool for every frame in flight, which
// it rebuilt on each program change, and once a frame ran it dry the bound set was rewritten,
// so every later draw read the constants of the frame's last draw. With dynamic uniform buffers
// (vulkanDynamicConstants) the draws share one set and differ in its offsets, so there the test
// covers the offsets and the memory behind them. Here 1,500 draws on one
// buffer, all on the left except draw 1,100, which is on the right; the last draw is on the
// left. Both halves have to be red: the right one only from a set of a pool added in the same
// frame. With the old rewrite, draw 1,100 would read the last draw's x and land on the left.
TEST_F( ConstantBufferRename, MoreConstantSetsInOneFrameThanOnePoolHolds )
{
	ENSURE_GPU_OR_SKIP
	const int DRAWS = 1500;

	// A frame of its own, so that the constant memory and the descriptor pools hold only this
	// test's draws.
	ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
	const int RIGHT_DRAW = 1100;  // past the first pool's 1024 sets, not the last draw

	Tr2ShaderAL vs, ps;
	ASSERT_HRESULT_SUCCEEDED( CreatePerObjectVS( vs, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( CreateConstantColorPSForRename( ps, *renderContext ) );
	Tr2ShaderAL shaders[] = { vs, ps };
	Tr2ShaderProgramAL sp;
	ASSERT_HRESULT_SUCCEEDED( sp.Create( shaders, 2, *renderContext ) );

	Tr2BufferAL vb;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( VB_STRIDE, sizeof( VERTICES ) / VB_STRIDE, Tr2GpuUsage::VERTEX_BUFFER,
		Tr2CpuUsage::NONE, VERTICES, *renderContext ) );
	Tr2VertexDefinition definition;
	definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
	Tr2VertexLayoutAL vertexLayout;
	ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *renderContext ) );

	Tr2ConstantBufferAL cb;
	ASSERT_HRESULT_SUCCEEDED( cb.Create( sizeof( PerObjectData ), *renderContext ) );

	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( RT_WIDTH, RT_HEIGHT, 1, PIXEL_FORMAT_B8G8R8A8_UNORM ),
		Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::READ, *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->PushRenderTarget() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->PushDepthStencil() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetDepthStencil( Tr2TextureAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetViewport( Tr2Viewport( RT_WIDTH, RT_HEIGHT ) ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( CLEARFLAGS_TARGET, CLEAR_ARGB, 1.0f ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, VB_STRIDE ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( sp ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ZENABLE, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_ALPHABLENDENABLE, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderState( RS_CULLMODE, CULLMODE_NONE ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( TOP_TRIANGLES ) );

	for( int i = 0; i < DRAWS; ++i )
	{
		PerObjectData* data = nullptr;
		ASSERT_HRESULT_SUCCEEDED( cb.Lock( reinterpret_cast<void**>( &data ), *renderContext ) );
		ASSERT_NE( nullptr, data );
		data->x = i == RIGHT_DRAW ? 0.5f : -0.5f;
		data->y = 0.0f;
		ASSERT_HRESULT_SUCCEEDED( cb.Unlock( *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, VERTEX_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
	}

	ASSERT_HRESULT_SUCCEEDED( renderContext->PopDepthStencil() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->PopRenderTarget() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );

	const void* mapped = nullptr;
	uint32_t pitch = 0;
	ASSERT_HRESULT_SUCCEEDED( rt.MapForReading( Tr2TextureSubresource( 0 ), mapped, pitch, *renderContext ) );
	ASSERT_NE( nullptr, mapped );
	const uint8_t* pixels = static_cast<const uint8_t*>( mapped );
	const uint32_t y = RT_HEIGHT - 1;
	EXPECT_EQ( RED_ARGB, PixelAt( pixels, pitch, RT_WIDTH / 4, y ) )
		<< "no draw landed on the left: the early draws did not see their own constants";
	EXPECT_EQ( RED_ARGB, PixelAt( pixels, pitch, 3 * RT_WIDTH / 4, y ) )
		<< "draw 1,100, past the first pool's sets, did not land at its own x";
	rt.UnmapForReading( *renderContext );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( Tr2ConstantBufferAL(), VERTEX_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, Tr2BufferAL(), 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );
}

// The tests below are Vulkan only. Some rely on what only this backend and dx11 promise: a Lock
// after SetConstants is seen by the next draw, where dx12 and metal copy at SetConstants. The rest
// use shaders that only Shaders.vulkan has.
#if TRINITY_PLATFORM == TRINITY_VULKAN

namespace
{
// Calls work( i ) on a thread of its own for each i below `count`, and returns when all are done.
// The calls start together, so that they really overlap.
template <typename Work>
void RunOnThreads( int count, const Work& work )
{
	std::atomic<int> ready( 0 );
	std::vector<std::thread> threads;
	for( int i = 0; i < count; ++i )
	{
		threads.emplace_back( [&, i] {
			++ready;
			while( ready < count )
			{
			}
			work( i );
		} );
	}
	for( std::thread& thread : threads )
	{
		thread.join();
	}
}

uint64_t BufferMemoryBytes( const Tr2PrimaryRenderContextAL& renderContext )
{
	const auto stats = renderContext.GetMemoryBlocksVulkan().GetStats();
	uint64_t bytes = 0;
	for( const auto& kind : stats.bytes )
	{
		bytes += std::accumulate( std::begin( kind ), std::end( kind ), uint64_t( 0 ) );
	}
	return bytes;
}
}

// The scene's worker threads fill the per-object constants (EveSpaceScene's
// GetBatchesFromRenderables), each its own buffers. Filling must touch nothing the threads share: a
// buffer that replaces a GPU allocation while it is filled puts the old one on the frame's list of
// pending destroys, which has no lock, and the driver crashes or finds its heap corrupt when that
// list runs, a few frames later. So every buffer is locked often within one frame, on eight threads
// at once, and the frames after it run the list.
TEST_F( ConstantBufferRename, BuffersFilledOnSeveralThreadsTouchNothingShared )
{
	ENSURE_GPU_OR_SKIP
	const int THREADS = 8;
	const int BUFFERS = 64; // for each thread
	const int LOCKS = 48;
	const int ROUNDS = 4;

	for( int round = 0; round < ROUNDS; ++round )
	{
		std::vector<Tr2ConstantBufferAL> buffers( THREADS * BUFFERS );
		for( Tr2ConstantBufferAL& buffer : buffers )
		{
			ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( PerObjectData ), *renderContext ) );
		}

		std::atomic<int> failed( 0 );
		RunOnThreads( THREADS, [&]( int thread ) {
			for( int i = 0; i < LOCKS; ++i )
			{
				for( int b = 0; b < BUFFERS; ++b )
				{
					const PerObjectData contents = { float( thread ), float( i ), { 0.0f, 0.0f } };
					if( FAILED( WriteConstants( buffers[thread * BUFFERS + b], contents, *renderContext ) ) )
					{
						++failed;
					}
				}
			}
		} );
		EXPECT_EQ( 0, failed.load() );

		// As many frames as can be in flight and one more, so that the list of this frame runs.
		buffers.clear();
		for( uint32_t frame = 0; frame <= Tr2PrimaryRenderContextAL::VIRTUAL_FRAMES; ++frame )
		{
			ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		}
	}
}

// The scene's whole cycle: the threads create, fill and replace their buffers, then the render
// thread draws with all of them, frame after frame. Every draw must show what its thread wrote last.
TEST_F( ConstantBufferRename, BuffersFilledOnSeveralThreadsAreDrawnWithTheirOwnContents )
{
	ENSURE_GPU_OR_SKIP
	const int THREADS = 8;
	const int BUFFERS = 16; // for each thread
	const int LOCKS = 12;
	const uint32_t FRAMES = 8;

	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( THREADS * BUFFERS, FRAMES, *renderContext ) );
	Tr2ConstantBufferAL position;
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( position, CellPosition{ ConstantCells::WHOLE_CELL }, *renderContext ) );
	std::vector<Tr2ConstantBufferAL> colors( THREADS * BUFFERS );

	for( uint32_t frame = 0; frame < FRAMES; ++frame )
	{
		std::atomic<int> failed( 0 );
		RunOnThreads( THREADS, [&]( int thread ) {
			for( int b = 0; b < BUFFERS; ++b )
			{
				const uint32_t index = uint32_t( thread * BUFFERS + b );
				// Every other frame in a new buffer, which releases the old one on this thread.
				if( frame % 2 == 0 && FAILED( colors[index].Create( sizeof( CellColor ), *renderContext ) ) )
				{
					++failed;
				}
				for( int i = LOCKS - 1; i >= 0; --i )
				{
					if( FAILED( WriteConstants( colors[index], MakeCellColor( MakeTestArgb( frame, index + i ) ), *renderContext ) ) )
					{
						++failed;
					}
				}
			}
		} );
		ASSERT_EQ( 0, failed.load() );

		ASSERT_HRESULT_SUCCEEDED( cells.Begin( frame == 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
		for( uint32_t index = 0; index < colors.size(); ++index )
		{
			ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( colors[index], PIXEL_SHADER, 0 ) );
			ASSERT_HRESULT_SUCCEEDED( cells.Draw( index, frame ) );
		}
		ASSERT_HRESULT_SUCCEEDED( cells.End() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
	}

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	for( uint32_t frame = 0; frame < FRAMES; ++frame )
	{
		for( uint32_t index = 0; index < colors.size(); ++index )
		{
			cells.Expect( index, frame, MakeTestArgb( frame, index ), ConstantCells::WHOLE_CELL, "a buffer filled on another thread" );
		}
	}
}

// Creating and filling a buffer allocates no memory the GPU can read. The device's allocator would
// be shared by every thread that fills.
TEST_F( ConstantBufferRename, CreatingAndFillingBuffersTakesNoDeviceMemory )
{
	ENSURE_GPU_OR_SKIP
	const uint64_t before = BufferMemoryBytes( *renderContext );
	std::vector<Tr2ConstantBufferAL> buffers( 64 );
	for( Tr2ConstantBufferAL& buffer : buffers )
	{
		ASSERT_HRESULT_SUCCEEDED( buffer.Create( 4096, *renderContext ) );
		for( int i = 0; i < 16; ++i )
		{
			ASSERT_HRESULT_SUCCEEDED( WriteConstants( buffer, PerObjectData{ float( i ) }, *renderContext ) );
		}
	}
	EXPECT_EQ( before, BufferMemoryBytes( *renderContext ) );
}

// ReadCurrentVulkan gives a ray tracing shader record its local constants. The test needs no ray
// tracing, so it covers the devices on which AShaderRecordKeepsTheConstantsOfTableCreation skips.
TEST_F( ConstantBufferRename, ReadCurrentVulkanGivesTheContentsOfTheLastWrite )
{
	ENSURE_GPU_OR_SKIP
	const CellColor first = { 1.0f, 2.0f, 3.0f, 4.0f };
	const CellColor second = { 5.0f, 6.0f, 7.0f, 8.0f };
	Tr2ConstantBufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( buffer, first, *renderContext ) );

	// One float more than the buffer holds, which must stay as it is.
	float read[5] = { 0.0f, 0.0f, 0.0f, 0.0f, -1.0f };
	ASSERT_HRESULT_SUCCEEDED( buffer.TrinityALImpl_GetObject()->ReadCurrentVulkan( read, sizeof( read ) ) );
	EXPECT_EQ( 0, memcmp( read, &first, sizeof( first ) ) ) << "the initial contents";
	EXPECT_EQ( -1.0f, read[4] ) << "read past the end of the buffer";

	ASSERT_HRESULT_SUCCEEDED( WriteConstants( buffer, second, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( buffer.TrinityALImpl_GetObject()->ReadCurrentVulkan( read, sizeof( second ) ) );
	EXPECT_EQ( 0, memcmp( read, &second, sizeof( second ) ) ) << "the contents of the last Lock";

	float part[2] = { 0.0f, -1.0f };
	ASSERT_HRESULT_SUCCEEDED( buffer.TrinityALImpl_GetObject()->ReadCurrentVulkan( part, sizeof( float ) ) );
	EXPECT_EQ( second.r, part[0] );
	EXPECT_EQ( -1.0f, part[1] ) << "read more than was asked for";
}

// A local constant buffer goes into the shader record when the table is created or updated, and
// what is written to the buffer later does not reach the rays traced with that table. The global
// constant buffer is read as every trace is recorded.
TEST_F( ConstantBufferRename, AShaderRecordKeepsTheConstantsOfTableCreation )
{
	ENSURE_GPU_OR_SKIP
	if( !renderContext->GetCaps().SupportsRaytracing() )
	{
		GTEST_SKIP() << "Raytracing not supported on this device";
	}

	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( ShaderRecordConstants.rs )
	};
	const wchar_t* exportNames[] = { L"RayGen_1" };
	const wchar_t* names[] = { L"RayGen" };
	Tr2RtPipelineStateDescriptionAL stateDesc;
	stateDesc.AddShaders( 1, exportNames, Tr2ShaderBytecodeAL( bytecode ), names, 4 * sizeof( float ), Tr2ShaderSignatureAL().Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 1 ) );
	stateDesc.AddGlobalSignature( Tr2ShaderSignatureAL()
									  .Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 )
									  .Add( Tr2ShaderRegisterAL::UAV_BUFFER, 0 ) );
	Tr2RtPipelineStateAL state;
	ASSERT_HRESULT_SUCCEEDED( state.CreateRtPipelineState( stateDesc, *renderContext ) );

	const CellColor recordValues[] = { { 1.0f, 2.0f, 3.0f, 4.0f }, { 5.0f, 6.0f, 7.0f, 8.0f } };
	const CellColor globalValues[] = { { 10.0f, 20.0f, 30.0f, 40.0f }, { 50.0f, 60.0f, 70.0f, 80.0f } };
	Tr2ConstantBufferAL record, global;
	ASSERT_HRESULT_SUCCEEDED( record.Create( sizeof( CellColor ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( global.Create( sizeof( CellColor ), *renderContext ) );

	const int TRACES = 3;
	Tr2BufferAL outputs[TRACES];
	for( Tr2BufferAL& output : outputs )
	{
		ASSERT_HRESULT_SUCCEEDED( output.Create( PIXEL_FORMAT_R32G32B32A32_FLOAT, 2, Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::READ, nullptr, *renderContext ) );
	}

	Tr2RtShaderTableDescriptionAL tableDesc;
	tableDesc.AddRayGenShader( exportNames[0], Tr2RtLocalMaterialDescriptionAL().SetConstants( 1, record ) );
	Tr2RtShaderTableAL table;
	auto trace = [&]( const Tr2BufferAL& output ) -> ALResult {
		FORWARD_HR( renderContext->SetRtPipelineState( state, exportNames[0] ) );
		FORWARD_HR( renderContext->SetUav( COMPUTE_SHADER, 0, output ) );
		return renderContext->DispatchRays( state, table, exportNames[0], 1, 1, 1 );
	};

	ASSERT_HRESULT_SUCCEEDED( WriteConstants( record, recordValues[0], *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( table.Create( tableDesc, state, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( WriteConstants( record, recordValues[1], *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( WriteConstants( global, globalValues[0], *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( global, COMPUTE_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( trace( outputs[0] ) );

	ASSERT_HRESULT_SUCCEEDED( WriteConstants( global, globalValues[1], *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( trace( outputs[1] ) );

	ASSERT_HRESULT_SUCCEEDED( table.Update( tableDesc, state, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( trace( outputs[2] ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( Tr2ConstantBufferAL(), COMPUTE_SHADER, 0 ) );

	const int expectedRecord[TRACES] = { 0, 0, 1 };
	const int expectedGlobal[TRACES] = { 0, 1, 1 };
	for( int i = 0; i < TRACES; ++i )
	{
		const CellColor* data = nullptr;
		ASSERT_HRESULT_SUCCEEDED( outputs[i].MapForReading( data, *renderContext ) );
		EXPECT_EQ( 0, memcmp( &data[0], &recordValues[expectedRecord[i]], sizeof( CellColor ) ) ) << "the shader record of trace " << i << " starts with " << data[0].r;
		EXPECT_EQ( 0, memcmp( &data[1], &globalValues[expectedGlobal[i]], sizeof( CellColor ) ) ) << "the global constants of trace " << i << " start with " << data[1].r;
		outputs[i].UnmapForReading( *renderContext );
	}
}


namespace
{
// How the device's programs declare their constant buffers, which decides how a draw binds them.
enum class ConstantDescriptors
{
	DYNAMIC_OFFSETS, // UNIFORM_BUFFER_DYNAMIC
	STATIC, // UNIFORM_BUFFER
	MIXED, // dynamic offsets for a program with one constant buffer, static for one with more
};

struct ConstantPath
{
	ConstantDescriptors descriptors;
	bool bindingCache; // g_bindingCacheVulkan during the test
};

void PrintTo( const ConstantPath& path, std::ostream* out )
{
	static const char* const names[] = { "dynamic offsets", "static descriptors", "mixed descriptors" };
	*out << names[int( path.descriptors )] << ", binding cache " << ( path.bindingCache ? "on" : "off" );
}

std::string ConstantPathName( const ::testing::TestParamInfo<ConstantPath>& info )
{
	return info.param.bindingCache ? "BindingCacheOn" : "BindingCacheOff";
}

// An environment variable with another value, or without one when `value` is null, until the end of
// the scope.
class ScopedEnvironment
{
public:
	ScopedEnvironment( const char* name, const char* value )
		: m_name( name )
	{
		const char* previous = getenv( name );
		m_wasSet = previous != nullptr;
		m_previous = previous ? previous : "";
		Set( value );
	}

	~ScopedEnvironment()
	{
		Set( m_wasSet ? m_previous.c_str() : nullptr );
	}

	ScopedEnvironment( const ScopedEnvironment& ) = delete;
	ScopedEnvironment& operator=( const ScopedEnvironment& ) = delete;

private:
	void Set( const char* value )
	{
#if defined( _WIN32 )
		// An empty value removes the variable.
		_putenv_s( m_name, value ? value : "" );
#else
		if( value )
		{
			setenv( m_name, value, 1 );
		}
		else
		{
			unsetenv( m_name );
		}
#endif
	}

	const char* const m_name;
	bool m_wasSet = false;
	std::string m_previous;
};

// Creates the suite's device with programs that declare their constants as `descriptors` says.
ALResult CreateDeviceWith( ConstantDescriptors descriptors )
{
	const ScopedEnvironment dynamic( "TRINITY_VULKAN_DYNAMIC_CONSTANTS", descriptors == ConstantDescriptors::STATIC ? "0" : "1" );
	const ScopedEnvironment limit( "TRINITY_VULKAN_DYNAMIC_CONSTANTS_LIMIT", descriptors == ConstantDescriptors::MIXED ? "1" : nullptr );
	if( !WithValidRenderContext::renderContext )
	{
		WithValidRenderContext::SetUpTestCase();
		return S_OK;
	}
	return WithValidRenderContext::renderContext->CreateDevice( 0, WithWindow::GetWindowHandle(), WithValidRenderContext::presentParameters );
}
}

// Every way a draw or dispatch can find its constants: each test runs with dynamic offsets, with
// static descriptors and with both in one device, and with the binding cache on and off. One
// instantiation is one test suite and has one device.
class ConstantBufferPaths : public WithValidRenderContext, public ::testing::WithParamInterface<ConstantPath>
{
public:
	// The first SetUp creates the device, because only a test knows its parameter.
	static void SetUpTestCase()
	{
	}

	static void TearDownTestCase()
	{
		if( renderContext )
		{
			WithValidRenderContext::TearDownTestCase();
		}
	}

protected:
	ConstantBufferPaths()
		: m_previousBindingCache( g_bindingCacheVulkan )
	{
		g_bindingCacheVulkan = GetParam().bindingCache;
	}

	~ConstantBufferPaths()
	{
		g_bindingCacheVulkan = m_previousBindingCache;
	}

	void SetUp() override
	{
		ENSURE_GPU_OR_SKIP
		if( !renderContext )
		{
			CreateDeviceWith( GetParam().descriptors );
			if( IsSkipped() )
			{
				return;
			}
		}
		ASSERT_TRUE( renderContext && renderContext->IsValid() );
		ASSERT_EQ( GetParam().descriptors != ConstantDescriptors::STATIC, renderContext->DynamicConstantsEnabledVulkan() );
		ASSERT_EQ( GetParam().descriptors == ConstantDescriptors::MIXED, renderContext->GetDynamicConstantLimitVulkan() == 1 );
	}

	// Writes `noise` and draws with it NOISE_DRAWS times, into the first cells of `row`. The copies
	// take the first places of the constant memory of a frame that has just begun, so a later draw
	// that wrongly reads a place of an earlier frame or device reads the noise: another color, and
	// a CellPosition that covers the whole cell.
	static ALResult DrawNoise( ConstantCells& cells, Tr2ConstantBufferAL& noise, uint32_t row )
	{
		FORWARD_HR( renderContext->SetConstants( noise, PIXEL_SHADER, 0 ) );
		for( uint32_t i = 0; i < NOISE_DRAWS; ++i )
		{
			FORWARD_HR( WriteConstants( noise, CellColor{ 0.0f, 0.0f, 1.0f, 1.0f }, *renderContext ) );
			FORWARD_HR( cells.Draw( i, row ) );
		}
		return S_OK;
	}
	static constexpr uint32_t NOISE_DRAWS = 4;

private:
	const bool m_previousBindingCache;
};

INSTANTIATE_TEST_SUITE_P( DynamicOffsets, ConstantBufferPaths, ::testing::Values( ConstantPath{ ConstantDescriptors::DYNAMIC_OFFSETS, true }, ConstantPath{ ConstantDescriptors::DYNAMIC_OFFSETS, false } ), ConstantPathName );
INSTANTIATE_TEST_SUITE_P( StaticDescriptors, ConstantBufferPaths, ::testing::Values( ConstantPath{ ConstantDescriptors::STATIC, true }, ConstantPath{ ConstantDescriptors::STATIC, false } ), ConstantPathName );
INSTANTIATE_TEST_SUITE_P( MixedDescriptors, ConstantBufferPaths, ::testing::Values( ConstantPath{ ConstantDescriptors::MIXED, true }, ConstantPath{ ConstantDescriptors::MIXED, false } ), ConstantPathName );

// More draws in one frame than one pool holds constant sets (1,024). With static descriptors each
// draw needs a set of its own, so the later ones come from a pool added in the same frame.
TEST_P( ConstantBufferPaths, EveryDrawOfALongFrameReadsItsOwnContents )
{
	const uint32_t COLUMNS = 50;
	const uint32_t ROWS = 30;
	const auto expected = []( uint32_t draw ) { return MakeTestArgb( draw / 250, draw % 250 ); };
	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( COLUMNS, ROWS, *renderContext ) );
	Tr2ConstantBufferAL position, color;
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( position, CellPosition{ ConstantCells::WHOLE_CELL }, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( color.Create( sizeof( CellColor ), *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( cells.Begin( true ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( color, PIXEL_SHADER, 0 ) );
	for( uint32_t i = 0; i < COLUMNS * ROWS; ++i )
	{
		ASSERT_HRESULT_SUCCEEDED( WriteConstants( color, MakeCellColor( expected( i ) ), *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Draw( i % COLUMNS, i / COLUMNS ) );
	}
	ASSERT_HRESULT_SUCCEEDED( cells.End() );

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	for( uint32_t i = 0; i < COLUMNS * ROWS; ++i )
	{
		cells.Expect( i % COLUMNS, i / COLUMNS, expected( i ), ConstantCells::WHOLE_CELL, "a draw of a long frame" );
	}
}

// Programs made and released over and over in one device, which keeps their pipelines. A new program
// often gets the memory of one that is gone, and must not get its pipeline with it: the pipeline runs
// the other program's shaders. Each program draws another color from the same constants.
TEST_P( ConstantBufferPaths, AProgramMadeWhereAnotherWasDrawsWithItsOwnShaders )
{
	const uint32_t ROUNDS = 96;
	const uint32_t argb = MakeTestArgb( 0, 1 );
	// In an order that does not repeat with the few addresses the allocator goes round, or each
	// address would see one program only.
	const auto programOf = []( uint32_t round ) { return ConstantCells::ProgramId( ( round + round / ConstantCells::PROGRAM_COUNT ) % ConstantCells::PROGRAM_COUNT ); };
	const uint32_t expected[ConstantCells::PROGRAM_COUNT] = { ConstantCells::POSITION_ARGB, argb & 0xffffff00u, argb };
	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( ROUNDS, 1, *renderContext ) );
	Tr2ConstantBufferAL position, color;
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( position, CellPosition{ ConstantCells::WHOLE_CELL }, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( color.Create( sizeof( CellLargeColor ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( WriteLargeColor( color, argb, *renderContext ) );

	std::map<const void*, ConstantCells::ProgramId> drawnFrom;
	uint32_t reused = 0;
	ASSERT_HRESULT_SUCCEEDED( cells.Begin( true ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( color, PIXEL_SHADER, 0 ) );
	for( uint32_t i = 0; i < ROUNDS; ++i )
	{
		const auto program = programOf( i );
		ASSERT_HRESULT_SUCCEEDED( cells.Recreate( program ) );
		const auto before = drawnFrom.find( cells.AddressOf( program ) );
		reused += before != drawnFrom.end() && before->second != program ? 1 : 0;
		drawnFrom[cells.AddressOf( program )] = program;
		ASSERT_HRESULT_SUCCEEDED( cells.Use( program ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Draw( i, 0 ) );
	}
	ASSERT_HRESULT_SUCCEEDED( cells.End() );

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	for( uint32_t i = 0; i < ROUNDS; ++i )
	{
		cells.Expect( i, 0, expected[programOf( i )], ConstantCells::WHOLE_CELL, "a program made anew" );
	}
	if( reused == 0 )
	{
		GTEST_SKIP() << "no program got the memory of another one, so this test shows nothing";
	}
}

// Lock, write, Unlock, draw, again and again after a single SetConstants of each buffer.
TEST_P( ConstantBufferPaths, ALockAfterSetConstantsIsSeenByTheNextDraw )
{
	const uint32_t DRAWS = 16;
	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( DRAWS, 1, *renderContext ) );
	Tr2ConstantBufferAL position, color;
	ASSERT_HRESULT_SUCCEEDED( position.Create( sizeof( CellPosition ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( color.Create( sizeof( CellColor ), *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( cells.Begin( true ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( color, PIXEL_SHADER, 0 ) );
	for( uint32_t i = 0; i < DRAWS; ++i )
	{
		ASSERT_HRESULT_SUCCEEDED( WriteConstants( position, CellPosition{ i % 2 ? ConstantCells::RIGHT_HALF : ConstantCells::WHOLE_CELL }, *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( WriteConstants( color, MakeCellColor( MakeTestArgb( 0, i ) ), *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Draw( i, 0 ) );
	}
	ASSERT_HRESULT_SUCCEEDED( cells.End() );

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	for( uint32_t i = 0; i < DRAWS; ++i )
	{
		cells.Expect( i, 0, MakeTestArgb( 0, i ), i % 2 ? ConstantCells::RIGHT_HALF : ConstantCells::WHOLE_CELL, "a draw after a Lock" );
	}
}

// Two bound buffers of which each Lock changes one: the draw must take the new contents of that one
// and keep the other's.
TEST_P( ConstantBufferPaths, ALockOfOneOfTwoBuffersLeavesTheOther )
{
	const struct
	{
		bool lockPosition;
		bool lockColor;
		float x;
		uint32_t argb;
	} draws[] = {
		{ true, true, ConstantCells::WHOLE_CELL, MakeTestArgb( 0, 1 ) },
		{ true, false, ConstantCells::RIGHT_HALF, MakeTestArgb( 0, 1 ) },
		{ false, true, ConstantCells::RIGHT_HALF, MakeTestArgb( 0, 2 ) },
		{ false, false, ConstantCells::RIGHT_HALF, MakeTestArgb( 0, 2 ) },
		{ true, false, ConstantCells::WHOLE_CELL, MakeTestArgb( 0, 2 ) },
		{ false, true, ConstantCells::WHOLE_CELL, MakeTestArgb( 0, 3 ) },
	};
	const uint32_t DRAWS = uint32_t( sizeof( draws ) / sizeof( draws[0] ) );

	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( DRAWS, 1, *renderContext ) );
	Tr2ConstantBufferAL position, color;
	ASSERT_HRESULT_SUCCEEDED( position.Create( sizeof( CellPosition ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( color.Create( sizeof( CellColor ), *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( cells.Begin( true ) );
	for( uint32_t i = 0; i < DRAWS; ++i )
	{
		if( draws[i].lockPosition )
		{
			ASSERT_HRESULT_SUCCEEDED( WriteConstants( position, CellPosition{ draws[i].x }, *renderContext ) );
		}
		if( draws[i].lockColor )
		{
			ASSERT_HRESULT_SUCCEEDED( WriteConstants( color, MakeCellColor( draws[i].argb ), *renderContext ) );
		}
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( color, PIXEL_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Draw( i, 0 ) );
	}
	ASSERT_HRESULT_SUCCEEDED( cells.End() );

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	for( uint32_t i = 0; i < DRAWS; ++i )
	{
		cells.Expect( i, 0, draws[i].argb, draws[i].x, "two buffers bound" );
	}
}

// Another buffer at the same binding, without any Lock in between, so that nothing but SetConstants
// tells the draws apart. The buffers of one size differ only in where their contents are.
TEST_P( ConstantBufferPaths, ADrawReadsTheBufferSetLast )
{
	const uint32_t sizes[] = { 16, 16, 256, 65536 };
	const uint32_t BUFFERS = uint32_t( sizeof( sizes ) / sizeof( sizes[0] ) );
	const uint32_t order[] = { 0, 1, 2, 0, 3, 1, 0, 2, 3, 0 };
	const uint32_t DRAWS = uint32_t( sizeof( order ) / sizeof( order[0] ) );

	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( DRAWS, 1, *renderContext ) );
	Tr2ConstantBufferAL position, colors[BUFFERS];
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( position, CellPosition{ ConstantCells::RIGHT_HALF }, *renderContext ) );
	for( uint32_t i = 0; i < BUFFERS; ++i )
	{
		ASSERT_HRESULT_SUCCEEDED( colors[i].Create( sizes[i], *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( WriteConstants( colors[i], MakeCellColor( MakeTestArgb( 0, i ) ), *renderContext ) );
	}

	ASSERT_HRESULT_SUCCEEDED( cells.Begin( true ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
	for( uint32_t i = 0; i < DRAWS; ++i )
	{
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( colors[order[i]], PIXEL_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Draw( i, 0 ) );
	}
	ASSERT_HRESULT_SUCCEEDED( cells.End() );

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	for( uint32_t i = 0; i < DRAWS; ++i )
	{
		cells.Expect( i, 0, MakeTestArgb( 0, order[i] ), ConstantCells::RIGHT_HALF, "a replaced buffer" );
	}
}

// A binding that is erased and set again, to the same buffer and to another one, with a Lock or a
// draw of another program while it is erased.
TEST_P( ConstantBufferPaths, ABindingErasedAndSetAgainIsReadAgain )
{
	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( 5, 1, *renderContext ) );
	Tr2ConstantBufferAL position, first, second;
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( position, CellPosition{ ConstantCells::RIGHT_HALF }, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( first, MakeCellColor( MakeTestArgb( 0, 1 ) ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( second, MakeCellColor( MakeTestArgb( 0, 2 ) ), *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( cells.Begin( true ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( first, PIXEL_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Draw( 0, 0 ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( Tr2ConstantBufferAL(), PIXEL_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Use( ConstantCells::POSITION ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Draw( 1, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Use( ConstantCells::POSITION_AND_COLOR ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( first, PIXEL_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Draw( 2, 0 ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( Tr2ConstantBufferAL(), PIXEL_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( second, PIXEL_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Draw( 3, 0 ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( Tr2ConstantBufferAL(), PIXEL_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( WriteConstants( second, MakeCellColor( MakeTestArgb( 0, 3 ) ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( second, PIXEL_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Draw( 4, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.End() );

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	cells.Expect( 0, 0, MakeTestArgb( 0, 1 ), ConstantCells::RIGHT_HALF, "before the erase" );
	cells.Expect( 1, 0, ConstantCells::POSITION_ARGB, ConstantCells::RIGHT_HALF, "the other program while the binding is erased" );
	cells.Expect( 2, 0, MakeTestArgb( 0, 1 ), ConstantCells::RIGHT_HALF, "the same buffer again" );
	cells.Expect( 3, 0, MakeTestArgb( 0, 2 ), ConstantCells::RIGHT_HALF, "another buffer" );
	cells.Expect( 4, 0, MakeTestArgb( 0, 3 ), ConstantCells::RIGHT_HALF, "the same buffer after a Lock" );
}

// Two programs that share the position buffer and take turns. A Lock reaches the program that draws
// first and the one that draws after it, which did not draw since. With MIXED descriptors one
// program uses dynamic offsets and the other static descriptors.
TEST_P( ConstantBufferPaths, AlternatingProgramsBothReadTheCurrentContents )
{
	const uint32_t PAIRS = 8;
	const auto positionOf = []( uint32_t pair ) {
		// Two pairs without a change of the position in a row, then a change.
		return ( pair / 2 ) % 2 ? ConstantCells::RIGHT_HALF : ConstantCells::WHOLE_CELL;
	};

	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( PAIRS * 2, 1, *renderContext ) );
	Tr2ConstantBufferAL position, color;
	ASSERT_HRESULT_SUCCEEDED( position.Create( sizeof( CellPosition ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( color.Create( sizeof( CellColor ), *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( cells.Begin( true ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( color, PIXEL_SHADER, 0 ) );
	for( uint32_t pair = 0; pair < PAIRS; ++pair )
	{
		if( pair % 2 == 0 )
		{
			ASSERT_HRESULT_SUCCEEDED( WriteConstants( position, CellPosition{ positionOf( pair ) }, *renderContext ) );
		}
		ASSERT_HRESULT_SUCCEEDED( WriteConstants( color, MakeCellColor( MakeTestArgb( 0, pair ) ), *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Use( ConstantCells::POSITION ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Draw( pair * 2, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Use( ConstantCells::POSITION_AND_COLOR ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Draw( pair * 2 + 1, 0 ) );
	}
	ASSERT_HRESULT_SUCCEEDED( cells.End() );

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	for( uint32_t pair = 0; pair < PAIRS; ++pair )
	{
		cells.Expect( pair * 2, 0, ConstantCells::POSITION_ARGB, positionOf( pair ), "the program without the color" );
		cells.Expect( pair * 2 + 1, 0, MakeTestArgb( 0, pair ), positionOf( pair ), "the program with the color" );
	}
}

// A Lock hands out the current contents, so a caller may write only a part of them; and a buffer
// created without contents reads as zeros.
TEST_P( ConstantBufferPaths, ALockThatWritesAPartKeepsTheRest )
{
	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( 4, 1, *renderContext ) );
	const float red = 80.0f / 255.0f;
	const float green = 160.0f / 255.0f;
	Tr2ConstantBufferAL position, color, zeros;
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( position, CellPosition{ ConstantCells::WHOLE_CELL }, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( color, MakeCellColor( 0xff102030u ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( zeros.Create( sizeof( CellColor ), *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( cells.Begin( true ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( color, PIXEL_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Draw( 0, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( WriteConstants( color, red, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Draw( 1, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.End() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );

	// In a frame that has not read the buffer yet.
	ASSERT_HRESULT_SUCCEEDED( cells.Begin( false ) );
	CellColor* contents = nullptr;
	ASSERT_HRESULT_SUCCEEDED( color.Lock( reinterpret_cast<void**>( &contents ), *renderContext ) );
	contents->g = green;
	ASSERT_HRESULT_SUCCEEDED( color.Unlock( *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Draw( 2, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( zeros, PIXEL_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Draw( 3, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.End() );

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	cells.Expect( 0, 0, 0xff102030u, ConstantCells::WHOLE_CELL, "the initial contents" );
	cells.Expect( 1, 0, 0xff502030u, ConstantCells::WHOLE_CELL, "after a Lock that wrote red" );
	cells.Expect( 2, 0, 0xff50a030u, ConstantCells::WHOLE_CELL, "after a Lock that wrote green" );
	cells.Expect( 3, 0, 0xff000000u, ConstantCells::WHOLE_CELL, "a buffer created without contents" );
}

// Large buffers arrive whole: the shader reads the first and the last element of 16 KB.
TEST_P( ConstantBufferPaths, LargeBuffersAreReadToTheirEnd )
{
	const uint32_t DRAWS = 12;
	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( DRAWS, 1, *renderContext ) );
	Tr2ConstantBufferAL position, colors[2];
	ASSERT_HRESULT_SUCCEEDED( position.Create( sizeof( CellPosition ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( colors[0].Create( sizeof( CellLargeColor ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( colors[1].Create( 65536, *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( cells.Begin( true ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Use( ConstantCells::POSITION_AND_LARGE_COLOR ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
	for( uint32_t i = 0; i < DRAWS; ++i )
	{
		ASSERT_HRESULT_SUCCEEDED( WriteConstants( position, CellPosition{ i % 3 ? ConstantCells::RIGHT_HALF : ConstantCells::WHOLE_CELL }, *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( WriteLargeColor( colors[i % 2], MakeTestArgb( 0, i ), *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( colors[i % 2], PIXEL_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Draw( i, 0 ) );
	}
	ASSERT_HRESULT_SUCCEEDED( cells.End() );

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	for( uint32_t i = 0; i < DRAWS; ++i )
	{
		cells.Expect( i, 0, MakeTestArgb( 0, i ), i % 3 ? ConstantCells::RIGHT_HALF : ConstantCells::WHOLE_CELL, "a large buffer" );
	}
}

// Buffers written once and read in more frames than can be in flight, while other buffers fill the
// constant memory of every frame first. The position is not even set again after the first frame.
TEST_P( ConstantBufferPaths, ABufferWrittenOnceIsReadInEveryLaterFrame )
{
	const uint32_t FRAMES = 8;
	static_assert( FRAMES > 2 * Tr2PrimaryRenderContextAL::VIRTUAL_FRAMES, "every frame slot has to come round twice" );
	const uint32_t IMMUTABLE_COLUMN = NOISE_DRAWS;
	const uint32_t REUSABLE_COLUMN = NOISE_DRAWS + 1;
	const uint32_t immutableArgb = MakeTestArgb( 0, 1 );
	const uint32_t reusableArgb = MakeTestArgb( 0, 2 );

	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( NOISE_DRAWS + 2, FRAMES, *renderContext ) );
	Tr2ConstantBufferAL position, immutable, reusable, noise;
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( position, CellPosition{ ConstantCells::RIGHT_HALF }, *renderContext, Tr2ConstantUsageAL::IMMUTABLE ) );
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( immutable, MakeCellColor( immutableArgb ), *renderContext, Tr2ConstantUsageAL::IMMUTABLE ) );
	ASSERT_HRESULT_SUCCEEDED( reusable.Create( sizeof( CellColor ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( WriteConstants( reusable, MakeCellColor( reusableArgb ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( noise.Create( sizeof( CellColor ), *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
	for( uint32_t frame = 0; frame < FRAMES; ++frame )
	{
		ASSERT_HRESULT_SUCCEEDED( cells.Begin( frame == 0 ) );
		if( frame > 0 )
		{
			ASSERT_HRESULT_SUCCEEDED( DrawNoise( cells, noise, frame ) );
		}
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( immutable, PIXEL_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Draw( IMMUTABLE_COLUMN, frame ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( reusable, PIXEL_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Draw( REUSABLE_COLUMN, frame ) );
		ASSERT_HRESULT_SUCCEEDED( cells.End() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
	}

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	for( uint32_t frame = 0; frame < FRAMES; ++frame )
	{
		cells.Expect( IMMUTABLE_COLUMN, frame, immutableArgb, ConstantCells::RIGHT_HALF, "an IMMUTABLE buffer, one row per frame" );
		cells.Expect( REUSABLE_COLUMN, frame, reusableArgb, ConstantCells::RIGHT_HALF, "a REUSABLE buffer, one row per frame" );
	}
}

// Reading a render target back submits the frame so far, and the frame goes on. Contents copied
// before the readback stay readable after it, whatever else is copied then.
TEST_P( ConstantBufferPaths, ConstantsStayReadableAfterAFlushInTheFrame )
{
	const uint32_t BEFORE = NOISE_DRAWS;
	const uint32_t AFTER = NOISE_DRAWS + 1;
	const uint32_t LOCKED = NOISE_DRAWS + 2;

	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( NOISE_DRAWS + 3, 1, *renderContext ) );
	Tr2ConstantBufferAL position, color, noise;
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( position, CellPosition{ ConstantCells::RIGHT_HALF }, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( color, MakeCellColor( MakeTestArgb( 0, 1 ) ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( noise.Create( sizeof( CellColor ), *renderContext ) );

	// A frame of its own, in which this test's constants come first.
	ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
	ASSERT_HRESULT_SUCCEEDED( cells.Begin( true ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( color, PIXEL_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Draw( BEFORE, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.End() );

	const auto beforeFlush = renderContext->GetRecordingPointVulkan();
	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	const auto afterFlush = renderContext->GetRecordingPointVulkan();
	ASSERT_EQ( beforeFlush.frame, afterFlush.frame );
	ASSERT_LT( beforeFlush.flushCount, afterFlush.flushCount ) << "the readback did not flush, so this test shows nothing";
	cells.Expect( BEFORE, 0, MakeTestArgb( 0, 1 ), ConstantCells::RIGHT_HALF, "before the flush" );

	ASSERT_HRESULT_SUCCEEDED( cells.Begin( false ) );
	ASSERT_HRESULT_SUCCEEDED( DrawNoise( cells, noise, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( color, PIXEL_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Draw( AFTER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( WriteConstants( color, MakeCellColor( MakeTestArgb( 0, 2 ) ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Draw( LOCKED, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.End() );

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	cells.Expect( AFTER, 0, MakeTestArgb( 0, 1 ), ConstantCells::RIGHT_HALF, "after the flush, not locked again" );
	cells.Expect( LOCKED, 0, MakeTestArgb( 0, 2 ), ConstantCells::RIGHT_HALF, "after the flush and a Lock" );
}

// A device reset destroys the video class of resources and rebuilds the swap chain, and keeps the
// device. Constant buffers are managed and nobody fills them again.
TEST_P( ConstantBufferPaths, ABufferWrittenOnceIsReadAfterDeviceResets )
{
	const uint32_t RESETS = 4; // more than the frames in flight
	const uint32_t COLUMN = NOISE_DRAWS;
	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( NOISE_DRAWS + 1, RESETS + 1, *renderContext ) );
	Tr2ConstantBufferAL position, color, noise;
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( position, CellPosition{ ConstantCells::RIGHT_HALF }, *renderContext, Tr2ConstantUsageAL::IMMUTABLE ) );
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( color, MakeCellColor( MakeTestArgb( 0, 1 ) ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( noise.Create( sizeof( CellColor ), *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
	for( uint32_t i = 0; i <= RESETS; ++i )
	{
		if( i > 0 )
		{
			DestroyDeviceResources( AL_MEMORY_VIDEO );
			ASSERT_HRESULT_SUCCEEDED( renderContext->SetPresentParameters( 0, presentParameters ) );
		}
		ASSERT_HRESULT_SUCCEEDED( cells.Begin( i == 0 ) );
		if( i > 0 )
		{
			ASSERT_HRESULT_SUCCEEDED( DrawNoise( cells, noise, i ) );
		}
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( color, PIXEL_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Draw( COLUMN, i ) );
		ASSERT_HRESULT_SUCCEEDED( cells.End() );
	}

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	for( uint32_t i = 0; i <= RESETS; ++i )
	{
		cells.Expect( COLUMN, i, MakeTestArgb( 0, 1 ), ConstantCells::RIGHT_HALF, "one row per device reset" );
	}
}

// A constant buffer outlives the device it was made on. The buffers are read in the frame with the
// same number on two devices, because the frame number restarts with a device: it alone does not
// tell that the first device's copy is gone.
TEST_P( ConstantBufferPaths, ABufferWrittenOnceIsReadOnANewDeviceInAFrameOfTheSameNumber )
{
	const uint32_t COLUMN = NOISE_DRAWS;
	Tr2ConstantBufferAL position, color, noise;
	uint64_t firstDeviceFrame = 0;
	for( int device = 0; device < 2; ++device )
	{
		// The first one too, for the frame number to be low.
		ASSERT_HRESULT_SUCCEEDED( CreateDeviceWith( GetParam().descriptors ) );
		if( device == 0 )
		{
			ASSERT_HRESULT_SUCCEEDED( CreateConstants( position, CellPosition{ ConstantCells::RIGHT_HALF }, *renderContext, Tr2ConstantUsageAL::IMMUTABLE ) );
			ASSERT_HRESULT_SUCCEEDED( CreateConstants( color, MakeCellColor( MakeTestArgb( 0, 1 ) ), *renderContext ) );
			ASSERT_HRESULT_SUCCEEDED( noise.Create( sizeof( CellColor ), *renderContext ) );
			ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
			firstDeviceFrame = renderContext->GetRecordingFrameNumber();
		}
		else
		{
			ASSERT_TRUE( position.IsValid() && color.IsValid() );
			ASSERT_LE( renderContext->GetRecordingFrameNumber(), firstDeviceFrame );
			while( renderContext->GetRecordingFrameNumber() < firstDeviceFrame )
			{
				ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
			}
		}
		ASSERT_EQ( firstDeviceFrame, renderContext->GetRecordingFrameNumber() );

		// Gone before the device is.
		ConstantCells cells;
		ASSERT_HRESULT_SUCCEEDED( cells.Create( NOISE_DRAWS + 1, 1, *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Begin( true ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
		if( device == 1 )
		{
			ASSERT_HRESULT_SUCCEEDED( DrawNoise( cells, noise, 0 ) );
		}
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( color, PIXEL_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Draw( COLUMN, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( cells.End() );
		ASSERT_HRESULT_SUCCEEDED( cells.Read() );
		cells.Expect( COLUMN, 0, MakeTestArgb( 0, 1 ), ConstantCells::RIGHT_HALF, device == 0 ? "the first device" : "the second device" );
	}
}

// A buffer destroyed while it is bound counts as not set, which with dynamic offsets is defined: the
// shader reads zeros. With static descriptors the shader would read an undefined descriptor.
TEST_P( ConstantBufferPaths, ABoundBufferThatIsDestroyedReadsAsZeros )
{
	if( GetParam().descriptors != ConstantDescriptors::DYNAMIC_OFFSETS )
	{
		GTEST_SKIP() << "Only a program with dynamic offsets may be drawn with a constant buffer missing.";
	}
	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( 2, 1, *renderContext ) );
	Tr2ConstantBufferAL position, color;
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( position, CellPosition{ ConstantCells::RIGHT_HALF }, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( color, MakeCellColor( MakeTestArgb( 0, 1 ) ), *renderContext ) );

	ASSERT_HRESULT_SUCCEEDED( cells.Begin( true ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( color, PIXEL_SHADER, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Draw( 0, 0 ) );
	// What DestroyDeviceResources does to it.
	color.TrinityALImpl_GetObject()->Destroy();
	ASSERT_HRESULT_SUCCEEDED( cells.Draw( 1, 0 ) );
	ASSERT_HRESULT_SUCCEEDED( cells.End() );

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	cells.Expect( 0, 0, MakeTestArgb( 0, 1 ), ConstantCells::RIGHT_HALF, "before the buffer was destroyed" );
	cells.Expect( 1, 0, 0xff000000u, ConstantCells::RIGHT_HALF, "after the buffer was destroyed" );
}

// Dispatches in one frame with a Lock before each but one, and a single SetConstants.
TEST_P( ConstantBufferPaths, EachDispatchReadsTheContentsOfItsLock )
{
	uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( AddConstantToBuffer.cs )
	};
	const auto signature = Tr2ShaderSignatureAL()
							   .Add( Tr2ShaderRegisterAL::UAV_BUFFER, 0 )
							   .Add( Tr2ShaderRegisterAL::SRV_BUFFER, 0 )
							   .Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 1 )
							   .Add( Tr2ShaderThreadGroupSizeAL( 1, 1, 1 ) );
	Tr2ShaderAL shader;
	ASSERT_HRESULT_SUCCEEDED( shader.Create( COMPUTE_SHADER, bytecode, signature, "", *renderContext ) );
	Tr2ShaderProgramAL program;
	ASSERT_HRESULT_SUCCEEDED( program.Create( &shader, 1, *renderContext ) );

	const CellColor inputData = { 1.0f, 2.0f, 3.0f, 4.0f };
	Tr2BufferAL input;
	ASSERT_HRESULT_SUCCEEDED( input.Create( PIXEL_FORMAT_R32G32B32A32_FLOAT, 1, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, &inputData, *renderContext ) );
	Tr2ConstantBufferAL constants;
	ASSERT_HRESULT_SUCCEEDED( constants.Create( sizeof( CellColor ), *renderContext ) );

	const int DISPATCHES = 5;
	const int WITHOUT_LOCK = 3;
	Tr2BufferAL outputs[DISPATCHES];
	for( Tr2BufferAL& output : outputs )
	{
		ASSERT_HRESULT_SUCCEEDED( output.Create( PIXEL_FORMAT_R32G32B32A32_FLOAT, 1, Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::READ, nullptr, *renderContext ) );
	}

	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( program ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( constants, COMPUTE_SHADER, 1 ) );
	for( int i = 0; i < DISPATCHES; ++i )
	{
		if( i != WITHOUT_LOCK )
		{
			const float value = 100.0f * float( i + 1 );
			ASSERT_HRESULT_SUCCEEDED( WriteConstants( constants, CellColor{ value, value, value, value }, *renderContext ) );
		}
		// Both: the first resource set after a dispatch starts from no resources (Tr2ResourceBindings::BeginBatch).
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( COMPUTE_SHADER, 0, input ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( COMPUTE_SHADER, 0, outputs[i] ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->RunComputeShader( 1, 1, 1 ) );
	}
	ASSERT_HRESULT_SUCCEEDED( renderContext->ResetResourceBindings() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( Tr2ConstantBufferAL(), COMPUTE_SHADER, 1 ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( Tr2ShaderProgramAL() ) );

	for( int i = 0; i < DISPATCHES; ++i )
	{
		const float value = 100.0f * float( i == WITHOUT_LOCK ? i : i + 1 );
		const CellColor* data = nullptr;
		ASSERT_HRESULT_SUCCEEDED( outputs[i].MapForReading( data, *renderContext ) );
		EXPECT_EQ( value + inputData.r, data->r ) << "dispatch " << i;
		EXPECT_EQ( value + inputData.a, data->a ) << "dispatch " << i;
		outputs[i].UnmapForReading( *renderContext );
	}
}

#endif
