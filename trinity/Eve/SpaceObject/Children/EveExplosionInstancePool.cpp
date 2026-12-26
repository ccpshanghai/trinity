// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "EveExplosionInstancePool.h"
#include <unordered_set>

namespace
{
using PoolMap = std::unordered_map<std::string, std::shared_ptr<EveExplosionInstancePool>>;

// Allocated once and never destroyed: the pools hold Blue objects, and releasing them from a
// static destructor at process exit would run after Blue has shut down.
PoolMap& Pools()
{
	static PoolMap* pools = new PoolMap();
	return *pools;
}

EveExplosionInstancePool::Stats s_stats;

// Every live pool, keyed or owned by an explosion, for MarkModified. Never destroyed, as Pools().
std::unordered_set<EveExplosionInstancePool*>& LivePools()
{
	static auto* pools = new std::unordered_set<EveExplosionInstancePool*>();
	return *pools;
}
}

EveExplosionInstancePool::EveExplosionInstancePool()
{
	LivePools().insert( this );
}

EveExplosionInstancePool::~EveExplosionInstancePool()
{
	LivePools().erase( this );
}

void EveExplosionInstancePool::MarkModified( IRoot* object )
{
	IRoot* root = object ? object->GetRootObject() : nullptr;
	if( !root )
	{
		return;
	}
	for( auto* pool : LivePools() )
	{
		for( auto& slot : pool->m_slots )
		{
			for( auto& entry : slot.second )
			{
				if( entry.instance && entry.instance->GetRootObject() == root )
				{
					entry.modified = true;
				}
			}
		}
	}
}

std::shared_ptr<EveExplosionInstancePool> EveExplosionInstancePool::ForKey( const std::string& key )
{
	auto& pool = Pools()[key];
	if( !pool )
	{
		pool = std::make_shared<EveExplosionInstancePool>();
	}
	return pool;
}

void EveExplosionInstancePool::ClearAll()
{
	for( auto& it : Pools() )
	{
		it.second->Clear();
	}
}

EveExplosionInstancePool::Stats& EveExplosionInstancePool::GetStats()
{
	return s_stats;
}

void EveExplosionInstancePool::ResetStats()
{
	s_stats = Stats();
}

bool EveExplosionInstancePool::Take( const std::string& slot, Entry& entry )
{
	auto found = m_slots.find( slot );
	if( found == m_slots.end() || found->second.empty() )
	{
		return false;
	}
	entry = std::move( found->second.back() );
	found->second.pop_back();
	return true;
}

bool EveExplosionInstancePool::Put( const std::string& slot, Entry entry, size_t capacity )
{
	auto& entries = m_slots[slot];
	if( entries.size() >= capacity )
	{
		return false;
	}
	entries.push_back( std::move( entry ) );
	return true;
}

size_t EveExplosionInstancePool::Count( const std::string& slot ) const
{
	auto found = m_slots.find( slot );
	return found == m_slots.end() ? 0 : found->second.size();
}

size_t EveExplosionInstancePool::Count() const
{
	size_t count = 0;
	for( auto& it : m_slots )
	{
		count += it.second.size();
	}
	return count;
}

std::vector<EveSpaceObjectChildPtr> EveExplosionInstancePool::GetInstances() const
{
	std::vector<EveSpaceObjectChildPtr> instances;
	for( auto& it : m_slots )
	{
		for( auto& entry : it.second )
		{
			instances.push_back( entry.instance );
		}
	}
	return instances;
}

void EveExplosionInstancePool::Clear()
{
	m_slots.clear();
}
