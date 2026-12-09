// Copyright © 2026 CCP ehf.

#pragma once
#ifndef Tr2DescriptorPoolGroupsVulkan_h_
#define Tr2DescriptorPoolGroupsVulkan_h_

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include <cstddef>
#include <cstdint>
#include <vector>

#include "../ALResult.h"

class Tr2PrimaryRenderContextAL;

// -------------------------------------------------------------
// Description:
//   Descriptor pools that rotate with the frames in flight, for sets that live for one frame.
//   Each recording frame takes a group of pools; a group is reset and reused only once the GPU
//   has finished the frame that last used it, and a group that runs out takes another pool.
//   Pools are never destroyed while running: in a steady scene no frame creates or destroys
//   one. Vulkan pools are not tied to a set layout, so one set of groups serves every layout
//   whose descriptors the standard pool shape can hold.
//
//   Shared by the resource bindings (set 1) and the render context's constant buffers (set 0);
//   each owns its own groups, with its own pool shape.
// -------------------------------------------------------------
class Tr2DescriptorPoolGroups
{
public:
	// What one pool holds.
	struct PoolShape
	{
		uint32_t maxSets = 0;
		const VkDescriptorPoolSize* sizes = nullptr;
		uint32_t sizeCount = 0;
	};

	Tr2DescriptorPoolGroups();

	// Allocate one set against `layout` from the pools of the frame now recording, which is
	// valid until that frame has retired. `standard` is the shape of every pool a group grows
	// by. `single`, if given, is the shape of a pool for exactly one set, made when even a
	// fresh standard pool refuses the set (it asks for more of some type than a whole pool
	// holds); without it that refusal is returned.
	ALResult Allocate( Tr2PrimaryRenderContextAL& owner, VkDescriptorSetLayout layout, const PoolShape& standard,
		const PoolShape* single, VkDescriptorSet& set ) throw();

	// Makes sure there are at least `groups` groups of at least `pools` pools of shape `standard`,
	// so frames that need no more create none while they record. Only adds pools, never resets
	// one, so it is safe while a frame records.
	ALResult Reserve( Tr2PrimaryRenderContextAL& owner, const PoolShape& standard, size_t groups, size_t pools ) throw();

	// Hand every pool to the owner's deferred destruction. Only for teardown.
	void Release( Tr2PrimaryRenderContextAL& owner ) throw();

	// How many pools all the groups hold together (tests and statistics).
	size_t PoolCount() const throw();

private:
	struct PoolGroup
	{
		std::vector<VkDescriptorPool> pools;
		size_t current = 0;
		// The recording frame that last allocated from it; 0 for a group no frame has used.
		uint64_t frame = 0;
	};
	static ALResult AddPool( Tr2PrimaryRenderContextAL& owner, const PoolShape& shape, PoolGroup& group ) throw();

	std::vector<PoolGroup> m_groups;
	size_t m_activeGroup;
};

#endif
#endif
