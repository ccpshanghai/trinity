// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "Tr2DescriptorPoolGroupsVulkan.h"

#include <algorithm>

#include "Tr2PrimaryRenderContextVulkan.h"
#include "VkResult.h"
#include "../ALTelemetry.h"

// Counts set 0 and set 1 allocations, the render context's constant sets included.
CCP_STATS_DECLARE( descriptorSetsAllocated, "Trinity/AL/descriptorSetsAllocated", true, CST_COUNTER_LOW, "Descriptor sets allocated per frame." );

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
Tr2DescriptorPoolGroups::PoolGroup& Tr2DescriptorPoolGroups::ActiveGroup( Tr2PrimaryRenderContextAL& owner ) throw()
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
				group.sets.clear();
				group.keys.clear();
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

	return m_groups[m_activeGroup];
}

// --------------------------------------------------------------------------------------
ALResult Tr2DescriptorPoolGroups::Allocate( Tr2PrimaryRenderContextAL& owner, VkDescriptorSetLayout layout,
	const PoolShape& standard, const PoolShape* single, VkDescriptorSet& set ) throw()
{
	PoolGroup& group = ActiveGroup( owner );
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
			CCP_STATS_INC( descriptorSetsAllocated );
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
VkDescriptorSet Tr2DescriptorPoolGroups::Find( Tr2PrimaryRenderContextAL& owner, const std::vector<uint64_t>& key, uint64_t keyHash ) throw()
{
	// Through ActiveGroup, so the frame's first lookup searches this frame's group (empty then)
	// and not the last frame's, whose pools may be reset while this frame is in flight.
	const PoolGroup& group = ActiveGroup( owner );
	auto found = group.sets.find( keyHash );
	if( found == group.sets.end() || found->second.keyLength != key.size() ||
		!std::equal( key.begin(), key.end(), group.keys.begin() + ptrdiff_t( found->second.keyOffset ) ) )
	{
		return VK_NULL_HANDLE;
	}
	return found->second.set;
}

// --------------------------------------------------------------------------------------
void Tr2DescriptorPoolGroups::Remember( const std::vector<uint64_t>& key, uint64_t keyHash, VkDescriptorSet set ) throw()
{
	if( m_activeGroup == SIZE_MAX )
	{
		return;
	}
	PoolGroup& group = m_groups[m_activeGroup];
	CachedSet cached;
	cached.set = set;
	cached.keyOffset = group.keys.size();
	cached.keyLength = key.size();
	// A different key with the same hash keeps the set already cached.
	if( group.sets.emplace( keyHash, cached ).second )
	{
		group.keys.insert( group.keys.end(), key.begin(), key.end() );
	}
}

// --------------------------------------------------------------------------------------
void Tr2DescriptorPoolGroups::ForgetCached() throw()
{
	if( m_activeGroup != SIZE_MAX )
	{
		m_groups[m_activeGroup].sets.clear();
		m_groups[m_activeGroup].keys.clear();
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
