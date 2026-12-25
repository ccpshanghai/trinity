// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "Tr2ConstantBufferALVulkan.h"
#include "Tr2PrimaryRenderContextVulkan.h"
#include <algorithm>
#include <cstring>

namespace TrinityALImpl
{

	Tr2ConstantBufferAL::Tr2ConstantBufferAL()
		:m_size( 0 ),
		m_version( 0 )
	{
	}

	Tr2ConstantBufferAL::~Tr2ConstantBufferAL()
	{
		Destroy();
	}

	ALResult Tr2ConstantBufferAL::Create( uint32_t size, Tr2ConstantUsageAL::Type, const void* initialData, Tr2PrimaryRenderContextAL& renderContext )
	{
		Destroy();

		if( size == 0 )
		{
			return E_INVALIDARG;
		}

		if( !renderContext.IsValid() )
		{
			return E_INVALIDCALL;
		}

		m_data.resize( "Tr2ConstantBufferAL::m_data", size );
		if( m_data.empty() )
		{
			return E_OUTOFMEMORY;
		}
		m_size = size;
		if( initialData )
		{
			memcpy( m_data.get(), initialData, size );
		}
		else
		{
			memset( m_data.get(), 0, size );
		}
		++m_version;
		return S_OK;
	}

	ALResult Tr2ConstantBufferAL::Lock( void** data, Tr2RenderContextAL& )
	{
		if( !IsValid() )
		{
			return E_INVALIDCALL;
		}
		++m_version;
		*data = m_data.get();
		return S_OK;
	}

	ALResult Tr2ConstantBufferAL::Unlock( Tr2RenderContextAL& )
	{
		if( !IsValid() )
		{
			return E_INVALIDCALL;
		}
		// Raised here as well as in Lock: a commit between the two copied contents that were still
		// being written.
		++m_version;
		return S_OK;
	}

	ALResult Tr2ConstantBufferAL::ReadCurrentVulkan( void* data, uint32_t size ) const
	{
		if( !IsValid() )
		{
			return E_INVALIDCALL;
		}
		memcpy( data, m_data.get(), std::min( size, m_size ) );
		return S_OK;
	}

	bool Tr2ConstantBufferAL::IsValid() const
	{
		return !m_data.empty();
	}

	void Tr2ConstantBufferAL::Destroy()
	{
		m_data.clear();
		m_size = 0;
	}

	uint32_t Tr2ConstantBufferAL::GetSize() const
	{
		return m_size;
	}

	Tr2ALMemoryType Tr2ConstantBufferAL::GetMemoryClass() const
	{
		return AL_MEMORY_MANAGED;
	}

	void Tr2ConstantBufferAL::Describe( Tr2DeviceResourceDescriptionAL& description ) const
	{
		description["type"] = "Tr2ConstantBufferAL";
	}

	ALResult Tr2ConstantBufferAL::SetName( const char* )
	{
		return E_NOTIMPL;
	}
}

#endif
