// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

// How often constants are copied into the frame's memory, and when that memory is used again, read
// from Tr2FrameConstantsVulkan itself. What the draws then show is ConstantBufferRename.cpp's part.
#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "ConstantCells.h"
#include "WithValidRenderContextFixture.h"
#include "vulkan/Tr2ConstantBufferALVulkan.h"
#include "vulkan/Tr2FrameConstantsVulkan.h"

#include <algorithm>
#include <map>
#include <thread>
#include <vector>

using namespace Tr2RenderContextEnum;
using TrinityALImpl::ConstantPlacementVulkan;
using TrinityALImpl::Tr2FrameConstantsVulkan;

struct FrameConstantsVulkan : public WithValidRenderContext
{
	// Copies `buffer`, whether or not its contents changed since the last copy.
	static ALResult CommitAgain( Tr2ConstantBufferAL& buffer, ConstantPlacementVulkan& placement )
	{
		void* data = nullptr;
		FORWARD_HR( buffer.Lock( &data, *renderContext ) );
		FORWARD_HR( buffer.Unlock( *renderContext ) );
		return Commit( buffer, placement );
	}

	static ALResult Commit( const Tr2ConstantBufferAL& buffer, ConstantPlacementVulkan& placement )
	{
		return renderContext->GetFrameConstantsVulkan().Commit( *buffer.TrinityALImpl_GetObject(), placement, *renderContext );
	}
};

namespace
{
bool SamePlace( const ConstantPlacementVulkan& a, const ConstantPlacementVulkan& b )
{
	return a.buffer == b.buffer && a.offset == b.offset;
}
}

// A buffer is copied once a frame however many draws read it, and once more for the first draw
// after a Lock. A flush in the frame, a Lock no draw follows and a bound buffer the program does
// not read cost no copy.
TEST_F( FrameConstantsVulkan, ABufferIsCopiedOncePerFrameAndOncePerLock )
{
	ENSURE_GPU_OR_SKIP
	const uint32_t DRAWS = 8;
	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( DRAWS, 1, *renderContext ) );
	Tr2ConstantBufferAL position, color;
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( position, CellPosition{ ConstantCells::WHOLE_CELL }, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( color.Create( 256, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );

	const Tr2FrameConstantsVulkan& constants = renderContext->GetFrameConstantsVulkan();
	uint64_t copies = constants.GetCopyCount();
	uint64_t bytes = constants.GetCopiedBytes();
	// Compares the copies made since the last call.
	auto expectCopies = [&]( uint64_t expectedCopies, uint64_t expectedBytes, const char* what ) {
		EXPECT_EQ( expectedCopies, constants.GetCopyCount() - copies ) << what;
		EXPECT_EQ( expectedBytes, constants.GetCopiedBytes() - bytes ) << what;
		copies = constants.GetCopyCount();
		bytes = constants.GetCopiedBytes();
	};
	auto draw = [&]() -> ALResult {
		for( uint32_t i = 0; i < DRAWS; ++i )
		{
			FORWARD_HR( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
			FORWARD_HR( renderContext->SetConstants( color, PIXEL_SHADER, 0 ) );
			FORWARD_HR( cells.Draw( i, 0 ) );
		}
		return S_OK;
	};

	ASSERT_HRESULT_SUCCEEDED( cells.Begin( true ) );
	for( uint32_t i = 0; i < 3; ++i )
	{
		ASSERT_HRESULT_SUCCEEDED( WriteConstants( color, MakeCellColor( MakeTestArgb( 0, i ) ), *renderContext ) );
	}
	expectCopies( 0, 0, "Locks alone" );

	ASSERT_HRESULT_SUCCEEDED( draw() );
	expectCopies( 2, position.GetSize() + color.GetSize(), "the first draws with two buffers" );
	ASSERT_HRESULT_SUCCEEDED( draw() );
	expectCopies( 0, 0, "more draws with the same buffers" );

	ASSERT_HRESULT_SUCCEEDED( WriteConstants( color, MakeCellColor( MakeTestArgb( 0, 3 ) ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( draw() );
	expectCopies( 1, color.GetSize(), "one Lock, then draws" );

	ASSERT_HRESULT_SUCCEEDED( WriteConstants( color, MakeCellColor( MakeTestArgb( 0, 4 ) ), *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( cells.Use( ConstantCells::POSITION ) );
	ASSERT_HRESULT_SUCCEEDED( draw() );
	expectCopies( 0, 0, "draws of a program that does not read the locked buffer" );
	ASSERT_HRESULT_SUCCEEDED( cells.Use( ConstantCells::POSITION_AND_COLOR ) );
	ASSERT_HRESULT_SUCCEEDED( draw() );
	expectCopies( 1, color.GetSize(), "the program that reads it" );
	ASSERT_HRESULT_SUCCEEDED( cells.End() );

	const auto beforeFlush = renderContext->GetRecordingPointVulkan();
	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	const auto afterFlush = renderContext->GetRecordingPointVulkan();
	ASSERT_EQ( beforeFlush.frame, afterFlush.frame );
	ASSERT_LT( beforeFlush.flushCount, afterFlush.flushCount ) << "the readback did not flush, so the next check shows nothing";
	ASSERT_HRESULT_SUCCEEDED( cells.Begin( false ) );
	ASSERT_HRESULT_SUCCEEDED( draw() );
	expectCopies( 0, 0, "draws after a flush in the frame" );
	ASSERT_HRESULT_SUCCEEDED( cells.End() );

	ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
	ASSERT_HRESULT_SUCCEEDED( cells.Begin( false ) );
	ASSERT_HRESULT_SUCCEEDED( draw() );
	expectCopies( 2, position.GetSize() + color.GetSize(), "the next frame" );
	ASSERT_HRESULT_SUCCEEDED( cells.End() );
}

// Every place satisfies the device's offset alignment, lies inside one block and overlaps no other
// place of the frame. A buffer that did not change keeps its place.
TEST_F( FrameConstantsVulkan, PlacesAreAlignedAndDoNotOverlap )
{
	ENSURE_GPU_OR_SKIP
	const uint32_t sizes[] = { 16, 20, 1, 256, 65536, 4096, 16, 60000, 65536 };
	const uint32_t SIZES = uint32_t( sizeof( sizes ) / sizeof( sizes[0] ) );
	const uint32_t ROUNDS = 8; // over a megabyte, so the frame crosses the end of a block

	ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
	const Tr2FrameConstantsVulkan& constants = renderContext->GetFrameConstantsVulkan();
	const VkDeviceSize alignment = renderContext->GetUniformBufferOffsetAlignmentVulkan();

	struct Range
	{
		VkDeviceSize begin;
		VkDeviceSize end;
	};
	std::map<VkBuffer, std::vector<Range>> ranges;
	Tr2ConstantBufferAL buffers[SIZES];
	for( uint32_t i = 0; i < SIZES; ++i )
	{
		ASSERT_HRESULT_SUCCEEDED( buffers[i].Create( sizes[i], *renderContext ) );
	}
	for( uint32_t i = 0; i < SIZES * ROUNDS; ++i )
	{
		const uint32_t size = sizes[i % SIZES];
		ConstantPlacementVulkan placement;
		ASSERT_HRESULT_SUCCEEDED( CommitAgain( buffers[i % SIZES], placement ) );
		ASSERT_TRUE( placement.buffer != VK_NULL_HANDLE );
		EXPECT_EQ( 0u, placement.offset % alignment ) << "size " << size;
		EXPECT_LE( placement.offset + size, Tr2FrameConstantsVulkan::BLOCK_SIZE ) << "size " << size;
		ranges[placement.buffer].push_back( { placement.offset, placement.offset + size } );

		const uint64_t copies = constants.GetCopyCount();
		ConstantPlacementVulkan again;
		ASSERT_HRESULT_SUCCEEDED( Commit( buffers[i % SIZES], again ) );
		EXPECT_TRUE( SamePlace( placement, again ) );
		EXPECT_EQ( copies, constants.GetCopyCount() );
	}

	EXPECT_LT( 1u, ranges.size() ) << "the frame filled no block, so its end was not tested";
	EXPECT_EQ( size_t( constants.GetFrameBlockCount() ), ranges.size() );
	for( auto& block : ranges )
	{
		std::vector<Range>& taken = block.second;
		std::sort( begin( taken ), end( taken ), []( const Range& a, const Range& b ) { return a.begin < b.begin; } );
		for( size_t i = 1; i < taken.size(); ++i )
		{
			EXPECT_LE( taken[i - 1].end, taken[i].begin );
		}
	}
}

// A buffer without contents has no place, and the caller does not keep a stale one.
TEST_F( FrameConstantsVulkan, ABufferThatIsNotValidHasNoPlace )
{
	ENSURE_GPU_OR_SKIP
	Tr2ConstantBufferAL buffer;
	ConstantPlacementVulkan placement;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( 16, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( Commit( buffer, placement ) );
	ASSERT_TRUE( placement.buffer != VK_NULL_HANDLE );

	buffer.TrinityALImpl_GetObject()->Destroy();
	EXPECT_HRESULT_FAILED( Commit( buffer, placement ) );
	EXPECT_TRUE( placement.buffer == VK_NULL_HANDLE );
}

// With the check compiled in, a worker that reaches the render thread's state stops the process;
// the same call on the render thread goes through.
TEST_F( FrameConstantsVulkan, TheThreadCheckStopsAWorkerThread )
{
#if TRINITYAL_CHECK_RENDER_THREAD
	ENSURE_GPU_OR_SKIP
	GTEST_FLAG_SET( death_test_style, "threadsafe" );
	Tr2ConstantBufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( buffer, CellColor{ 1.0f, 0.0f, 0.0f, 1.0f }, *renderContext ) );
	ConstantPlacementVulkan placement;
	ASSERT_HRESULT_SUCCEEDED( Commit( buffer, placement ) );
#if GTEST_HAS_DEATH_TEST
	// The control: the child process gets this far, so only the worker's call can stop the other.
	EXPECT_EXIT( std::_Exit( SUCCEEDED( Commit( buffer, placement ) ) ? 0 : 1 ), testing::ExitedWithCode( 0 ), "" );
	EXPECT_DEATH( std::thread( [&] { Commit( buffer, placement ); } ).join(), "" );
	// The handles are never used: the check comes before the state they would be added to.
	EXPECT_DEATH( std::thread( [&] { renderContext->DestroyLaterVulkan<VkBuffer>( placement.buffer, nullptr ); } ).join(), "" );
	TrinityALImpl::MemoryRangeVulkan range;
	range.memory = VkDeviceMemory( uintptr_t( 1 ) );
	EXPECT_DEATH( std::thread( [&] { renderContext->FreeMemoryRangeLaterVulkan( range ); } ).join(), "" );
	EXPECT_DEATH( std::thread( [&] { renderContext->ClaimRingSlotAtCapVulkan( Tr2PrimaryRenderContextAL::BUFFER_RING_VERTEX, 0 ); } ).join(), "" );
	VkBuffer upload = VK_NULL_HANDLE;
	VkDeviceSize offset = 0;
	void* mapped = nullptr;
	EXPECT_EXIT( std::_Exit( SUCCEEDED( renderContext->AllocateUploadVulkan( 16, upload, offset, mapped ) ) ? 0 : 1 ), testing::ExitedWithCode( 0 ), "" );
	EXPECT_DEATH( std::thread( [&] { renderContext->AllocateUploadVulkan( 16, upload, offset, mapped ); } ).join(), "" );
#endif
#else
	GTEST_SKIP() << "Built without TRINITYAL_CHECK_RENDER_THREAD.";
#endif
}

// Frames that each fill more than three blocks show the right constants, and once every frame in
// flight has its blocks no new one is created.
TEST_F( FrameConstantsVulkan, FramesOfSeveralBlocksReadCorrectlyAndReuseTheirBlocks )
{
	ENSURE_GPU_OR_SKIP
	const uint32_t FRAMES = 10;
	// 64 pairs of 64 KB and 16 KB: five megabytes, and the two sizes leave a block's end unused at
	// changing places.
	const uint32_t DRAWS = 128;

	ConstantCells cells;
	ASSERT_HRESULT_SUCCEEDED( cells.Create( DRAWS, FRAMES, *renderContext ) );
	Tr2ConstantBufferAL position, colors[2];
	ASSERT_HRESULT_SUCCEEDED( CreateConstants( position, CellPosition{ ConstantCells::RIGHT_HALF }, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( colors[0].Create( 65536, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( colors[1].Create( sizeof( CellLargeColor ), *renderContext ) );

	const Tr2FrameConstantsVulkan& constants = renderContext->GetFrameConstantsVulkan();
	size_t stableBlocks = 0;
	ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
	for( uint32_t frame = 0; frame < FRAMES; ++frame )
	{
		ASSERT_HRESULT_SUCCEEDED( cells.Begin( frame == 0 ) );
		ASSERT_HRESULT_SUCCEEDED( cells.Use( ConstantCells::POSITION_AND_LARGE_COLOR ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( position, VERTEX_SHADER, 0 ) );
		for( uint32_t i = 0; i < DRAWS; ++i )
		{
			ASSERT_HRESULT_SUCCEEDED( WriteLargeColor( colors[i % 2], MakeTestArgb( frame, i ), *renderContext ) );
			ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( colors[i % 2], PIXEL_SHADER, 0 ) );
			ASSERT_HRESULT_SUCCEEDED( cells.Draw( i, frame ) );
		}
		ASSERT_HRESULT_SUCCEEDED( cells.End() );

		EXPECT_LT( 3u, constants.GetFrameBlockCount() ) << "frame " << frame;
		if( frame + 1 == Tr2PrimaryRenderContextAL::VIRTUAL_FRAMES )
		{
			stableBlocks = constants.GetBlocks().size();
		}
		else if( frame + 1 > Tr2PrimaryRenderContextAL::VIRTUAL_FRAMES )
		{
			EXPECT_EQ( stableBlocks, constants.GetBlocks().size() ) << "frame " << frame;
		}
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
	}

	ASSERT_HRESULT_SUCCEEDED( cells.Read() );
	for( uint32_t frame = 0; frame < FRAMES; ++frame )
	{
		for( uint32_t i = 0; i < DRAWS; ++i )
		{
			cells.Expect( i, frame, MakeTestArgb( frame, i ), ConstantCells::RIGHT_HALF, "one row per frame" );
		}
	}
}

// A block goes to a frame only when the last frame that used it is finished on the GPU. The test
// does not depend on how fast the GPU is: besides the frame number the device reports as finished,
// it checks that no block of the frames that can still be in flight is taken. The number of blocks
// changes from frame to frame, so blocks move between the frame slots.
TEST_F( FrameConstantsVulkan, ABlockIsNotTakenWhileAFrameInFlightMayReadIt )
{
	ENSURE_GPU_OR_SKIP
	const uint32_t FRAMES = 32;
	const uint32_t blocksOfFrame[] = { 1, 4, 2, 3, 1, 0, 3 };
	const uint32_t PATTERN = uint32_t( sizeof( blocksOfFrame ) / sizeof( blocksOfFrame[0] ) );
	const uint32_t LARGE = 65536;
	const uint32_t LARGE_PER_BLOCK = uint32_t( Tr2FrameConstantsVulkan::BLOCK_SIZE / LARGE );

	const Tr2FrameConstantsVulkan& constants = renderContext->GetFrameConstantsVulkan();
	Tr2ConstantBufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( LARGE, *renderContext ) );

	// The test's own record of the frame that last held each block.
	std::map<VkBuffer, uint64_t> lastUse;
	uint32_t reused = 0;
	for( uint32_t i = 0; i < FRAMES; ++i )
	{
		ASSERT_HRESULT_SUCCEEDED( renderContext->Present() );
		const uint64_t frame = renderContext->GetRecordingFrameNumber();
		// Not later than any block of this frame is taken.
		const uint64_t rendered = renderContext->GetRenderedFrameNumber();
		std::map<VkBuffer, uint64_t> lastFrameBefore;
		for( const auto& block : constants.GetBlocks() )
		{
			EXPECT_FALSE( block.inFrame ) << "frame " << frame << " holds a block before it has any constants";
			lastFrameBefore[block.buffer] = block.lastFrame;
		}

		const uint32_t wantedBlocks = blocksOfFrame[i % PATTERN];
		const uint32_t commits = wantedBlocks * LARGE_PER_BLOCK;
		std::vector<ConstantPlacementVulkan> places;
		for( uint32_t c = 0; c < commits; ++c )
		{
			if( c == commits / 2 && i % 3 == 0 )
			{
				// The frame goes on after a flush, so it keeps its blocks and its place in them.
				ASSERT_HRESULT_SUCCEEDED( renderContext->FlushAndSyncVulkan() );
			}
			ConstantPlacementVulkan placement;
			ASSERT_HRESULT_SUCCEEDED( CommitAgain( buffer, placement ) );
			for( const ConstantPlacementVulkan& earlier : places )
			{
				ASSERT_FALSE( SamePlace( earlier, placement ) ) << "frame " << frame << " took one place twice";
			}
			places.push_back( placement );
		}
		EXPECT_EQ( wantedBlocks, constants.GetFrameBlockCount() ) << "frame " << frame;

		uint32_t inFrame = 0;
		for( const auto& block : constants.GetBlocks() )
		{
			const bool holdsAPlace = std::any_of( places.begin(), places.end(), [&]( const ConstantPlacementVulkan& place ) { return place.buffer == block.buffer; } );
			EXPECT_EQ( holdsAPlace, block.inFrame ) << "frame " << frame;
			if( !block.inFrame )
			{
				continue;
			}
			++inFrame;
			EXPECT_EQ( frame, block.lastFrame );

			const auto before = lastFrameBefore.find( block.buffer );
			if( before != lastFrameBefore.end() )
			{
				++reused;
				EXPECT_LE( before->second, rendered ) << "frame " << frame << " took a block that was in use";
				EXPECT_LE( before->second + Tr2PrimaryRenderContextAL::VIRTUAL_FRAMES, frame ) << "frame " << frame << " took a block of a frame that may be in flight";
				const auto recorded = lastUse.find( block.buffer );
				if( recorded != lastUse.end() )
				{
					EXPECT_EQ( recorded->second, before->second ) << "the block does not name the frame that last held it";
				}
			}
			lastUse[block.buffer] = frame;
		}
		EXPECT_EQ( wantedBlocks, inFrame ) << "frame " << frame;
	}
	EXPECT_LT( 0u, reused ) << "no block was used again, so the test showed nothing";
}

#endif
