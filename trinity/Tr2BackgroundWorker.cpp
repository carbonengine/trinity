// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#include "Tr2BackgroundWorker.h"


namespace
{
IBlueCallbackManPtr s_instance;
}

IBlueCallbackMan& Tr2BackgroundWorker::Instance()
{
	if( !s_instance )
	{
		Be::Clsid clsid;
		if( BeClasses->FindClsid( clsid, "blue", "BlueCallbackMan" ) )
		{
			BeClasses->CreateInstance( clsid, BlueInterfaceIID<IBlueCallbackMan>(), (void**)&s_instance );
		}
		CCP_ASSERT( s_instance );

		s_instance->SetName( "Tr2BackgroundWorker" );
		s_instance->SetThreadCount( 1 );
		s_instance->SetPriority( -1 );
		s_instance->Run();
	}
	return *s_instance;
}

// --------------------------------------------------------------------------------------
// Tr2BackgroundJob

std::shared_ptr<Tr2BackgroundJob> Tr2BackgroundJob::Start( std::function<void()> work, bool synchronous )
{
	auto job = std::make_shared<Tr2BackgroundJob>( std::move( work ) );
	if( !synchronous )
	{
		// The worker holds the job until it has run, whatever the starter does meanwhile
		auto context = new std::shared_ptr<Tr2BackgroundJob>( job );
		if( Tr2BackgroundWorker::Instance().Add( &RunQueued, context, IBlueCallbackMan::BCBF_NONE, nullptr ) )
		{
			return job;
		}
		delete context;
	}
	job->RunIfUnclaimed();
	return job;
}

Tr2BackgroundJob::Tr2BackgroundJob( std::function<void()> work ) :
	m_work( std::move( work ) )
{
}

void Tr2BackgroundJob::RunQueued( void* context )
{
	std::unique_ptr<std::shared_ptr<Tr2BackgroundJob>> holder( static_cast<std::shared_ptr<Tr2BackgroundJob>*>( context ) );
	( *holder )->RunIfUnclaimed();
}

bool Tr2BackgroundJob::RunIfUnclaimed()
{
	bool expected = false;
	if( !m_claimed.compare_exchange_strong( expected, true ) )
	{
		return false;
	}
	m_work();
	// The work may hold what it works on; nothing runs it again
	m_work = nullptr;
	{
		std::lock_guard<std::mutex> lock( m_mutex );
		m_done.store( true );
	}
	m_finished.notify_all();
	return true;
}

bool Tr2BackgroundJob::IsDone() const
{
	return m_done.load();
}

void Tr2BackgroundJob::RunOrWait()
{
	if( RunIfUnclaimed() )
	{
		return;
	}
	TRINITY_STATS_ZONE( "Tr2BackgroundJob::Wait" );
	std::unique_lock<std::mutex> lock( m_mutex );
	m_finished.wait( lock, [this] { return m_done.load(); } );
}
