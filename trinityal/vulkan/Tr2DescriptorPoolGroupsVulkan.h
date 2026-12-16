// Copyright © 2026 CCP ehf.

#pragma once
#ifndef Tr2DescriptorPoolGroupsVulkan_h_
#define Tr2DescriptorPoolGroupsVulkan_h_

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include <cstddef>
#include <cstdint>
#include <unordered_map>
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
//   A group also remembers sets by what was written into them (Find, Remember), so a frame can
//   bind a set again instead of writing the same one twice. The caller's key names everything the
//   set was written with: the layout and each descriptor's handles. What a key names is destroyed
//   through DestroyLaterVulkan, which runs in a later frame, so within the frame no handle in a
//   key can come to mean another object. The sets are forgotten when their pools are reset.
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

	// The set Remember was given in the frame now recording under this key, or VK_NULL_HANDLE.
	// `keyHash` is any hash of `key`; the whole key is compared.
	VkDescriptorSet Find( Tr2PrimaryRenderContextAL& owner, const std::vector<uint64_t>& key, uint64_t keyHash ) throw();

	// Offers `set`, which Allocate returned in the frame now recording and which has been written
	// with what `key` names, for later Finds of that frame. The set must not be written again.
	void Remember( const std::vector<uint64_t>& key, uint64_t keyHash, VkDescriptorSet set ) throw();

	// Forgets every remembered set of the frame now recording, for a caller that has to rewrite
	// one of them.
	void ForgetCached() throw();

	// Makes sure there are at least `groups` groups of at least `pools` pools of shape `standard`,
	// so frames that need no more create none while they record. Only adds pools, never resets
	// one, so it is safe while a frame records.
	ALResult Reserve( Tr2PrimaryRenderContextAL& owner, const PoolShape& standard, size_t groups, size_t pools ) throw();

	// Hand every pool to the owner's deferred destruction. Only for teardown.
	void Release( Tr2PrimaryRenderContextAL& owner ) throw();

	// How many pools all the groups hold together (tests and statistics).
	size_t PoolCount() const throw();

private:
	// A remembered set, and where its key is in the group's key store.
	struct CachedSet
	{
		VkDescriptorSet set = VK_NULL_HANDLE;
		size_t keyOffset = 0;
		size_t keyLength = 0;
	};

	struct PoolGroup
	{
		std::vector<VkDescriptorPool> pools;
		size_t current = 0;
		// The recording frame that last allocated from it; 0 for a group no frame has used.
		uint64_t frame = 0;
		// The sets remembered since the pools were reset, by key hash.
		std::unordered_map<uint64_t, CachedSet> sets;
		std::vector<uint64_t> keys;
	};
	// The group of the frame now recording. A frame's first call takes a retired group (reset) or
	// a new one.
	PoolGroup& ActiveGroup( Tr2PrimaryRenderContextAL& owner ) throw();
	static ALResult AddPool( Tr2PrimaryRenderContextAL& owner, const PoolShape& shape, PoolGroup& group ) throw();

	std::vector<PoolGroup> m_groups;
	size_t m_activeGroup;
};

#endif
#endif
