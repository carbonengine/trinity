// Copyright © 2026 CCP ehf.

#pragma once
#ifndef Tr2PipelineStateCacheAL_h_
#define Tr2PipelineStateCacheAL_h_

#include "Tr2PipelineStateDescriptionAL.h"

#include <condition_variable>
#include <mutex>
#include <unordered_map>
#include <vector>

// Declared in Tr2PipelineStateCacheAL.cpp: shared by every cache.
CCP_STATS_DECLARED_ELSEWHERE( pipelineStateCreateCount );
CCP_STATS_DECLARED_ELSEWHERE( pipelineStateCreateTime );

// Pipeline states created on first use, shared by every thread that records draws.
// Each API derives from this with its own pipeline state type as the value, and implements
// CreatePipelineState. A key is created once; other threads asking for it meanwhile wait.
// Creations are counted in Trinity/AL/PipelineStateCreate{Count,Time}.
template <typename Value>
class Tr2PipelineStateCacheAL
{
public:
	// `graphicsDependencies` is a mask of Tr2PipelineStateDescriptionAL::PipelineStateDependency:
	// the parts of the description that the API's graphics pipeline states depend on.
	explicit Tr2PipelineStateCacheAL( uint32_t graphicsDependencies ) :
		m_graphicsDependencies( graphicsDependencies )
	{
	}
	Tr2PipelineStateCacheAL( const Tr2PipelineStateCacheAL& ) = delete;
	Tr2PipelineStateCacheAL& operator=( const Tr2PipelineStateCacheAL& ) = delete;
	virtual ~Tr2PipelineStateCacheAL() = default;

	uint32_t GetGraphicsDependencies() const
	{
		return m_graphicsDependencies;
	}

	// Creates the pipeline state on the calling thread if no thread has yet.
	// Returns false if creation failed; failures aren't cached, so the next call retries.
	bool GetOrCreateGraphics( const Tr2PipelineStateDescriptionAL& description, Value& value )
	{
		return GetOrCreate( description.MakeKey( m_graphicsDependencies ), value );
	}

	// Compute pipeline states depend only on the program.
	bool GetOrCreateCompute( const Tr2PipelineStateDescriptionAL& description, Value& value )
	{
		return GetOrCreate( description.MakeKey( Tr2PipelineStateDescriptionAL::PROGRAM ), value );
	}

	// Erases the pipeline states made with the program, for when it is destroyed.
	// Not while a pipeline state is being created.
	void EraseProgram( const TrinityALImpl::Tr2ShaderProgramAL* program )
	{
		EraseIf( [program]( const Tr2PipelineStateDescriptionAL::Key& key ) { return key.program.TrinityALImpl_GetObject() == program; } );
	}

	// Erases the pipeline states made with the vertex layout, for when it is destroyed.
	// Not while a pipeline state is being created.
	void EraseVertexLayout( const TrinityALImpl::Tr2VertexLayoutAL* vertexLayout )
	{
		EraseIf( [vertexLayout]( const Tr2PipelineStateDescriptionAL::Key& key ) { return key.vertexLayout.TrinityALImpl_GetObject() == vertexLayout; } );
	}

	// Not while a pipeline state is being created.
	void Clear()
	{
		// Dropped after unlocking: see Entries.
		Entries cleared;
		{
			std::lock_guard<std::mutex> lock( m_mutex );
#if CCP_ASSERT_ENABLED
			for( const auto& entry : m_entries )
			{
				CCP_ASSERT_M( entry.second.m_ready, "Pipeline states cleared while one is being created" );
			}
#endif
			cleared.swap( m_entries );
		}
	}

protected:
	// Called without the lock, possibly on several threads at once for different keys.
	// key is the cache's own copy and stays valid until CreatePipelineState returns.
	virtual bool CreatePipelineState( const Tr2PipelineStateDescriptionAL::Key& key, Value& value ) = 0;

	// Called with the lock held for each pipeline state EraseProgram and EraseVertexLayout erase, before the cache
	// drops it. For APIs whose pipeline states may still be in use on the GPU.
	virtual void ReleasePipelineState( Value& )
	{
	}

private:
	template <typename Predicate>
	void EraseIf( Predicate&& shouldErase )
	{
		// Dropped after unlocking: see Entries.
		std::vector<typename Entries::node_type> erased;
		{
			std::lock_guard<std::mutex> lock( m_mutex );
			for( auto it = m_entries.begin(); it != m_entries.end(); )
			{
				CCP_ASSERT_M( it->second.m_ready, "Pipeline states erased while one is being created" );
				if( shouldErase( it->first ) )
				{
					ReleasePipelineState( it->second.m_value );
					erased.push_back( m_entries.extract( it++ ) );
				}
				else
				{
					++it;
				}
			}
		}
	}

	bool GetOrCreate( const Tr2PipelineStateDescriptionAL::Key& key, Value& value )
	{
		const Tr2PipelineStateDescriptionAL::Key* storedKey;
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

	// Creates the pipeline state for an entry in creation, then stores it, or removes
	// the entry if creation failed, and wakes the threads waiting for it.
	bool Create( const Tr2PipelineStateDescriptionAL::Key& storedKey, Value& value )
	{
		Value created;
		bool succeeded;
		{
			CCP_STATS_INC( pipelineStateCreateCount );
			CcpStatisticsStopwatch stopwatch( g_ccpStatistics_pipelineStateCreateTime );
			succeeded = CreatePipelineState( storedKey, created );
		}

		// Dropped after unlocking: see Entries.
		typename Entries::node_type failed;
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
				failed = m_entries.extract( entry );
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

	// A key may hold the last reference to its program or vertex layout, whose destruction erases its pipeline
	// states from this cache. So entries are never dropped while the lock is held: they are taken out under the
	// lock and dropped after unlocking.
	using Entries = std::unordered_map<Tr2PipelineStateDescriptionAL::Key, Entry>;

	const uint32_t m_graphicsDependencies;
	std::mutex m_mutex;
	// Notified whenever a creation finishes, successfully or not.
	std::condition_variable m_created;
	Entries m_entries;
};

#endif
