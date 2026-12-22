// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterImpacts.h"
#include "include/TriMath.h"

using namespace Tr2PainterLayout;

namespace
{
// Most impacts of a painter drawn a frame, the newest
constexpr size_t MAX_IMPACTS_DRAWN = 256;

uint64_t PackHalf4( const Vector4& c )
{
	Float_16 halves[4] = { Float_16( c.x ), Float_16( c.y ), Float_16( c.z ), Float_16( c.w ) };
	uint64_t packed;
	memcpy( &packed, halves, sizeof( packed ) );
	return packed;
}

// The cell of the impact grid a position falls in along an axis, in cells from the grid's origin; a position outside
// the grid takes the nearest cell
uint32_t CellOf( float position )
{
	return uint32_t( std::min( std::max( std::floor( position ), 0.0f ), float( IMPACT_CELLS_SIDE - 1 ) ) );
}

// The cells of the impact grid that an impact's box covers, from lo to hi along each axis
struct CellBox
{
	uint32_t lo[3];
	uint32_t hi[3];

	uint64_t GetCellCount() const
	{
		return uint64_t( hi[0] - lo[0] + 1 ) * ( hi[1] - lo[1] + 1 ) * ( hi[2] - lo[2] + 1 );
	}

	// Calls visit with each cell's index in the grid
	template <typename Visit>
	void ForEachCell( Visit visit ) const
	{
		for( uint32_t z = lo[2]; z <= hi[2]; ++z )
		{
			for( uint32_t y = lo[1]; y <= hi[1]; ++y )
			{
				for( uint32_t x = lo[0]; x <= hi[0]; ++x )
				{
					visit( x + IMPACT_CELLS_SIDE * ( y + IMPACT_CELLS_SIDE * z ) );
				}
			}
		}
	}
};

/**
 * @brief Appends the grid of the impacts whose cells are given, oldest first, then its index list, as Painter.fxh
 * reads them: an impact's number is its index in boxes.
 */
void AppendImpactGrid( const std::vector<CellBox>& boxes, const float cellsPerUnit[3], std::vector<uint32_t>& words )
{
	ImpactGrid grid = {};
	std::copy_n( cellsPerUnit, 3, grid.cellsPerUnit );
	// Each cell's count, put after it and then summed into where each cell's list starts
	for( const auto& box : boxes )
	{
		box.ForEachCell( [&]( uint32_t cell ) { ++grid.listStarts[cell + 1]; } );
	}
	for( uint32_t cell = 1; cell <= IMPACT_CELLS; ++cell )
	{
		grid.listStarts[cell] += grid.listStarts[cell - 1];
	}
	auto gridAt = words.size();
	words.resize( gridAt + IMPACT_GRID_WORDS + grid.listStarts[IMPACT_CELLS] );
	memcpy( &words[gridAt], &grid, sizeof( grid ) );
	// The lists, each in the order the impacts are drawn. The starts are written, so they serve as each list's cursor.
	auto list = gridAt + IMPACT_GRID_WORDS;
	for( uint32_t i = 0; i < uint32_t( boxes.size() ); ++i )
	{
		boxes[i].ForEachCell( [&]( uint32_t cell ) { words[list + grid.listStarts[cell]++] = i; } );
	}
}
}

void Tr2PainterImpacts::Add( const Impact& impact )
{
	if( !Merge( impact ) )
	{
		m_impacts.push_back( impact );
	}
}

bool Tr2PainterImpacts::Merge( const Impact& impact )
{
	if( m_impacts.empty() )
	{
		return false;
	}
	auto& last = m_impacts.back();
	if( last.brush != impact.brush || last.radius != impact.radius || last.falloff != impact.falloff || last.type != impact.type )
	{
		return false;
	}
	// Measured from the latest impact's start, where float is most precise
	float tolerance2 = 0.001f * impact.radius * impact.radius;
	Segment lastLine( last.p1 - last.p0 );
	if( lastLine.Distance2( impact.p0 - last.p0 ) <= tolerance2 && lastLine.Distance2( impact.p1 - last.p0 ) <= tolerance2 )
	{
		last.birth = std::max( last.birth, impact.birth );
		last.end = std::max( last.end, impact.end );
		return true;
	}
	Segment extended( impact.p1 - last.p0 );
	float bend = last.bend + std::sqrt( extended.Distance2( last.p1 - last.p0 ) );
	if( LengthSq( impact.p0 - last.p1 ) <= tolerance2 && bend * bend <= tolerance2 && std::abs( impact.birth - last.birth ) <= 0.2 )
	{
		last.p1 = impact.p1;
		last.bend = bend;
		return true;
	}
	return false;
}

void Tr2PainterImpacts::Expire( double now )
{
	m_impacts.erase( std::remove_if( m_impacts.begin(), m_impacts.end(), [now]( const Impact& impact ) { return impact.end <= now; } ), m_impacts.end() );
}

void Tr2PainterImpacts::ShiftTimes( double shift )
{
	for( auto& impact : m_impacts )
	{
		impact.birth += shift;
		impact.end += shift;
	}
}

void Tr2PainterImpacts::Clear()
{
	m_impacts.clear();
}

uint32_t Tr2PainterImpacts::GetCount() const
{
	return uint32_t( m_impacts.size() );
}

uint32_t Tr2PainterImpacts::GetCountToDraw() const
{
	return uint32_t( std::min( m_impacts.size(), MAX_IMPACTS_DRAWN ) );
}

uint32_t Tr2PainterImpacts::Pack( double now, const Vector3& origin, const Vector3& extent, uint32_t room, std::vector<uint32_t>& words ) const
{
	float cellsPerUnit[3];
	for( int c = 0; c < 3; ++c )
	{
		cellsPerUnit[c] = float( IMPACT_CELLS_SIDE ) / extent[c];
	}
	// The cells of the newest impacts, newest first, while they fit with the grid
	std::vector<CellBox> boxes;
	uint64_t needed = IMPACT_GRID_WORDS;
	for( auto impact = m_impacts.rbegin(); impact != m_impacts.rend() && boxes.size() < MAX_IMPACTS_DRAWN; ++impact )
	{
		CellBox box;
		for( int c = 0; c < 3; ++c )
		{
			box.lo[c] = CellOf( ( std::min( impact->p0[c], impact->p1[c] ) - impact->radius - origin[c] ) * cellsPerUnit[c] );
			box.hi[c] = CellOf( ( std::max( impact->p0[c], impact->p1[c] ) + impact->radius - origin[c] ) * cellsPerUnit[c] );
		}
		needed += IMPACT_WORDS + box.GetCellCount();
		if( needed > room )
		{
			break;
		}
		boxes.push_back( box );
	}
	if( boxes.empty() )
	{
		return 0;
	}
	// Drawn oldest first
	std::reverse( boxes.begin(), boxes.end() );
	auto count = uint32_t( boxes.size() );
	auto impactsAt = words.size();
	words.resize( impactsAt + count * IMPACT_WORDS );
	for( uint32_t i = 0; i < count; ++i )
	{
		const auto& impact = m_impacts[m_impacts.size() - count + i];
		float age = float( ( now - impact.birth ) / ( impact.end - impact.birth ) );
		auto color = PackHalf4( impact.type == 0 ? impact.brush->EvaluateColor( age ) : Vector4( 0.0f, 0.0f, 0.0f, 0.0f ) );
		// As Painter.fxh reads it
		DrawnImpact drawn = {};
		drawn.p0 = impact.p0;
		drawn.radius = impact.radius;
		drawn.p1 = impact.p1;
		drawn.falloff = impact.falloff;
		drawn.brushType = impact.type;
		drawn.age = age;
		drawn.color[0] = uint32_t( color );
		drawn.color[1] = uint32_t( color >> 32 );
		memcpy( &words[impactsAt + i * IMPACT_WORDS], &drawn, sizeof( drawn ) );
	}
	AppendImpactGrid( boxes, cellsPerUnit, words );
	return count;
}
