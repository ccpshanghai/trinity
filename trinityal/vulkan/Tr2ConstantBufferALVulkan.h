// Copyright © 2026 CCP ehf.

#pragma once


#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "../include/Tr2ConstantBufferAL.h"
#include "Tr2FrameConstantsVulkan.h"

#include <CcpMemory.h>

namespace TrinityALImpl
{
	// -------------------------------------------------------------
	// Description:
	//   A constant buffer: a block of CPU memory the GPU never reads. The draw, dispatch or ray
	//   trace that uses the buffer copies its contents into the frame's constant memory
	//   (Tr2FrameConstantsVulkan), so it sees what the buffer held when it was recorded.
	//
	//   Create, Lock, Unlock and Destroy touch nothing but this object, so different buffers may
	//   be filled on any threads at once. One buffer must be filled before the render thread
	//   records a command that uses it.
	// -------------------------------------------------------------
	class Tr2ConstantBufferAL: public Tr2DeviceResourceAL<Tr2ConstantBufferAL>
	{
	public:
		Tr2ConstantBufferAL();
		~Tr2ConstantBufferAL();

		// The contents are `initialData`, or zeros without it.
		ALResult Create( uint32_t size, Tr2ConstantUsageAL::Type usage, const void* initialData, Tr2PrimaryRenderContextAL& renderContext );

		// `data` addresses the current contents, so a caller may write only a part of them. Every
		// Lock counts as a change, whether or not the bytes differ.
		ALResult Lock( void** data, Tr2RenderContextAL& renderContext );
		ALResult Unlock( Tr2RenderContextAL& renderContext );

		bool IsValid() const;

		void Destroy();

		uint32_t GetSize() const;

		// Copies the first `size` bytes of the contents (at most GetSize()) to `data`. For a ray
		// tracing shader record, which holds a local constant buffer's bytes inline
		// (Tr2RtShaderTableALVulkan) -- the snapshot DX12 takes with UploadConstants, taken here at
		// table creation.
		ALResult ReadCurrentVulkan( void* data, uint32_t size ) const;

		Tr2ALMemoryType GetMemoryClass() const;
		void Describe( Tr2DeviceResourceDescriptionAL& description ) const;
		ALResult SetName( const char* name );

	private:
		friend class Tr2FrameConstantsVulkan;

		Tr2ConstantBufferAL( const Tr2ConstantBufferAL& ) /* = delete */;
		Tr2ConstantBufferAL& operator=( const Tr2ConstantBufferAL& ) /* = delete */;

		// The last copy into frame constant memory: the frame it was made in, by
		// Tr2FrameConstantsVulkan's serial (0: never), the version copied and where it went.
		struct UploadToken
		{
			uint64_t serial = 0;
			uint64_t version = 0;
			ConstantPlacementVulkan placement;
		};

		CcpMallocBuffer m_data;
		uint32_t m_size;
		// Raised by every Create, Lock and Unlock. Never reset, so contents created again in this
		// object cannot match the token of the old ones.
		uint64_t m_version;
		// Written only by Tr2FrameConstantsVulkan::Commit, on the render thread. mutable because
		// committing a buffer leaves its contents as they are.
		mutable UploadToken m_token;
	};
}
#endif
