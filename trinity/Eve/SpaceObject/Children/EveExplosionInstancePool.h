// Copyright © 2026 CCP ehf.

#pragma once
#ifndef EveExplosionInstancePool_H
#define EveExplosionInstancePool_H

#include "EveSpaceObjectChild.h"

// --------------------------------------------------------------------------------------
// Description:
//   Free effect instances of explosions that share a template key, kept for reuse instead
//   of copying the template again. Every instance in a pool has been reset to its template's
//   state, unless it is marked modified (MarkModified); the explosion that takes a modified
//   instance resets it again. A slot names one template of the explosion (a local or a global explosion), since
//   an explosion copies several.
//   Pools are only used from the main thread.
// --------------------------------------------------------------------------------------
class EveExplosionInstancePool
{
public:
	struct Entry
	{
		EveSpaceObjectChildPtr instance;
		// The localExplosionShared of the explosion that made a local instance: the instance
		// references objects under it. Null for global instances.
		IRootPtr sharedRoot;
		// Something changed the instance while it was pooled, so it must be reset again before use.
		bool modified = false;
	};

	EveExplosionInstancePool();
	~EveExplosionInstancePool();
	EveExplosionInstancePool( const EveExplosionInstancePool& ) = delete;
	EveExplosionInstancePool& operator=( const EveExplosionInstancePool& ) = delete;

	// Counters over all pools since process start or ResetStats.
	struct Stats
	{
		// Instances made by copying a template.
		uint64_t copied = 0;
		// Instances taken from a pool instead of copying.
		uint64_t reused = 0;
		// Finished instances put back into a pool.
		uint64_t returned = 0;
		// Finished or pooled instances dropped: the pool was full or disabled, or the instance
		// no longer matched its template.
		uint64_t discarded = 0;
	};

	// The pool of a non-empty template key, created on first use. Pools of keys live until the
	// process ends; ClearAll empties them.
	static std::shared_ptr<EveExplosionInstancePool> ForKey( const std::string& key );
	// Drops the free instances of every pool.
	static void ClearAll();
	// Marks `object` modified if it is a free instance of any pool, keyed or owned by an
	// explosion. For callers that update pooled instances outside a playback, such as
	// EveSpaceSceneRenderDriver.Prewarm, which advances their curve sets and emitters. Objects
	// that are not pooled are ignored.
	static void MarkModified( IRoot* object );

	static Stats& GetStats();
	static void ResetStats();

	// Takes a free instance of `slot`; false when there is none.
	bool Take( const std::string& slot, Entry& entry );
	// Keeps `entry` as a free instance of `slot` if the slot holds fewer than `capacity`; false
	// (and the entry is dropped by the caller) otherwise.
	bool Put( const std::string& slot, Entry entry, size_t capacity );
	size_t Count( const std::string& slot ) const;
	size_t Count() const;
	// The free instances of every slot.
	std::vector<EveSpaceObjectChildPtr> GetInstances() const;
	void Clear();

private:
	std::unordered_map<std::string, std::vector<Entry>> m_slots;
};

#endif
