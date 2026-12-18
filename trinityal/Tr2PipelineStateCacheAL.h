// Copyright © 2026 CCP ehf.

#pragma once
#ifndef Tr2PipelineStateCacheAL_h_
#define Tr2PipelineStateCacheAL_h_

#include "Tr2PipelineStateDescriptionAL.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

// Declared in Tr2PipelineStateCacheAL.cpp: shared by every cache.
CCP_STATS_DECLARED_ELSEWHERE( pipelineStateCreateCount );
CCP_STATS_DECLARED_ELSEWHERE( pipelineStateCreateTime );

// Pipeline states created on first use, shared by every thread that records draws.
// Each API derives from this with its own pipeline state type as the value, and implements
// CreatePipelineState. Each key is created once; a key whose creation failed stays failed until Destroy.
// GetOrCreate* creates on the calling thread, or waits for the thread that is already creating the key.
// With worker threads (Create), RequestGraphics doesn't wait for creations: it queues the key for the workers and
// returns false until one of them has created it. Without worker threads, it works like GetOrCreateGraphics.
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
	virtual ~Tr2PipelineStateCacheAL()
	{
		CCP_ASSERT_M( m_workers.empty(), "Pipeline state cache destroyed with its workers running: call Destroy first, since workers call the derived class" );
	}

	// Called once the device exists. Starts `workerCount` threads that create the pipeline states RequestGraphics
	// queues; with none, RequestGraphics creates on the calling thread like GetOrCreateGraphics.
	void Create( uint32_t workerCount )
	{
		CCP_ASSERT_M( m_workers.empty(), "Pipeline state cache created twice without Destroy" );
		{
			std::lock_guard<std::mutex> lock( m_mutex );
			m_workersRunning = workerCount > 0;
		}
		m_workers.reserve( workerCount );
		for( uint32_t i = 0; i < workerCount; ++i )
		{
			m_workers.emplace_back( [this] { RunWorker(); } );
		}
	}

	// Called before the device goes. Drops the queued creations, waits for the running ones, stops the workers and
	// drops every pipeline state. Not while another thread uses the cache. Does nothing if already destroyed.
	void Destroy()
	{
		size_t queued;
		{
			std::lock_guard<std::mutex> lock( m_mutex );
			m_workersRunning = false;
			queued = m_queue.size();
			m_queue.clear();
		}
		m_queueChanged.notify_all();
		for( std::thread& worker : m_workers )
		{
			worker.join();
		}
		m_workers.clear();

		// Dropped after unlocking: see Entries.
		Entries destroyed;
		{
			std::lock_guard<std::mutex> lock( m_mutex );
#if CCP_ASSERT_ENABLED
			size_t inCreation = 0;
			for( const auto& entry : m_entries )
			{
				inCreation += entry.second.m_state == State::CREATING ? 1 : 0;
			}
			// The entries of the dropped queue are the only ones left in creation.
			CCP_ASSERT_M( inCreation == queued, "Pipeline state cache destroyed while another thread creates a pipeline state" );
#endif
			destroyed.swap( m_entries );
		}
		CCP_UNUSED( queued );
	}

	uint32_t GetGraphicsDependencies() const
	{
		return m_graphicsDependencies;
	}

	// Creates the pipeline state on the calling thread, unless it is queued for the workers or another thread is
	// creating it; then waits for that. Returns false if creation failed, now or earlier.
	bool GetOrCreateGraphics( const Tr2PipelineStateDescriptionAL& description, Value& value )
	{
		return GetOrCreate( description.MakeKey( m_graphicsDependencies ), value );
	}

	// With worker threads (Create): returns true and the pipeline state if it is ready. Otherwise returns false, and
	// queues its creation for the workers if it is new. A key whose creation failed returns false without queueing.
	// Without worker threads: the same as GetOrCreateGraphics.
	bool RequestGraphics( const Tr2PipelineStateDescriptionAL& description, Value& value )
	{
		return Request( description.MakeKey( m_graphicsDependencies ), value );
	}

	// Compute pipeline states depend only on the program.
	bool GetOrCreateCompute( const Tr2PipelineStateDescriptionAL& description, Value& value )
	{
		return GetOrCreate( description.MakeKey( Tr2PipelineStateDescriptionAL::PROGRAM ), value );
	}

	// Erases the pipeline states made with the program, for when it is destroyed.
	void EraseProgram( const TrinityALImpl::Tr2ShaderProgramAL* program )
	{
		EraseIf( [program]( const Tr2PipelineStateDescriptionAL::Key& key ) { return key.program.TrinityALImpl_GetObject() == program; } );
	}

	// Erases the pipeline states made with the vertex layout, for when it is destroyed.
	void EraseVertexLayout( const TrinityALImpl::Tr2VertexLayoutAL* vertexLayout )
	{
		EraseIf( [vertexLayout]( const Tr2PipelineStateDescriptionAL::Key& key ) { return key.vertexLayout.TrinityALImpl_GetObject() == vertexLayout; } );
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
				if( shouldErase( it->first ) )
				{
					// A key in creation holds its program and vertex layout, so neither can be destroyed meanwhile.
					CCP_ASSERT_M( it->second.m_state != State::CREATING, "Pipeline state erased while it is being created" );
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
				if( found->second.m_state == State::READY )
				{
					value = found->second.m_value;
					return true;
				}
				if( found->second.m_state == State::FAILED )
				{
					return false;
				}
				// Another thread is creating it, or it is queued for the workers. Every finished creation wakes all
				// waiters, so look the key up again after every wake-up.
				m_created.wait( lock );
			}
			// The entry's key stays in place until the creation finishes:
			// entries in creation are never erased, and rehashing doesn't move them.
			storedKey = &m_entries.emplace( key, Entry() ).first->first;
		}
		return Create( *storedKey, value );
	}

	bool Request( const Tr2PipelineStateDescriptionAL::Key& key, Value& value )
	{
		{
			std::lock_guard<std::mutex> lock( m_mutex );
			if( m_workersRunning )
			{
				auto found = m_entries.try_emplace( key );
				if( found.second )
				{
					// The entry's key stays in place until the creation finishes or Destroy drops it: see GetOrCreate.
					m_queue.push_back( &found.first->first );
					m_queueChanged.notify_one();
					return false;
				}
				if( found.first->second.m_state != State::READY )
				{
					return false;
				}
				value = found.first->second.m_value;
				return true;
			}
		}
		// Without workers, the calling thread creates it.
		return GetOrCreate( key, value );
	}

	void RunWorker()
	{
		for( ;; )
		{
			const Tr2PipelineStateDescriptionAL::Key* storedKey;
			{
				std::unique_lock<std::mutex> lock( m_mutex );
				m_queueChanged.wait( lock, [this] { return !m_queue.empty() || !m_workersRunning; } );
				if( !m_workersRunning )
				{
					return;
				}
				storedKey = m_queue.front();
				m_queue.pop_front();
			}

			Value created;
			Create( *storedKey, created );
		}
	}

	// Creates the pipeline state for an entry in creation, stores it or marks the entry failed, and wakes the
	// threads waiting for it.
	bool Create( const Tr2PipelineStateDescriptionAL::Key& storedKey, Value& value )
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
			CCP_ASSERT_M( entry != m_entries.end() && entry->second.m_state == State::CREATING, "Pipeline state entry removed or completed while it was being created" );
			if( succeeded )
			{
				entry->second.m_value = created;
				entry->second.m_state = State::READY;
			}
			else
			{
				entry->second.m_state = State::FAILED;
			}
		}
		m_created.notify_all();

		if( succeeded )
		{
			value = created;
		}
		return succeeded;
	}

	enum class State
	{
		// Queued for the workers, or being created.
		CREATING,
		READY,
		FAILED,
	};

	struct Entry
	{
		State m_state = State::CREATING;
		// Set when READY.
		Value m_value{};
	};

	// A key may hold the last reference to its program or vertex layout, whose destruction erases its pipeline
	// states from this cache. So entries are never dropped while the lock is held: they are taken out under the
	// lock and dropped after unlocking. Only Destroy and EraseIf drop entries, never a creation, so a worker never
	// destroys a program or vertex layout.
	using Entries = std::unordered_map<Tr2PipelineStateDescriptionAL::Key, Entry>;

	const uint32_t m_graphicsDependencies;
	std::mutex m_mutex;
	// Notified whenever a creation finishes, successfully or not.
	std::condition_variable m_created;
	Entries m_entries;

	// Keys of the entries RequestGraphics added, waiting for a worker. Guarded by m_mutex.
	std::deque<const Tr2PipelineStateDescriptionAL::Key*> m_queue;
	// Notified when a key is queued and when the workers are stopped.
	std::condition_variable m_queueChanged;
	// Between a Create with worker threads and Destroy; RequestGraphics queues only while it is set. Guarded by m_mutex.
	bool m_workersRunning = false;
	// Started and joined on the thread that calls Create and Destroy.
	std::vector<std::thread> m_workers;
};

#endif
