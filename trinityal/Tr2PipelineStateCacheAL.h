// Copyright © 2026 CCP ehf.

#pragma once
#ifndef Tr2PipelineStateCacheAL_h_
#define Tr2PipelineStateCacheAL_h_

#include <condition_variable>
#include <mutex>
#include <unordered_map>

// Declared in Tr2PipelineStateCacheAL.cpp: shared by every cache.
CCP_STATS_DECLARED_ELSEWHERE( pipelineStateCreateCount );
CCP_STATS_DECLARED_ELSEWHERE( pipelineStateCreateTime );

// Pipeline states created on first use, shared by every thread that records draws.
// Each API derives from this with its own key (full equality, not just the hash)
// and value, and implements CreatePipelineState. A key is created once; other threads asking
// for it meanwhile wait. Creations are counted in Trinity/AL/PipelineStateCreate{Count,Time}.
template <typename Key, typename Value, typename KeyHash = std::hash<Key>>
class Tr2PipelineStateCacheAL
{
public:
	Tr2PipelineStateCacheAL() = default;
	Tr2PipelineStateCacheAL( const Tr2PipelineStateCacheAL& ) = delete;
	Tr2PipelineStateCacheAL& operator=( const Tr2PipelineStateCacheAL& ) = delete;
	virtual ~Tr2PipelineStateCacheAL() = default;

	// Creates the pipeline state on the calling thread if no thread has yet.
	// Returns false if creation failed; failures aren't cached, so the next call retries.
	bool GetOrCreate( const Key& key, Value& value )
	{
		const Key* storedKey;
		{
			std::unique_lock<std::mutex> lock( m_mutex );
			for( ;; )
			{
				auto found = m_entries.find( key );
				if( found == m_entries.end() )
				{
					break;
				}
				if( found->second.m_ready )
				{
					value = found->second.m_value;
					return true;
				}
				// Another thread is creating it. It may fail and remove the
				// entry, so look the key up again after every wake-up.
				m_created.wait( lock );
			}
			// The entry's key stays in place until the creation finishes:
			// entries in creation are never erased, and rehashing doesn't move them.
			storedKey = &m_entries.emplace( key, Entry() ).first->first;
		}
		return Create( *storedKey, value );
	}

	// Not while a pipeline state is being created.
	template <typename Predicate, typename OnErase>
	void EraseIf( Predicate&& shouldErase, OnErase&& onErase )
	{
		std::lock_guard<std::mutex> lock( m_mutex );
		for( auto it = m_entries.begin(); it != m_entries.end(); )
		{
			CCP_ASSERT_M( it->second.m_ready, "Pipeline states erased while one is being created" );
			if( shouldErase( it->first ) )
			{
				onErase( it->second.m_value );
				it = m_entries.erase( it );
			}
			else
			{
				++it;
			}
		}
	}

	// Not while a pipeline state is being created.
	void Clear()
	{
		std::lock_guard<std::mutex> lock( m_mutex );
#if CCP_ASSERT_ENABLED
		for( const auto& entry : m_entries )
		{
			CCP_ASSERT_M( entry.second.m_ready, "Pipeline states cleared while one is being created" );
		}
#endif
		m_entries.clear();
	}

protected:
	// Called without the lock, possibly on several threads at once for different keys.
	// key is the cache's own copy and stays valid until CreatePipelineState returns.
	virtual bool CreatePipelineState( const Key& key, Value& value ) = 0;

private:
	// Creates the pipeline state for an entry in creation, then stores it, or removes
	// the entry if creation failed, and wakes the threads waiting for it.
	bool Create( const Key& storedKey, Value& value )
	{
		Value created;
		bool succeeded;
		{
			CCP_STATS_INC( pipelineStateCreateCount );
			CcpStatisticsStopwatch stopwatch( g_ccpStatistics_pipelineStateCreateTime );
			succeeded = CreatePipelineState( storedKey, created );
		}

		{
			std::lock_guard<std::mutex> lock( m_mutex );
			auto entry = m_entries.find( storedKey );
			CCP_ASSERT_M( entry != m_entries.end() && !entry->second.m_ready, "Pipeline state entry removed or completed while it was being created" );
			if( succeeded )
			{
				entry->second.m_value = created;
				entry->second.m_ready = true;
			}
			else
			{
				m_entries.erase( entry );
			}
		}
		m_created.notify_all();

		if( succeeded )
		{
			value = created;
		}
		return succeeded;
	}

	struct Entry
	{
		// False while a thread is creating the pipeline state.
		bool m_ready = false;
		Value m_value{};
	};

	std::mutex m_mutex;
	// Notified whenever a creation finishes, successfully or not.
	std::condition_variable m_created;
	std::unordered_map<Key, Entry, KeyHash> m_entries;
};

#endif
