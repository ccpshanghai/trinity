// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "WithValidRenderContextFixture.h"
#include "WithRenderContextFixture.h"

using namespace Tr2RenderContextEnum;

struct Fence : public WithValidRenderContext
{
};


TEST_F( Fence, FenceIsInvalidBeforeCreation )
{
	Tr2FenceAL fence;
	EXPECT_FALSE( fence.IsValid() );
}

TEST_F( WithRenderContext, CreatingFenceWithoutRenderContextFails )
{
	Tr2FenceAL fence;
	ASSERT_HRESULT_FAILED( fence.Create( *renderContext ) );
	EXPECT_FALSE( fence.IsValid() );
}

TEST_F( Fence, FenceIsValidAfterCreation )
{
	ENSURE_GPU_OR_SKIP
	Tr2FenceAL fence;
	ASSERT_HRESULT_SUCCEEDED( fence.Create( *renderContext ) );
	EXPECT_TRUE( fence.IsValid() );
}

TEST_F( Fence, UsingInvalidFenceFails )
{
	Tr2FenceAL fence;

	ASSERT_HRESULT_FAILED( fence.PutFence( *renderContext ) );

	bool reached = false;
	ASSERT_HRESULT_FAILED( fence.IsReached( reached, *renderContext ) );
}

TEST_F( Fence, CanUseFence )
{
	ENSURE_GPU_OR_SKIP
	Tr2FenceAL fence;
	ASSERT_HRESULT_SUCCEEDED( fence.Create( *renderContext ) );
	ASSERT_TRUE( fence.IsValid() );

	ASSERT_HRESULT_SUCCEEDED( fence.PutFence( *renderContext ) );
	bool reached = false;
	ASSERT_HRESULT_SUCCEEDED( fence.IsReached( reached, *renderContext ) );
}

#if ( TRINITY_PLATFORM == TRINITY_VULKAN )
// Waiting for one fence submits the frame being recorded. A fence put later in the same frame
// stands for work that wait did not cover.
TEST_F( Fence, FencePutAfterAWaitInTheSameFrameIsNotReached )
{
	ENSURE_GPU_OR_SKIP
	Tr2FenceAL first, second;
	ASSERT_HRESULT_SUCCEEDED( first.Create( *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( second.Create( *renderContext ) );

	bool reached = false;
	ASSERT_HRESULT_SUCCEEDED( first.PutFence( *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( first.Wait( *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( first.IsReached( reached, *renderContext ) );
	EXPECT_TRUE( reached );

	ASSERT_HRESULT_SUCCEEDED( second.PutFence( *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( second.IsReached( reached, *renderContext ) );
	EXPECT_FALSE( reached );
	EXPECT_LT( renderContext->GetRenderedFrameNumber(), renderContext->GetRecordingFrameNumber() );

	ASSERT_HRESULT_SUCCEEDED( second.Wait( *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( second.IsReached( reached, *renderContext ) );
	EXPECT_TRUE( reached );
}
#endif

TEST_F( Fence, FenceEqualsItself )
{
	ENSURE_GPU_OR_SKIP
	Tr2FenceAL fence;
	ASSERT_HRESULT_SUCCEEDED( fence.Create( *renderContext ) );
	EXPECT_TRUE( fence == fence );
}

TEST_F( Fence, DifferentFencesAreNotEqual )
{
	ENSURE_GPU_OR_SKIP
	Tr2FenceAL fence1;
	ASSERT_HRESULT_SUCCEEDED( fence1.Create( *renderContext ) );
	Tr2FenceAL fence2;
	ASSERT_HRESULT_SUCCEEDED( fence2.Create( *renderContext ) );
	EXPECT_FALSE( fence1 == fence2 );
}

TEST_F( Fence, FenceHasMemoryClass )
{
	ENSURE_GPU_OR_SKIP
	Tr2FenceAL fence;
	ASSERT_HRESULT_SUCCEEDED( fence.Create( *renderContext ) );
	auto memoryClass = fence.GetMemoryClass();
	EXPECT_TRUE( memoryClass == AL_MEMORY_VIDEO || memoryClass == AL_MEMORY_MANAGED );
}
