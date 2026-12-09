// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "Tr2DescriptorPoolGroupsVulkan.h"

#include "Tr2PrimaryRenderContextVulkan.h"
#include "VkResult.h"

namespace
{
bool IsPoolExhausted( VkResult result )
{
	return result == VK_ERROR_OUT_OF_POOL_MEMORY || result == VK_ERROR_FRAGMENTED_POOL;
}
}

// --------------------------------------------------------------------------------------
Tr2DescriptorPoolGroups::Tr2DescriptorPoolGroups() :
	m_activeGroup( SIZE_MAX )
{
}

// --------------------------------------------------------------------------------------
ALResult Tr2DescriptorPoolGroups::Allocate( Tr2PrimaryRenderContextAL& owner, VkDescriptorSetLayout layout,
	const PoolShape& standard, const PoolShape* single, VkDescriptorSet& set ) throw()
{
	const uint64_t frame = owner.GetRecordingFrameNumber();
	if( m_activeGroup == SIZE_MAX || m_groups[m_activeGroup].frame != frame )
	{
		// A new frame is recording: take a group whose frame the GPU has finished, or start
		// one. "Finished" is GetRenderedFrameNumber's answer -- every frame up to it is done --
		// and 0 means nothing is known to be done yet, so nothing used is reset then.
		// Resetting a pool whose sets a submitted command buffer still uses is
		// VUID-vkResetDescriptorPool-descriptorPool-00313; this is the check that rules it out.
		const uint64_t rendered = owner.GetRenderedFrameNumber();
		m_activeGroup = SIZE_MAX;
		for( size_t i = 0; i < m_groups.size(); ++i )
		{
			PoolGroup& group = m_groups[i];
			if( group.pools.empty() || group.frame == 0 || ( rendered > 0 && group.frame <= rendered ) )
			{
				for( VkDescriptorPool pool : group.pools )
				{
					vkResetDescriptorPool( owner.m_device, pool, 0 );
				}
				group.current = 0;
				m_activeGroup = i;
				break;
			}
		}
		if( m_activeGroup == SIZE_MAX )
		{
			m_groups.emplace_back();
			m_activeGroup = m_groups.size() - 1;
		}
		m_groups[m_activeGroup].frame = frame;
	}

	PoolGroup& group = m_groups[m_activeGroup];
	bool freshPoolFailed = false;
	for( ;; )
	{
		bool fresh = false;
		if( group.current == group.pools.size() )
		{
			FORWARD_HR( AddPool( owner, freshPoolFailed ? *single : standard, group ) );
			fresh = true;
		}

		VkDescriptorSetAllocateInfo allocateInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		allocateInfo.descriptorPool = group.pools[group.current];
		allocateInfo.descriptorSetCount = 1;
		allocateInfo.pSetLayouts = &layout;
		VkResult result = vkAllocateDescriptorSets( owner.m_device, &allocateInfo, &set );
		if( result == VK_SUCCESS )
		{
			return S_OK;
		}
		if( !IsPoolExhausted( result ) )
		{
			return Vk2Al( result );
		}
		if( fresh && ( freshPoolFailed || !single ) )
		{
			// A pool made for this very request refused it: a pool sized for exactly this set,
			// or a fresh standard pool when there is no single-set shape to fall back to.
			return Vk2Al( result );
		}
		freshPoolFailed = fresh;
		++group.current;
	}
}

// --------------------------------------------------------------------------------------
ALResult Tr2DescriptorPoolGroups::AddPool( Tr2PrimaryRenderContextAL& owner, const PoolShape& shape, PoolGroup& group ) throw()
{
	VkDescriptorPoolCreateInfo poolInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
	poolInfo.maxSets = shape.maxSets;
	poolInfo.poolSizeCount = shape.sizeCount;
	poolInfo.pPoolSizes = shape.sizes;
	VkDescriptorPool pool = VK_NULL_HANDLE;
	CR_RETURN_HR( Vk2Al( vkCreateDescriptorPool( owner.m_device, &poolInfo, nullptr, &pool ) ) );
	group.pools.push_back( pool );
	return S_OK;
}

// --------------------------------------------------------------------------------------
ALResult Tr2DescriptorPoolGroups::Reserve( Tr2PrimaryRenderContextAL& owner, const PoolShape& standard, size_t groups, size_t pools ) throw()
{
	if( m_groups.size() < groups )
	{
		m_groups.resize( groups );
	}
	for( PoolGroup& group : m_groups )
	{
		while( group.pools.size() < pools )
		{
			FORWARD_HR( AddPool( owner, standard, group ) );
		}
	}
	return S_OK;
}

// --------------------------------------------------------------------------------------
void Tr2DescriptorPoolGroups::Release( Tr2PrimaryRenderContextAL& owner ) throw()
{
	for( auto& group : m_groups )
	{
		for( VkDescriptorPool pool : group.pools )
		{
			owner.DestroyLaterVulkan( pool, vkDestroyDescriptorPool );
		}
	}
	m_groups.clear();
	m_activeGroup = SIZE_MAX;
}

// --------------------------------------------------------------------------------------
size_t Tr2DescriptorPoolGroups::PoolCount() const throw()
{
	size_t count = 0;
	for( const auto& group : m_groups )
	{
		count += group.pools.size();
	}
	return count;
}

#endif
