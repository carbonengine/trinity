// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterSurface.h"
#include "Resources/Tr2GeometryProvider.h"
#include "Tr2BackgroundWorker.h"

struct Tr2PainterSurface::Build
{
	Tr2PainterGrid grid;
	std::vector<Vector3> triangles;
	Settings settings;
	// The surface no longer wants the list: its source, grid or settings changed, or it was destroyed
	std::atomic<bool> cancelled{ false };
	Tr2PainterSurfaceList list;
};

Tr2PainterSurface::Tr2PainterSurface( const Tr2PainterGrid& grid ) :
	m_grid( grid )
{
}

Tr2PainterSurface::~Tr2PainterSurface()
{
	// The worker may still hold the build; it stops early once it sees it cancelled
	CancelBuild();
	if( m_geometry )
	{
		m_geometry->RemoveNotifyTarget( this );
	}
}

void Tr2PainterSurface::SetGeometry( Tr2GeometryProvider* geometry, uint32_t meshIndex )
{
	if( geometry == m_geometry && meshIndex == m_meshIndex && m_triangles.empty() )
	{
		return;
	}
	SetSource( geometry, meshIndex, {} );
}

void Tr2PainterSurface::SetTriangles( std::vector<Vector3> corners )
{
	SetSource( nullptr, 0, std::move( corners ) );
}

void Tr2PainterSurface::SetSource( Tr2GeometryProvider* geometry, uint32_t meshIndex, std::vector<Vector3> triangles )
{
	if( m_geometry )
	{
		m_geometry->RemoveNotifyTarget( this );
	}
	m_geometry = geometry;
	m_meshIndex = meshIndex;
	m_triangles = std::move( triangles );
	// The old list says nothing about the new surface: paint goes anywhere until the new one is built
	Forget();
	if( m_geometry )
	{
		// Calls RebuildCachedData at once when the geometry is already loaded
		m_geometry->AddNotifyTarget( this );
	}
}

bool Tr2PainterSurface::HasSource() const
{
	return m_geometry || !m_triangles.empty();
}

void Tr2PainterSurface::MarkStale()
{
	CancelBuild();
	m_state = HasSource() ? State::STALE : State::NONE;
}

void Tr2PainterSurface::Forget()
{
	MarkStale();
	m_list.reset();
}

void Tr2PainterSurface::CancelBuild()
{
	if( m_build )
	{
		m_build->cancelled.store( true, std::memory_order_relaxed );
		m_build.reset();
		m_job.reset();
	}
}

void Tr2PainterSurface::ReleaseCachedData( BlueAsyncRes* )
{
	// The list stays valid while the geometry is unloaded; a reload or rebuild calls RebuildCachedData
}

void Tr2PainterSurface::RebuildCachedData( BlueAsyncRes* resource )
{
	if( resource == m_geometry )
	{
		MarkStale();
	}
}

void Tr2PainterSurface::StartBuild( const Settings& settings )
{
	if( !m_grid.valid )
	{
		return;
	}
	// Until the geometry is loaded, the last list (or none) stays, and paint waits
	if( m_geometry && ( !m_geometry->IsGood() || m_meshIndex >= m_geometry->GetMeshCount() ) )
	{
		return;
	}
	TRINITY_STATS_ZONE( "Tr2Painter::StartSurfaceBuild" );
	auto build = std::make_shared<Build>();
	build->grid = m_grid;
	build->settings = settings;
	if( m_geometry )
	{
		// Reading geometry maps its buffers, so it happens here on the main thread; the list is built from the copy
		m_geometry->ProcessMeshTriangles(
			int( m_meshIndex ),
			[]( void* c, const Vector3& a, const Vector3& b, const Vector3& d ) {
				auto& triangles = *static_cast<std::vector<Vector3>*>( c );
				triangles.push_back( a );
				triangles.push_back( b );
				triangles.push_back( d );
			},
			&build->triangles );
	}
	else
	{
		build->triangles = m_triangles;
	}
	if( build->triangles.empty() )
	{
		// Nothing to go by: paint goes anywhere, and the next paint tries again
		m_list.reset();
		m_state = State::UNREADABLE;
		return;
	}
	m_state = State::BUILDING;
	m_build = build;
	m_job = Tr2BackgroundJob::Start(
		[build] {
			const auto& s = build->settings;
			build->list = BuildPainterSurfaceList( build->grid, build->triangles, s.marginUnits, s.shellOnly, build->cancelled );
		},
		settings.synchronous );
}

bool Tr2PainterSurface::Update( const Settings& settings, bool start, bool wait )
{
	if( start && ( m_state == State::STALE || m_state == State::UNREADABLE ) )
	{
		StartBuild( settings );
	}
	if( m_state != State::BUILDING )
	{
		return false;
	}
	if( wait )
	{
		m_job->RunOrWait();
	}
	if( !m_job->IsDone() )
	{
		return false;
	}
	m_list = std::move( m_build->list );
	m_state = State::READY;
	m_build.reset();
	m_job.reset();
	return true;
}

bool Tr2PainterSurface::IsPending() const
{
	return m_state == State::STALE || m_state == State::BUILDING;
}

bool Tr2PainterSurface::Allows( uint32_t bx, uint32_t by, uint32_t bz ) const
{
	return !m_list || m_list->bricks.Contains( m_grid.TopIndex( bx, by, bz ), Tr2PainterGrid::PageLocalIndex( bx, by, bz ) );
}

Tr2PainterSurface::State Tr2PainterSurface::GetState() const
{
	return m_state;
}

const Tr2PainterSurfaceList* Tr2PainterSurface::GetList() const
{
	return m_list ? &*m_list : nullptr;
}

Tr2GeometryProvider* Tr2PainterSurface::GetGeometry() const
{
	return m_geometry;
}

uint32_t Tr2PainterSurface::GetMeshIndex() const
{
	return m_meshIndex;
}
