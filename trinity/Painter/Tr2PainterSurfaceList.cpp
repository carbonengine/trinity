// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterSurfaceList.h"

using namespace Tr2PainterLayout;

namespace
{
// With shellOnly, bricks of the surface within this many bricks of the outside are kept (plus the margin): a brick the
// outside of a surface lies in can be two from the open bricks beyond it, as a triangle marks every brick it touches.
// Deeper ones are buried.
constexpr uint32_t SHELL_REACH = 2;

// How often a build checks whether it was cancelled, in triangles and in flooded pages
constexpr uint32_t CANCEL_CHECK_INTERVAL = 4096;

bool IsFinite( const Vector3& a )
{
	return std::isfinite( a.x ) && std::isfinite( a.y ) && std::isfinite( a.z );
}

/**
 * @brief Marks the bricks a triangle (object units) passes through or comes within the margin of.
 * @param walls When not null, also marks there the bricks the triangle itself passes through, margin aside.
 */
void MarkTriangle( const Tr2PainterGrid& grid, float marginUnits, const Vector3& a, const Vector3& b, const Vector3& c, Tr2PainterBrickSet& bricks, Tr2PainterBrickSet* walls )
{
	// In bricks from the origin: brick n covers [n, n + 1], faces included, so a point on a face marks both bricks
	float inverseSpan = 1.0f / grid.GetBrickSpan();
	const Vector3& origin = grid.origin;
	Vector3 v[3] = { ( a - origin ) * inverseSpan, ( b - origin ) * inverseSpan, ( c - origin ) * inverseSpan };
	if( !IsFinite( v[0] ) || !IsFinite( v[1] ) || !IsFinite( v[2] ) )
	{
		return;
	}
	// Plus a thousandth of a brick, so float rounding can't drop a brick a triangle touches
	constexpr float pad = 1e-3f;
	float margin = marginUnits * inverseSpan + pad;
	int64_t lo[3];
	int64_t hi[3];
	// The bricks the triangle itself spans, margin aside, along each axis
	int64_t wallLo[3];
	int64_t wallHi[3];
	for( int axis = 0; axis < 3; ++axis )
	{
		float low = std::min( { v[0][axis], v[1][axis], v[2][axis] } );
		float high = std::max( { v[0][axis], v[1][axis], v[2][axis] } );
		lo[axis] = std::max<int64_t>( int64_t( std::floor( low - margin ) ), 0 );
		hi[axis] = std::min<int64_t>( int64_t( std::floor( high + margin ) ), int64_t( grid.bricks[axis] ) - 1 );
		if( lo[axis] > hi[axis] )
		{
			return;
		}
		wallLo[axis] = int64_t( std::floor( low - pad ) );
		wallHi[axis] = int64_t( std::floor( high + pad ) );
	}
	bool single = lo[0] == hi[0] && lo[1] == hi[1] && lo[2] == hi[2];

	// The separating axis test of a triangle against a cube, set up once for the triangle: along the triangle's normal
	// and the cross products of the cube's axes with its edges, the brick's centre must lie within the triangle's extent
	// widened by the cube's radius. The cube's own axes can't separate a brick within the triangle's padded box, which
	// is all that's visited; for walls they are the wall range above.
	struct Axis
	{
		Vector3 axis;
		float lo;
		float hi;
		float wallLo;
		float wallHi;
	};
	Axis axes[10];
	uint32_t axisCount = 0;
	Vector3 edges[3] = { v[1] - v[0], v[2] - v[1], v[0] - v[2] };
	auto addAxis = [&]( const Vector3& axis ) {
		float p0 = Dot( axis, v[0] );
		float p1 = Dot( axis, v[1] );
		float p2 = Dot( axis, v[2] );
		float extent = std::abs( axis.x ) + std::abs( axis.y ) + std::abs( axis.z );
		float pMin = std::min( { p0, p1, p2 } );
		float pMax = std::max( { p0, p1, p2 } );
		axes[axisCount++] = { axis, pMin - ( 0.5f + margin ) * extent, pMax + ( 0.5f + margin ) * extent, pMin - ( 0.5f + pad ) * extent,
							  pMax + ( 0.5f + pad ) * extent };
	};
	// The normal first: it rejects most bricks of a large triangle's box
	addAxis( Cross( edges[0], edges[1] ) );
	const Vector3 units[3] = { Vector3( 1.0f, 0.0f, 0.0f ), Vector3( 0.0f, 1.0f, 0.0f ), Vector3( 0.0f, 0.0f, 1.0f ) };
	for( const auto& unit : units )
	{
		for( const auto& edge : edges )
		{
			addAxis( Cross( unit, edge ) );
		}
	}

	for( int64_t bz = lo[2]; bz <= hi[2]; ++bz )
	{
		for( int64_t by = lo[1]; by <= hi[1]; ++by )
		{
			for( int64_t bx = lo[0]; bx <= hi[0]; ++bx )
			{
				// A single brick holds the whole triangle
				bool wall = walls != nullptr;
				if( !single )
				{
					Vector3 centre( float( bx ) + 0.5f, float( by ) + 0.5f, float( bz ) + 0.5f );
					bool meets = true;
					for( uint32_t i = 0; i < axisCount && meets; ++i )
					{
						float p = Dot( axes[i].axis, centre );
						meets = p >= axes[i].lo && p <= axes[i].hi;
						wall = wall && p >= axes[i].wallLo && p <= axes[i].wallHi;
					}
					if( !meets )
					{
						continue;
					}
					wall = wall && bx >= wallLo[0] && bx <= wallHi[0] && by >= wallLo[1] && by <= wallHi[1] && bz >= wallLo[2] && bz <= wallHi[2];
				}
				auto x = uint32_t( bx );
				auto y = uint32_t( by );
				auto z = uint32_t( bz );
				auto top = grid.TopIndex( x, y, z );
				auto local = Tr2PainterGrid::PageLocalIndex( x, y, z );
				bricks.Insert( top, local );
				if( wall )
				{
					walls->Insert( top, local );
				}
			}
		}
	}
}

// A page's bricks as bits, by page-local index: word z holds layer z, bit x + 8 y, so moving along x shifts by 1, along
// y by 8, and along z goes to the next word
static_assert( PAGE_BRICKS == 8 && std::tuple_size_v<Tr2PainterPageBits> == PAGE_BRICKS, "the flood's bit maths takes 8 bricks a page side" );
constexpr uint64_t COLUMN_X0 = 0x0101010101010101ull;
constexpr uint64_t COLUMN_X7 = COLUMN_X0 << 7;
constexpr uint64_t ROW_Y0 = 0xffull;
constexpr uint64_t ROW_Y7 = ROW_Y0 << 56;
constexpr uint64_t ALL_BITS = ~uint64_t( 0 );

/**
 * @brief The bricks of a grid that are outside: those reached from beyond its box without passing through a wall
 * brick. Floods page by page: pages with walls keep a bit per brick, open pages (no walls) are reached as a whole.
 */
class OutsideFlood
{
public:
	/**
	 * @param walls Copied, so it may be a set the caller changes afterwards.
	 */
	OutsideFlood( const Tr2PainterGrid& grid, const Tr2PainterBrickSet& walls ) :
		m_grid( grid ),
		m_top{ grid.top[0], grid.top[1], grid.top[2] },
		m_wallPageOf( size_t( m_top[0] * m_top[1] * m_top[2] ), NO_SLOT ),
		m_openOutside( m_wallPageOf.size(), 0 )
	{
		m_wallPages.reserve( walls.GetPages().size() );
		for( const auto& [page, bits] : walls.GetPages() )
		{
			m_wallPageOf[page] = uint32_t( m_wallPages.size() );
			m_wallPages.push_back( { bits, {}, false } );
		}
	}

	/**
	 * @return False when cancelled before the flood finished.
	 */
	bool Run( const std::atomic<bool>& cancelled )
	{
		SeedFaces();
		uint32_t processed = 0;
		while( !m_queue.empty() )
		{
			if( ++processed % CANCEL_CHECK_INTERVAL == 0 && cancelled.load( std::memory_order_relaxed ) )
			{
				return false;
			}
			uint32_t page = m_queue.back();
			m_queue.pop_back();
			HandOn( page, Spread( page ) );
		}
		return true;
	}

	/**
	 * @brief The outside bricks of brick row y of layer z of a page, in the low PAGE_BRICKS bits; beyond the box is all
	 * outside.
	 */
	uint64_t Row( int64_t tx, int64_t ty, int64_t tz, int64_t y, int64_t z ) const
	{
		if( !InBox( tx, ty, tz ) )
		{
			return ROW_Y0;
		}
		auto page = PageIndex( tx, ty, tz );
		auto wallPage = m_wallPageOf[page];
		if( wallPage == NO_SLOT )
		{
			return m_openOutside[page] ? ROW_Y0 : 0;
		}
		return ( m_wallPages[wallPage].outside[size_t( z )] >> ( PAGE_BRICKS * y ) ) & ROW_Y0;
	}

private:
	struct WallPage
	{
		Tr2PainterPageBits walls;
		Tr2PainterPageBits outside;
		bool queued;
	};

	bool InBox( int64_t tx, int64_t ty, int64_t tz ) const
	{
		return tx >= 0 && ty >= 0 && tz >= 0 && tx < m_top[0] && ty < m_top[1] && tz < m_top[2];
	}

	uint32_t PageIndex( int64_t tx, int64_t ty, int64_t tz ) const
	{
		return uint32_t( tx + m_top[0] * ( ty + m_top[1] * tz ) );
	}

	/**
	 * @brief Adds bricks reached from a neighbour to a page, and queues the page when that reached new ones.
	 */
	void Reach( uint32_t page, const Tr2PainterPageBits& from )
	{
		auto wallPage = m_wallPageOf[page];
		if( wallPage == NO_SLOT )
		{
			if( !m_openOutside[page] && std::any_of( from.begin(), from.end(), []( uint64_t w ) { return w != 0; } ) )
			{
				m_openOutside[page] = 1;
				m_queue.push_back( page );
			}
			return;
		}
		auto& p = m_wallPages[wallPage];
		bool added = false;
		for( uint32_t z = 0; z < PAGE_BRICKS; ++z )
		{
			uint64_t add = from[z] & ~p.walls[z] & ~p.outside[z];
			p.outside[z] |= add;
			added |= add != 0;
		}
		if( added && !p.queued )
		{
			p.queued = true;
			m_queue.push_back( page );
		}
	}

	/**
	 * @brief Beyond the box is outside: reaches every page on the box's faces from there.
	 */
	void SeedFaces()
	{
		for( int64_t tz = 0; tz < m_top[2]; ++tz )
		{
			for( int64_t ty = 0; ty < m_top[1]; ++ty )
			{
				for( int64_t tx = 0; tx < m_top[0]; ++tx )
				{
					if( tx != 0 && tx != m_top[0] - 1 && ty != 0 && ty != m_top[1] - 1 && tz != 0 && tz != m_top[2] - 1 )
					{
						continue;
					}
					Tr2PainterPageBits seed{};
					for( uint32_t z = 0; z < PAGE_BRICKS; ++z )
					{
						seed[z] |= ( tx == 0 ? COLUMN_X0 : 0 ) | ( tx == m_top[0] - 1 ? COLUMN_X7 : 0 );
						seed[z] |= ( ty == 0 ? ROW_Y0 : 0 ) | ( ty == m_top[1] - 1 ? ROW_Y7 : 0 );
					}
					seed[0] |= tz == 0 ? ALL_BITS : 0;
					seed[PAGE_BRICKS - 1] |= tz == m_top[2] - 1 ? ALL_BITS : 0;
					Reach( PageIndex( tx, ty, tz ), seed );
				}
			}
		}
	}

	/**
	 * @brief Spreads the outside through a queued page's open bricks until nothing changes.
	 * @return The page's outside bricks.
	 */
	Tr2PainterPageBits Spread( uint32_t page )
	{
		auto wallPage = m_wallPageOf[page];
		if( wallPage == NO_SLOT )
		{
			Tr2PainterPageBits all;
			all.fill( ALL_BITS );
			return all;
		}
		auto& p = m_wallPages[wallPage];
		p.queued = false;
		for( ;; )
		{
			Tr2PainterPageBits next;
			for( uint32_t z = 0; z < PAGE_BRICKS; ++z )
			{
				uint64_t w = p.outside[z];
				uint64_t spread = w | ( ( w << 1 ) & ~COLUMN_X0 ) | ( ( w >> 1 ) & ~COLUMN_X7 ) | ( w << 8 ) | ( w >> 8 );
				spread |= z > 0 ? p.outside[z - 1] : 0;
				spread |= z + 1 < PAGE_BRICKS ? p.outside[z + 1] : 0;
				next[z] = spread & ~p.walls[z];
			}
			if( next == p.outside )
			{
				return next;
			}
			p.outside = next;
		}
	}

	/**
	 * @brief Hands the outside bricks on a page's faces to its neighbours, as the bricks on their facing sides.
	 */
	void HandOn( uint32_t page, const Tr2PainterPageBits& outside )
	{
		// Along x and y, each layer's face bits shifted onto the neighbour's facing side (left for a positive shift)
		struct Side
		{
			int64_t dx;
			int64_t dy;
			uint64_t face;
			int32_t shift;
		};
		static constexpr Side SIDES[] = { { 1, 0, COLUMN_X7, -7 }, { -1, 0, COLUMN_X0, 7 }, { 0, 1, ROW_Y7, -56 }, { 0, -1, ROW_Y0, 56 } };
		uint32_t t[3];
		m_grid.TopCoord( page, t );
		int64_t tx = t[0];
		int64_t ty = t[1];
		int64_t tz = t[2];
		Tr2PainterPageBits face;
		for( const auto& side : SIDES )
		{
			if( InBox( tx + side.dx, ty + side.dy, tz ) )
			{
				for( uint32_t z = 0; z < PAGE_BRICKS; ++z )
				{
					uint64_t bits = outside[z] & side.face;
					face[z] = side.shift > 0 ? bits << side.shift : bits >> -side.shift;
				}
				Reach( PageIndex( tx + side.dx, ty + side.dy, tz ), face );
			}
		}
		// Along z, the facing layer
		if( InBox( tx, ty, tz + 1 ) )
		{
			face.fill( 0 );
			face[0] = outside[PAGE_BRICKS - 1];
			Reach( PageIndex( tx, ty, tz + 1 ), face );
		}
		if( InBox( tx, ty, tz - 1 ) )
		{
			face.fill( 0 );
			face[PAGE_BRICKS - 1] = outside[0];
			Reach( PageIndex( tx, ty, tz - 1 ), face );
		}
	}

	const Tr2PainterGrid& m_grid;
	const int64_t m_top[3];
	// Per page: its entry in m_wallPages, NO_SLOT for an open page
	std::vector<uint32_t> m_wallPageOf;
	std::vector<WallPage> m_wallPages;
	// Per open page: whether the outside reached it
	std::vector<uint8_t> m_openOutside;
	std::vector<uint32_t> m_queue;
};

/**
 * @brief Keeps the bricks within SHELL_REACH bricks (plus the margin) of the outside, a box of that reach around each,
 * and drops the rest as buried.
 */
void KeepNearOutside( const Tr2PainterGrid& grid, float marginUnits, const OutsideFlood& outside, Tr2PainterBrickSet& bricks )
{
	// A row of bricks along x, padded by the reach on both sides, fits a 64-bit word
	float marginBricks = marginUnits / grid.GetBrickSpan();
	int64_t reachBricks = std::min<int64_t>( SHELL_REACH + int64_t( std::ceil( marginBricks ) ), ( 64 - PAGE_BRICKS ) / 2 );
	const int64_t paddedSide = PAGE_BRICKS + 2 * reachBricks;
	const uint64_t paddedRow = paddedSide == 64 ? ALL_BITS : ( uint64_t( 1 ) << paddedSide ) - 1;
	auto floorPage = []( int64_t brick ) { return brick >= 0 ? brick / PAGE_BRICKS : ( brick - int64_t( PAGE_BRICKS ) + 1 ) / PAGE_BRICKS; };

	std::vector<uint64_t> rows( size_t( paddedSide * paddedSide ) );
	std::vector<uint64_t> rowsY( size_t( PAGE_BRICKS * paddedSide ) );
	std::vector<uint32_t> emptied;
	for( auto& [page, bits] : bricks.GetPages() )
	{
		uint32_t t[3];
		grid.TopCoord( page, t );
		int64_t base[3];
		for( int c = 0; c < 3; ++c )
		{
			base[c] = int64_t( t[c] ) * PAGE_BRICKS - reachBricks;
		}
		// Gather the padded block's outside bricks, a row per (y, z), and widen each row along x
		for( int64_t lz = 0; lz < paddedSide; ++lz )
		{
			int64_t bz = base[2] + lz;
			int64_t tz = floorPage( bz );
			for( int64_t ly = 0; ly < paddedSide; ++ly )
			{
				int64_t by = base[1] + ly;
				int64_t ty = floorPage( by );
				uint64_t row = 0;
				for( int64_t tx = floorPage( base[0] ); tx <= floorPage( base[0] + paddedSide - 1 ); ++tx )
				{
					uint64_t pageRow = outside.Row( tx, ty, tz, by - ty * PAGE_BRICKS, bz - tz * PAGE_BRICKS );
					int64_t shift = tx * PAGE_BRICKS - base[0];
					row |= shift >= 0 ? pageRow << shift : pageRow >> -shift;
				}
				uint64_t widened = row;
				for( int64_t k = 1; k <= reachBricks; ++k )
				{
					widened |= ( row << k ) | ( row >> k );
				}
				rows[size_t( ly + paddedSide * lz )] = widened & paddedRow;
			}
		}
		// Widen along y, for the page's own rows
		for( int64_t lz = 0; lz < paddedSide; ++lz )
		{
			for( int64_t y = 0; y < PAGE_BRICKS; ++y )
			{
				uint64_t widened = 0;
				for( int64_t ly = y; ly <= y + 2 * reachBricks; ++ly )
				{
					widened |= rows[size_t( ly + paddedSide * lz )];
				}
				rowsY[size_t( y + PAGE_BRICKS * lz )] = widened;
			}
		}
		// Widen along z, for the page's own layers, and keep the bricks of the list that lie within it
		bool empty = true;
		for( int64_t z = 0; z < PAGE_BRICKS; ++z )
		{
			uint64_t keep = 0;
			for( int64_t y = 0; y < PAGE_BRICKS; ++y )
			{
				uint64_t widened = 0;
				for( int64_t lz = z; lz <= z + 2 * reachBricks; ++lz )
				{
					widened |= rowsY[size_t( y + PAGE_BRICKS * lz )];
				}
				keep |= ( ( widened >> reachBricks ) & ROW_Y0 ) << ( PAGE_BRICKS * y );
			}
			bits[size_t( z )] &= keep;
			empty &= bits[size_t( z )] == 0;
		}
		if( empty )
		{
			emptied.push_back( page );
		}
	}
	for( auto page : emptied )
	{
		bricks.ErasePage( page );
	}
}
}

Tr2PainterSurfaceList BuildPainterSurfaceList( const Tr2PainterGrid& grid, const std::vector<Vector3>& triangles, float marginUnits, bool shellOnly, const std::atomic<bool>& cancelled )
{
	TRINITY_STATS_ZONE( "Tr2Painter::BuildSurfaceList" );
	Tr2PainterSurfaceList list;
	// The bricks the triangles themselves pass through wall the outside in. Without a margin they are the list itself.
	Tr2PainterBrickSet walls;
	bool separateWalls = shellOnly && marginUnits > 0.0f;
	for( size_t i = 0; i + 2 < triangles.size(); i += 3 )
	{
		if( i % ( 3 * CANCEL_CHECK_INTERVAL ) == 0 && cancelled.load( std::memory_order_relaxed ) )
		{
			return list;
		}
		MarkTriangle( grid, marginUnits, triangles[i], triangles[i + 1], triangles[i + 2], list.bricks, separateWalls ? &walls : nullptr );
	}
	list.brickCount = list.bricks.Count();
	if( shellOnly && !cancelled.load( std::memory_order_relaxed ) )
	{
		TRINITY_STATS_ZONE( "Tr2Painter::DropBuriedBricks" );
		// Without separate walls the list is its own walls, which the flood copies before bricks are dropped from the list
		OutsideFlood outside( grid, separateWalls ? walls : list.bricks );
		if( outside.Run( cancelled ) )
		{
			KeepNearOutside( grid, marginUnits, outside, list.bricks );
		}
		auto kept = list.bricks.Count();
		list.buriedCount = list.brickCount - kept;
		list.brickCount = kept;
	}
	return list;
}
