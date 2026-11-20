// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2Painter.h"

using namespace Tr2PainterLayout;

namespace
{
// Most top-level table entries a painter may have (8 MB of CPU table)
constexpr uint64_t MAX_TOP_ENTRIES = uint64_t( 1 ) << 21;

struct Double3
{
	double x;
	double y;
	double z;

	double operator[]( int i ) const
	{
		return i == 0 ? x : ( i == 1 ? y : z );
	}
};

Double3 ToDouble3( const Vector3& v )
{
	return { v.x, v.y, v.z };
}

Double3 operator+( const Double3& a, const Double3& b )
{
	return { a.x + b.x, a.y + b.y, a.z + b.z };
}

Double3 operator-( const Double3& a, const Double3& b )
{
	return { a.x - b.x, a.y - b.y, a.z - b.z };
}

Double3 operator*( const Double3& a, double s )
{
	return { a.x * s, a.y * s, a.z * s };
}

double Dot( const Double3& a, const Double3& b )
{
	return a.x * b.x + a.y * b.y + a.z * b.z;
}

bool IsFinite( const Double3& a )
{
	return std::isfinite( a.x ) && std::isfinite( a.y ) && std::isfinite( a.z );
}

double Saturate( double v )
{
	return std::min( std::max( v, 0.0 ), 1.0 );
}

uint32_t TexelIndex( uint32_t i, uint32_t j, uint32_t k )
{
	return i + BRICK_TEXELS * ( j + BRICK_TEXELS * k );
}

uint32_t ToUnorm8( double v )
{
	return uint32_t( Saturate( v ) * 255.0 + 0.5 );
}

uint32_t CombineStain( uint32_t existing, uint32_t painted, int32_t addMask )
{
	uint32_t result = 0;
	for( uint32_t c = 0; c < 4; ++c )
	{
		uint32_t e = ( existing >> ( 8 * c ) ) & 0xff;
		uint32_t p = ( painted >> ( 8 * c ) ) & 0xff;
		uint32_t v = ( addMask & ( 1 << c ) ) ? std::min( e + p, 255u ) : std::max( e, p );
		result |= v << ( 8 * c );
	}
	return result;
}

Vector4 UnpackStain( uint32_t texel )
{
	return Vector4(
		float( texel & 0xff ) / 255.0f,
		float( ( texel >> 8 ) & 0xff ) / 255.0f,
		float( ( texel >> 16 ) & 0xff ) / 255.0f,
		float( ( texel >> 24 ) & 0xff ) / 255.0f );
}

Vector4 Add( const Vector4& a, const Vector4& b, float scale )
{
	return Vector4( a.x + b.x * scale, a.y + b.y * scale, a.z + b.z * scale, a.w + b.w * scale );
}

/**
 * @brief A segment, measured against in object units. Paint depends only on the distance to it, so a hit paints the
 * same whatever direction it came from: a surface the segment lies on gets the footprint a head-on hit would leave.
 */
struct Segment
{
	Double3 p0;
	Double3 direction;
	double length2;

	Segment( const Double3& start, const Double3& end ) :
		p0( start ),
		direction( end - start ),
		length2( Dot( direction, direction ) )
	{
	}

	/**
	 * @brief Squared distance from a point to the segment.
	 */
	double Distance2( const Double3& x ) const
	{
		Double3 v = x - p0;
		double t = length2 > 1e-18 ? Saturate( Dot( v, direction ) / length2 ) : 0.0;
		Double3 offset = v - direction * t;
		return Dot( offset, offset );
	}
};

/**
 * @brief Counts a paint call's CPU time in the pool's stats when the call returns.
 */
class PaintCallTimer
{
public:
	explicit PaintCallTimer( uint32_t segments ) :
		m_segments( segments )
	{
	}

	void AddSegments( uint32_t segments )
	{
		m_segments += segments;
	}

	~PaintCallTimer()
	{
		// The pool doesn't exist before the first paint that gets far enough to register
		if( auto pool = Tr2PainterPool::GetIfCreated() )
		{
			pool->CountPaint( m_stopwatch.GetNanoseconds(), m_segments );
		}
	}

private:
	Tr2PainterStopwatch m_stopwatch;
	uint32_t m_segments;
};
}

// --------------------------------------------------------------------------------------
// Construction and configuration

Tr2Painter::Tr2Painter( IRoot* )
{
}

Tr2Painter::~Tr2Painter()
{
	if( m_registered )
	{
		Clear();
		ReleaseTable();
		Tr2PainterPool::Get().UnregisterPainter( this );
	}
}

void Tr2Painter::RegisterWithPool()
{
	// Done on first use rather than on construction, so creating a painter doesn't create the pool
	if( !m_registered )
	{
		Tr2PainterPool::Get().RegisterPainter( this );
		m_registered = true;
	}
}

bool Tr2Painter::Initialize()
{
	RebuildLayout();
	return true;
}

bool Tr2Painter::OnModified( Be::Var* value )
{
	if( IsMatch( value, m_boundsMin ) || IsMatch( value, m_boundsMax ) || IsMatch( value, m_metresPerUnit ) || IsMatch( value, m_texelSize ) )
	{
		RebuildLayout();
	}
	return true;
}

void Tr2Painter::RebuildLayout()
{
	// The brick grid changes, so existing paint can't be kept, and the table changes size
	Clear();
	ReleaseTable();
	m_layout = Layout();
	m_topTable.clear();
	m_tableFailed = false;

	if( !( m_metresPerUnit > 0.0f ) || !( m_texelSize > 0.0f ) )
	{
		return;
	}
	double texel = double( m_texelSize ) / double( m_metresPerUnit );
	double span = texel * BRICK_SPAN;
	uint64_t topEntries = 1;
	for( int c = 0; c < 3; ++c )
	{
		double extent = double( ( &m_boundsMax.x )[c] ) - double( ( &m_boundsMin.x )[c] );
		if( !( extent > 0.0 ) || !std::isfinite( extent ) )
		{
			return;
		}
		// Enough bricks that a point at boundsMax still has one
		double bricks = std::floor( extent / span ) + 1.0;
		double top = std::ceil( bricks / PAGE_BRICKS );
		if( top > double( MAX_TOP_ENTRIES ) )
		{
			CCP_LOGERR( "Tr2Painter: bounds are too large for a texel size of %g m; use a larger texelSize", m_texelSize );
			return;
		}
		m_layout.top[c] = uint32_t( top );
		m_layout.bricks[c] = m_layout.top[c] * PAGE_BRICKS;
		m_layout.origin[c] = ( &m_boundsMin.x )[c];
		topEntries *= m_layout.top[c];
	}
	if( topEntries > MAX_TOP_ENTRIES )
	{
		CCP_LOGERR( "Tr2Painter: bounds are too large for a texel size of %g m; use a larger texelSize", m_texelSize );
		return;
	}
	m_layout.texel = texel;
	m_layout.valid = true;
	m_topTable.assign( size_t( topEntries ), 0 );
	m_topDirty = true;
}

// --------------------------------------------------------------------------------------
// Brick addressing

uint32_t Tr2Painter::BrickKey( uint32_t bx, uint32_t by, uint32_t bz ) const
{
	return bx + m_layout.bricks[0] * ( by + m_layout.bricks[1] * bz );
}

void Tr2Painter::BrickCoord( uint32_t key, uint32_t& bx, uint32_t& by, uint32_t& bz ) const
{
	bx = key % m_layout.bricks[0];
	by = ( key / m_layout.bricks[0] ) % m_layout.bricks[1];
	bz = key / ( m_layout.bricks[0] * m_layout.bricks[1] );
}

uint32_t Tr2Painter::TopIndex( uint32_t key ) const
{
	uint32_t bx, by, bz;
	BrickCoord( key, bx, by, bz );
	return bx / PAGE_BRICKS + m_layout.top[0] * ( by / PAGE_BRICKS + m_layout.top[1] * ( bz / PAGE_BRICKS ) );
}

uint32_t Tr2Painter::PageLocalIndex( uint32_t key ) const
{
	uint32_t bx, by, bz;
	BrickCoord( key, bx, by, bz );
	return bx % PAGE_BRICKS + PAGE_BRICKS * ( by % PAGE_BRICKS + PAGE_BRICKS * ( bz % PAGE_BRICKS ) );
}

// --------------------------------------------------------------------------------------
// Brick bookkeeping

bool Tr2Painter::AcquireBrick( uint32_t key )
{
	if( m_bricks.count( key ) )
	{
		return true;
	}
	auto& pool = Tr2PainterPool::Get();
	auto top = TopIndex( key );
	uint32_t page;
	if( m_topTable[top] == 0 )
	{
		page = pool.AllocatePage();
		if( page == NO_SLOT )
		{
			return false;
		}
		m_topTable[top] = page + 1;
		m_topDirty = true;
	}
	else
	{
		page = m_topTable[top] - 1;
	}
	pool.AddPageRef( page );
	m_bricks.emplace( key, Brick() );
	return true;
}

void Tr2Painter::UpdatePageEntry( uint32_t key, const Brick& brick )
{
	auto top = TopIndex( key );
	if( m_topTable[top] == 0 )
	{
		return;
	}
	uint32_t stain = brick.stainSlot != NO_SLOT ? brick.stainSlot + 1 : 0;
	uint32_t alive = brick.aliveSlot != NO_SLOT ? brick.aliveSlot + 1 : 0;
	Tr2PainterPool::Get().SetPageEntry( m_topTable[top] - 1, PageLocalIndex( key ), stain | ( alive << 16 ) );
}

void Tr2Painter::ReleaseBrick( uint32_t key )
{
	auto& pool = Tr2PainterPool::Get();
	auto top = TopIndex( key );
	if( m_topTable[top] != 0 )
	{
		auto page = m_topTable[top] - 1;
		pool.SetPageEntry( page, PageLocalIndex( key ), 0 );
		if( pool.ReleasePageRef( page ) )
		{
			m_topTable[top] = 0;
			m_topDirty = true;
		}
	}
	m_bricks.erase( key );
}

void Tr2Painter::RemoveBrickIfEmpty( uint32_t key )
{
	auto it = m_bricks.find( key );
	if( it == m_bricks.end() || it->second.stain || it->second.alive )
	{
		return;
	}
	ReleaseBrick( key );
}

void Tr2Painter::FreeStain( Brick& brick )
{
	if( !brick.stain )
	{
		return;
	}
	Tr2PainterPool::Get().FreeStainSlot( brick.stainSlot );
	brick.stain.reset();
	brick.stainSlot = NO_SLOT;
	brick.stainDirty = false;
	--m_stainBrickCount;
}

void Tr2Painter::FreeAlive( Brick& brick )
{
	if( !brick.alive )
	{
		return;
	}
	Tr2PainterPool::Get().FreeAliveSlot( brick.aliveSlot );
	brick.alive.reset();
	brick.aliveSlot = NO_SLOT;
	brick.aliveDirty = false;
	--m_aliveBrickCount;
}

void Tr2Painter::OnStainSlotEvicted( uint32_t brickKey )
{
	auto it = m_bricks.find( brickKey );
	if( it == m_bricks.end() || !it->second.stain )
	{
		return;
	}
	auto& brick = it->second;
	brick.stain.reset();
	brick.stainSlot = NO_SLOT;
	brick.stainDirty = false;
	--m_stainBrickCount;
	UpdatePageEntry( brickKey, brick );
	RemoveBrickIfEmpty( brickKey );
}

void Tr2Painter::OnAliveSlotEvicted( uint32_t brickKey )
{
	auto it = m_bricks.find( brickKey );
	if( it == m_bricks.end() || !it->second.alive )
	{
		return;
	}
	auto& brick = it->second;
	brick.alive.reset();
	brick.aliveSlot = NO_SLOT;
	brick.aliveDirty = false;
	--m_aliveBrickCount;
	UpdatePageEntry( brickKey, brick );
	RemoveBrickIfEmpty( brickKey );
}

// --------------------------------------------------------------------------------------
// Alive state

uint32_t Tr2Painter::ToState( double death, uint32_t brush ) const
{
	// Round up so a texel that is alive now still is after quantizing
	double ticks = std::ceil( ( death - m_epoch ) * ALIVE_TICKS_PER_SECOND );
	uint32_t clamped = ticks < 1.0 ? 1u : ( ticks > double( ALIVE_MAX_TICKS ) ? ALIVE_MAX_TICKS : uint32_t( ticks ) );
	return ( clamped << 8 ) | ( brush & 0xff );
}

double Tr2Painter::ToSeconds( uint32_t state ) const
{
	return m_epoch + double( state >> 8 ) / ALIVE_TICKS_PER_SECOND;
}

void Tr2Painter::RebaseEpoch( double earlierEpoch )
{
	// Move the epoch back by whole ticks and shift every stored death forward by as many
	uint64_t shift = uint64_t( std::ceil( ( m_epoch - earlierEpoch ) * ALIVE_TICKS_PER_SECOND ) );
	m_epoch -= double( shift ) / ALIVE_TICKS_PER_SECOND;
	for( auto& [key, brick] : m_bricks )
	{
		if( !brick.alive )
		{
			continue;
		}
		for( auto& state : *brick.alive )
		{
			if( state != 0 )
			{
				uint64_t ticks = std::min<uint64_t>( ( state >> 8 ) + shift, ALIVE_MAX_TICKS );
				state = uint32_t( ticks << 8 ) | ( state & 0xff );
			}
		}
		// Shaders read the shifted state against the new epoch's clock
		if( !brick.aliveDirty )
		{
			brick.aliveDirty = true;
			m_dirtyAlive.push_back( key );
		}
	}
}

Vector4 Tr2Painter::EvaluateAliveTexel( uint32_t state, double now ) const
{
	if( state == 0 )
	{
		return Vector4( 0.0f, 0.0f, 0.0f, 0.0f );
	}
	double remaining = ToSeconds( state ) - now;
	if( remaining <= 0.0 )
	{
		return Vector4( 0.0f, 0.0f, 0.0f, 0.0f );
	}
	// The pool keeps a brush's entry while any paint painted with it can glow
	const Tr2PainterBrush* brush = Tr2PainterPool::Get().GetBrush( state & 0xff );
	if( !brush || !( brush->m_aliveTime > 0.0f ) )
	{
		return Vector4( 0.0f, 0.0f, 0.0f, 0.0f );
	}
	return brush->EvaluateAliveColor( float( 1.0 - remaining / brush->m_aliveTime ) );
}

// --------------------------------------------------------------------------------------
// Painting

BlueStdResult Tr2Painter::PaintSegment( const Vector3& p0, const Vector3& p1, Tr2PainterBrush* brush, double age )
{
	TRINITY_STATS_ZONE( "Tr2Painter::PaintSegment" );
	PaintCallTimer timer( 0 );
	if( !m_layout.valid )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "The painter has no valid layout: set boundsMin below boundsMax, and a positive texelSize and metresPerUnit" );
	}
	if( !brush )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "brush is None" );
	}
	if( !IsFinite( ToDouble3( p0 ) ) || !IsFinite( ToDouble3( p1 ) ) || !std::isfinite( age ) )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "Segment points and age must be finite" );
	}

	RegisterWithPool();
	auto& pool = Tr2PainterPool::Get();
	// A slightly negative age can come from clock skew between whoever measured it and this client
	double birth = pool.GetPaintTime() - std::max( age, 0.0 );
	if( !m_visible )
	{
		// No owner shows the paint: paint it once one does, with the age it has by then
		if( m_deferred.size() >= MAX_DEFERRED_SEGMENTS )
		{
			// Keeps the queue bounded; the oldest is painted as it would be once shown
			auto oldest = std::move( m_deferred.front() );
			m_deferred.pop_front();
			PaintNow( oldest.p0, oldest.p1, oldest.brush, oldest.birth );
			timer.AddSegments( 1 );
		}
		m_deferred.push_back( { p0, p1, brush, birth } );
		pool.CountDeferredSegment();
		return BlueStdResult();
	}
	PaintNow( p0, p1, brush, birth );
	timer.AddSegments( 1 );
	return BlueStdResult();
}

void Tr2Painter::PaintNow( const Vector3& p0, const Vector3& p1, Tr2PainterBrush* brush, double birth )
{
	Double3 start = ToDouble3( p0 );
	Double3 end = ToDouble3( p1 );
	auto& pool = Tr2PainterPool::Get();
	double now = pool.GetPaintTime();

	// A texel dies at birth + aliveTime * weight, so nothing outlives the centre
	bool paintAlive = brush->PaintsAlive() && birth + double( brush->m_aliveTime ) > now;
	bool paintStain = brush->PaintsStain();
	if( !paintAlive && !paintStain )
	{
		return;
	}

	double unitsPerMetre = 1.0 / double( m_metresPerUnit );
	double texel = m_layout.texel;
	double span = texel * BRICK_SPAN;
	double aliveRadius = double( brush->m_aliveRadius ) * unitsPerMetre;
	double stainRadius = double( brush->m_stainRadius ) * unitsPerMetre;
	double aliveFalloff = std::max( double( brush->m_aliveFalloff ), 0.0 );
	double aliveTime = brush->m_aliveTime;
	double stainValue[4] = { brush->m_stainValue.x, brush->m_stainValue.y, brush->m_stainValue.z, brush->m_stainValue.w };
	int32_t addMask = brush->m_stainAddMask;

	Segment segment( start, end );
	// Every painted point lies within this distance of the segment
	double reach = std::max( paintAlive ? aliveRadius : 0.0, paintStain ? stainRadius : 0.0 );
	double reach2 = reach * reach;

	double lo[3];
	double hi[3];
	int64_t brickLo[3];
	int64_t brickHi[3];
	for( int c = 0; c < 3; ++c )
	{
		lo[c] = std::min( start[c], end[c] ) - reach;
		hi[c] = std::max( start[c], end[c] ) + reach;
		// Brick b holds texels from 7b to 7b + 7 (faces included)
		brickLo[c] = std::max<int64_t>( int64_t( std::ceil( ( lo[c] - m_layout.origin[c] ) / span - 1.0 ) ), 0 );
		brickHi[c] = std::min<int64_t>( int64_t( std::floor( ( hi[c] - m_layout.origin[c] ) / span ) ), int64_t( m_layout.bricks[c] ) - 1 );
		if( brickLo[c] > brickHi[c] )
		{
			return;
		}
	}

	uint32_t brushEntry = 0;
	if( paintAlive )
	{
		// Shaders find the brush's alive curve through its entry in the pool's brush table
		brushEntry = pool.AcquireBrush( brush, birth + aliveTime );
		if( brushEntry == NO_SLOT )
		{
			// Every entry holds a brush whose paint still glows: leave the stain without the glow
			paintAlive = false;
			if( !paintStain )
			{
				return;
			}
		}
	}
	if( paintAlive )
	{
		// Death times count from the epoch, so it must not be later than any birth
		if( !m_epochValid )
		{
			m_epoch = birth;
			m_epochValid = true;
		}
		else if( birth < m_epoch )
		{
			RebaseEpoch( birth );
		}
	}

	double brickHalfDiagonal = span * std::sqrt( 3.0 ) * 0.5;
	StainTexels stainPainted;
	AliveTexels alivePainted;

	for( int64_t bz = brickLo[2]; bz <= brickHi[2]; ++bz )
	{
		for( int64_t by = brickLo[1]; by <= brickHi[1]; ++by )
		{
			for( int64_t bx = brickLo[0]; bx <= brickHi[0]; ++bx )
			{
				Double3 brickOrigin = {
					m_layout.origin[0] + span * double( bx ),
					m_layout.origin[1] + span * double( by ),
					m_layout.origin[2] + span * double( bz ),
				};
				Double3 brickCentre = brickOrigin + Double3{ span * 0.5, span * 0.5, span * 0.5 };
				if( std::sqrt( segment.Distance2( brickCentre ) ) > reach + brickHalfDiagonal )
				{
					continue;
				}

				// Texels of this brick inside the footprint's box
				uint32_t texelLo[3];
				uint32_t texelHi[3];
				bool empty = false;
				for( int c = 0; c < 3; ++c )
				{
					double first = std::ceil( ( lo[c] - brickOrigin[c] ) / texel );
					double last = std::floor( ( hi[c] - brickOrigin[c] ) / texel );
					first = std::max( first, 0.0 );
					last = std::min( last, double( BRICK_SPAN ) );
					if( first > last )
					{
						empty = true;
						break;
					}
					texelLo[c] = uint32_t( first );
					texelHi[c] = uint32_t( last );
				}
				if( empty )
				{
					continue;
				}

				bool anyStain = false;
				bool anyAlive = false;
				double maxDeath = -std::numeric_limits<double>::infinity();
				stainPainted.fill( 0 );
				alivePainted.fill( 0 );

				for( uint32_t k = texelLo[2]; k <= texelHi[2]; ++k )
				{
					for( uint32_t j = texelLo[1]; j <= texelHi[1]; ++j )
					{
						for( uint32_t i = texelLo[0]; i <= texelHi[0]; ++i )
						{
							Double3 position = brickOrigin + Double3{ texel * i, texel * j, texel * k };
							double distance2 = segment.Distance2( position );
							if( distance2 >= reach2 )
							{
								continue;
							}
							double distance = std::sqrt( distance2 );
							uint32_t index = TexelIndex( i, j, k );
							if( paintStain && distance < stainRadius )
							{
								double proximity = 1.0 - distance / stainRadius;
								uint32_t packed = 0;
								for( uint32_t c = 0; c < 4; ++c )
								{
									packed |= ToUnorm8( stainValue[c] * proximity ) << ( 8 * c );
								}
								if( packed != 0 )
								{
									stainPainted[index] = packed;
									anyStain = true;
								}
							}
							if( paintAlive && distance < aliveRadius )
							{
								double weight = std::pow( 1.0 - distance / aliveRadius, aliveFalloff );
								double death = birth + aliveTime * Saturate( weight );
								if( weight > 0.0 && death > now )
								{
									alivePainted[index] = ToState( death, brushEntry );
									maxDeath = std::max( maxDeath, death );
									anyAlive = true;
								}
							}
						}
					}
				}

				if( !anyStain && !anyAlive )
				{
					continue;
				}
				auto key = BrickKey( uint32_t( bx ), uint32_t( by ), uint32_t( bz ) );
				if( !AcquireBrick( key ) )
				{
					pool.CountDroppedBrick();
					continue;
				}
				// Allocating a slot may evict other bricks, but never this one, so the reference stays valid
				Brick& brick = m_bricks[key];

				if( anyStain )
				{
					if( !brick.stain )
					{
						auto slot = pool.AllocateStainSlot( this, key );
						if( slot != NO_SLOT )
						{
							brick.stain = std::make_unique<StainTexels>();
							brick.stain->fill( 0 );
							brick.stainSlot = slot;
							++m_stainBrickCount;
						}
					}
					else
					{
						pool.TouchStainSlot( brick.stainSlot );
					}
					if( brick.stain )
					{
						for( uint32_t index = 0; index < BRICK_TEXEL_COUNT; ++index )
						{
							if( stainPainted[index] )
							{
								( *brick.stain )[index] = CombineStain( ( *brick.stain )[index], stainPainted[index], addMask );
							}
						}
						if( !brick.stainDirty )
						{
							brick.stainDirty = true;
							m_dirtyStain.push_back( key );
						}
					}
				}

				if( anyAlive )
				{
					if( !brick.alive )
					{
						auto slot = pool.AllocateAliveSlot( this, key );
						if( slot != NO_SLOT )
						{
							brick.alive = std::make_unique<AliveTexels>();
							brick.alive->fill( 0 );
							brick.aliveSlot = slot;
							++m_aliveBrickCount;
							m_liveBricks.push_back( key );
							m_liveBricksSorted = false;
						}
					}
					if( brick.alive )
					{
						for( uint32_t index = 0; index < BRICK_TEXEL_COUNT; ++index )
						{
							( *brick.alive )[index] = std::max( ( *brick.alive )[index], alivePainted[index] );
						}
						pool.RaiseAliveSlotDeath( brick.aliveSlot, maxDeath );
						if( !brick.aliveDirty )
						{
							brick.aliveDirty = true;
							m_dirtyAlive.push_back( key );
						}
					}
				}

				UpdatePageEntry( key, brick );
				RemoveBrickIfEmpty( key );
			}
		}
	}
}

void Tr2Painter::PaintDeferred()
{
	if( m_deferred.empty() )
	{
		return;
	}
	TRINITY_STATS_ZONE( "Tr2Painter::PaintDeferred" );
	PaintCallTimer timer( uint32_t( m_deferred.size() ) );
	// Taken first, so the queue is empty whatever painting does
	auto deferred = std::move( m_deferred );
	m_deferred.clear();
	for( const auto& segment : deferred )
	{
		PaintNow( segment.p0, segment.p1, segment.brush, segment.birth );
	}
}

void Tr2Painter::ClearRegion( const Vector3& boxMin, const Vector3& boxMax )
{
	// Queued segments were painted before the clear; painted first, so their time isn't counted twice
	PaintDeferred();
	PaintCallTimer timer( 0 );
	if( !m_layout.valid )
	{
		return;
	}
	double texel = m_layout.texel;
	double span = texel * BRICK_SPAN;
	double lo[3];
	double hi[3];
	for( int c = 0; c < 3; ++c )
	{
		lo[c] = std::min( ( &boxMin.x )[c], ( &boxMax.x )[c] );
		hi[c] = std::max( ( &boxMin.x )[c], ( &boxMax.x )[c] );
	}
	// Texels on the box's faces are cleared too (in texel units)
	double tolerance = 1e-6;

	std::vector<uint32_t> touched;
	for( auto& [key, brick] : m_bricks )
	{
		uint32_t b[3];
		BrickCoord( key, b[0], b[1], b[2] );
		uint32_t texelLo[3];
		uint32_t texelHi[3];
		bool empty = false;
		for( int c = 0; c < 3; ++c )
		{
			double brickOrigin = m_layout.origin[c] + span * b[c];
			double first = std::max( std::ceil( ( lo[c] - brickOrigin ) / texel - tolerance ), 0.0 );
			double last = std::min( std::floor( ( hi[c] - brickOrigin ) / texel + tolerance ), double( BRICK_SPAN ) );
			if( first > last )
			{
				empty = true;
				break;
			}
			texelLo[c] = uint32_t( first );
			texelHi[c] = uint32_t( last );
		}
		if( empty )
		{
			continue;
		}
		for( uint32_t k = texelLo[2]; k <= texelHi[2]; ++k )
		{
			for( uint32_t j = texelLo[1]; j <= texelHi[1]; ++j )
			{
				for( uint32_t i = texelLo[0]; i <= texelHi[0]; ++i )
				{
					auto index = TexelIndex( i, j, k );
					if( brick.stain )
					{
						( *brick.stain )[index] = 0;
					}
					if( brick.alive )
					{
						( *brick.alive )[index] = 0;
					}
				}
			}
		}
		if( brick.stain && std::all_of( brick.stain->begin(), brick.stain->end(), []( uint32_t t ) { return t == 0; } ) )
		{
			FreeStain( brick );
		}
		else if( brick.stain && !brick.stainDirty )
		{
			brick.stainDirty = true;
			m_dirtyStain.push_back( key );
		}
		if( brick.alive && std::all_of( brick.alive->begin(), brick.alive->end(), []( uint32_t t ) { return t == 0; } ) )
		{
			FreeAlive( brick );
		}
		else if( brick.alive && !brick.aliveDirty )
		{
			brick.aliveDirty = true;
			m_dirtyAlive.push_back( key );
		}
		UpdatePageEntry( key, brick );
		touched.push_back( key );
	}
	for( auto key : touched )
	{
		RemoveBrickIfEmpty( key );
	}
}

void Tr2Painter::Clear()
{
	PaintCallTimer timer( 0 );
	for( auto& [key, brick] : m_bricks )
	{
		// Only reached with bricks, i.e. after registering with the pool
		auto& pool = Tr2PainterPool::Get();
		if( brick.stain )
		{
			pool.FreeStainSlot( brick.stainSlot );
		}
		if( brick.alive )
		{
			pool.FreeAliveSlot( brick.aliveSlot );
		}
		auto top = TopIndex( key );
		if( m_topTable[top] != 0 )
		{
			auto page = m_topTable[top] - 1;
			pool.SetPageEntry( page, PageLocalIndex( key ), 0 );
			pool.ReleasePageRef( page );
		}
	}
	m_bricks.clear();
	if( !m_topTable.empty() )
	{
		std::fill( m_topTable.begin(), m_topTable.end(), 0u );
		m_topDirty = true;
	}
	m_liveBricks.clear();
	m_liveBricksSorted = true;
	m_dirtyStain.clear();
	m_dirtyAlive.clear();
	m_epochValid = false;
	m_stainBrickCount = 0;
	m_aliveBrickCount = 0;
	m_deferred.clear();
}

// --------------------------------------------------------------------------------------
// Visibility

void Tr2Painter::ReportVisibility( bool visible )
{
	// Owners report from parallel visibility updates; the pool reads these on the main thread in its next Update
	m_visibilityReported.store( true, std::memory_order_relaxed );
	if( visible )
	{
		m_reportedVisible.store( true, std::memory_order_relaxed );
	}
}

void Tr2Painter::ApplyVisibility()
{
	bool reported = m_visibilityReported.exchange( false, std::memory_order_relaxed );
	bool visible = m_reportedVisible.exchange( false, std::memory_order_relaxed );
	// Shown in any view counts; a painter no owner reports on is painted at once, as before owners reported
	m_visible = !reported || visible;
	if( m_visible )
	{
		PaintDeferred();
	}
}

bool Tr2Painter::IsVisible() const
{
	return m_visible;
}

uint32_t Tr2Painter::GetDeferredSegmentCount() const
{
	return uint32_t( m_deferred.size() );
}

float Tr2Painter::GetScreenFade( float pixelDiameter, float lowDetailThreshold, float mediumDetailThreshold )
{
	if( !( pixelDiameter > lowDetailThreshold ) )
	{
		return 0.0f;
	}
	// As EveSpaceObject2::UpdateShLighting fades its lighting in
	float fadeRange = ( mediumDetailThreshold - lowDetailThreshold ) * 0.25f;
	if( !( fadeRange > 0.0f ) )
	{
		return 1.0f;
	}
	return std::min( ( pixelDiameter - lowDetailThreshold ) / fadeRange, 1.0f );
}

// --------------------------------------------------------------------------------------
// Per-frame work

void Tr2Painter::UpdatePaint( double now )
{
	if( !m_layout.valid )
	{
		return;
	}
	auto& pool = Tr2PainterPool::Get();
	AcquireTable();

	if( !m_liveBricks.empty() )
	{
		TRINITY_STATS_ZONE( "Tr2Painter::UpdateAlive" );
		Tr2PainterStopwatch stopwatch;
		if( !m_liveBricksSorted )
		{
			// A brick whose alive state was evicted and painted again is listed twice
			std::sort( m_liveBricks.begin(), m_liveBricks.end() );
			m_liveBricks.erase( std::unique( m_liveBricks.begin(), m_liveBricks.end() ), m_liveBricks.end() );
			m_liveBricksSorted = true;
		}
		auto checking = uint32_t( m_liveBricks.size() );

		// Shaders turn alive state into colour, so a live brick needs no work until its latest death has passed
		std::vector<uint32_t> died;
		auto keep = m_liveBricks.begin();
		for( auto key : m_liveBricks )
		{
			auto it = m_bricks.find( key );
			if( it == m_bricks.end() || !it->second.alive )
			{
				continue;
			}
			if( pool.GetAliveSlotDeath( it->second.aliveSlot ) > now )
			{
				*keep++ = key;
				continue;
			}
			FreeAlive( it->second );
			UpdatePageEntry( key, it->second );
			died.push_back( key );
		}
		m_liveBricks.erase( keep, m_liveBricks.end() );
		for( auto key : died )
		{
			RemoveBrickIfEmpty( key );
		}
		pool.CountResolve( stopwatch.GetNanoseconds(), checking );
	}
	if( m_liveBricks.empty() )
	{
		m_epochValid = false;
	}

	for( auto key : m_dirtyStain )
	{
		auto it = m_bricks.find( key );
		if( it == m_bricks.end() || !it->second.stain || !it->second.stainDirty )
		{
			continue;
		}
		it->second.stainDirty = false;
		pool.UploadStainBrick( it->second.stainSlot, it->second.stain->data() );
	}
	m_dirtyStain.clear();

	for( auto key : m_dirtyAlive )
	{
		auto it = m_bricks.find( key );
		if( it == m_bricks.end() || !it->second.alive || !it->second.aliveDirty )
		{
			continue;
		}
		it->second.aliveDirty = false;
		pool.UploadAliveBrick( it->second.aliveSlot, it->second.alive->data() );
	}
	m_dirtyAlive.clear();

	if( m_topDirty )
	{
		UploadTable( now );
	}
	else if( m_tableUploaded && !m_liveBricks.empty() )
	{
		auto clock = ClockBits( now );
		pool.Upload( m_tableOffset + PAINTER_CLOCK_WORD, 1, &clock );
	}
}

uint32_t Tr2Painter::ClockBits( double now ) const
{
	// Ticks since the epoch; no shader reads the clock while nothing is alive
	return FloatBits( m_epochValid ? float( ( now - m_epoch ) * ALIVE_TICKS_PER_SECOND ) : 0.0f );
}

void Tr2Painter::AcquireTable()
{
	// Painters without paint don't need room; ones that didn't fit try again every frame
	if( m_tableOffset != NO_SLOT || !m_layout.valid || m_bricks.empty() )
	{
		return;
	}
	auto words = uint32_t( PAINTER_HEADER_WORDS + m_topTable.size() );
	m_tableOffset = Tr2PainterPool::Get().AllocateTable( words );
	if( m_tableOffset == NO_SLOT )
	{
		if( !m_tableFailed )
		{
			CCP_LOGERR( "Tr2Painter: the painter pool's table region has no room for a %u-word table; its paint won't show until there is. Raise tableWords with SetCapacities, or use a larger texelSize", words );
			m_tableFailed = true;
		}
		return;
	}
	m_tableWords = words;
	m_tableFailed = false;
	m_tableUploaded = false;
	m_topDirty = true;
}

void Tr2Painter::ReleaseTable()
{
	if( m_tableOffset == NO_SLOT )
	{
		return;
	}
	Tr2PainterPool::Get().FreeTable( m_tableOffset, m_tableWords );
	m_tableOffset = NO_SLOT;
	m_tableUploaded = false;
}

void Tr2Painter::UploadTable( double now )
{
	if( m_tableOffset == NO_SLOT )
	{
		return;
	}
	auto topWords = uint32_t( m_topTable.size() );
	// The header Painter.fxh reads: origin, 1 / texel size, top-level table dimensions, clock
	uint32_t header[PAINTER_HEADER_WORDS] = {
		FloatBits( float( m_layout.origin[0] ) ),
		FloatBits( float( m_layout.origin[1] ) ),
		FloatBits( float( m_layout.origin[2] ) ),
		FloatBits( float( 1.0 / m_layout.texel ) ),
		m_layout.top[0],
		m_layout.top[1],
		m_layout.top[2],
		ClockBits( now ),
	};
	static_assert( PAINTER_CLOCK_WORD == 7, "The clock is the header's last word" );
	auto& pool = Tr2PainterPool::Get();
	// Uploaded once the buffer exists. Header and top table are contiguous, so they go as one region.
	if( !pool.Upload( m_tableOffset, PAINTER_HEADER_WORDS, header ) ||
		!pool.Upload( m_tableOffset + PAINTER_HEADER_WORDS, topWords, m_topTable.data() ) )
	{
		return;
	}
	m_tableUploaded = true;
	m_topDirty = false;
}

void Tr2Painter::MarkAllDirty()
{
	m_topDirty = true;
	for( auto& [key, brick] : m_bricks )
	{
		if( brick.stain && !brick.stainDirty )
		{
			brick.stainDirty = true;
			m_dirtyStain.push_back( key );
		}
		if( brick.alive && !brick.aliveDirty )
		{
			brick.aliveDirty = true;
			m_dirtyAlive.push_back( key );
		}
	}
}

void Tr2Painter::OnBufferReleased()
{
	m_tableUploaded = false;
	m_topDirty = true;
}

void Tr2Painter::OnTablesReset()
{
	m_tableOffset = NO_SLOT;
	m_tableUploaded = false;
	m_tableFailed = false;
	m_topDirty = true;
}

void Tr2Painter::ShiftClock( double seconds )
{
	// Death times are stored relative to the epoch, so moving it moves them all
	m_epoch += seconds;
	// Queued segments keep the age they have
	for( auto& segment : m_deferred )
	{
		segment.birth += seconds;
	}
}

// --------------------------------------------------------------------------------------
// Consumers

uint32_t Tr2Painter::GetBufferIndex() const
{
	if( !m_tableUploaded || m_bricks.empty() )
	{
		return 0;
	}
	return m_tableOffset;
}

Vector4 Tr2Painter::GetStainTexel( uint32_t key, uint32_t texel ) const
{
	auto it = m_bricks.find( key );
	if( it == m_bricks.end() || !it->second.stain )
	{
		return Vector4( 0.0f, 0.0f, 0.0f, 0.0f );
	}
	return UnpackStain( ( *it->second.stain )[texel] );
}

Vector4 Tr2Painter::GetAliveTexel( uint32_t key, uint32_t texel, double now ) const
{
	auto it = m_bricks.find( key );
	if( it == m_bricks.end() || !it->second.alive )
	{
		return Vector4( 0.0f, 0.0f, 0.0f, 0.0f );
	}
	return EvaluateAliveTexel( ( *it->second.alive )[texel], now );
}

std::pair<Vector4, Vector4> Tr2Painter::Sample( const Vector3& position )
{
	// Queued segments are part of the paint
	PaintDeferred();
	Vector4 zero( 0.0f, 0.0f, 0.0f, 0.0f );
	if( !m_layout.valid )
	{
		return { zero, zero };
	}
	// The same steps as PainterSampleVolume: brick, top table, page entry, trilinear sample within the brick
	uint32_t b[3];
	double local[3];
	for( int c = 0; c < 3; ++c )
	{
		double texels = ( double( ( &position.x )[c] ) - m_layout.origin[c] ) / m_layout.texel;
		double brick = std::floor( texels / BRICK_SPAN );
		if( brick < 0.0 || brick >= double( m_layout.bricks[c] ) )
		{
			return { zero, zero };
		}
		b[c] = uint32_t( brick );
		local[c] = texels - BRICK_SPAN * brick;
	}
	auto key = BrickKey( b[0], b[1], b[2] );
	auto top = m_topTable[TopIndex( key )];
	if( top == 0 )
	{
		return { zero, zero };
	}
	auto entry = Tr2PainterPool::Get().GetPageEntry( top - 1, PageLocalIndex( key ) );
	bool hasStain = ( entry & 0xffff ) != 0;
	bool hasAlive = ( entry >> 16 ) != 0;

	uint32_t base[3];
	float fraction[3];
	for( int c = 0; c < 3; ++c )
	{
		base[c] = std::min( uint32_t( local[c] ), BRICK_SPAN - 1 );
		fraction[c] = float( local[c] - base[c] );
	}
	double now = Tr2PainterPool::Get().GetPaintTime();
	Vector4 alive = zero;
	Vector4 stain = zero;
	for( uint32_t corner = 0; corner < 8; ++corner )
	{
		uint32_t dx = corner & 1;
		uint32_t dy = ( corner >> 1 ) & 1;
		uint32_t dz = ( corner >> 2 ) & 1;
		float weight = ( dx ? fraction[0] : 1.0f - fraction[0] ) * ( dy ? fraction[1] : 1.0f - fraction[1] ) * ( dz ? fraction[2] : 1.0f - fraction[2] );
		auto texel = TexelIndex( base[0] + dx, base[1] + dy, base[2] + dz );
		if( hasStain )
		{
			stain = Add( stain, GetStainTexel( key, texel ), weight );
		}
		if( hasAlive )
		{
			alive = Add( alive, GetAliveTexel( key, texel, now ), weight );
		}
	}
	return { alive, stain };
}

uint32_t Tr2Painter::GetBrickCount() const
{
	return uint32_t( m_bricks.size() );
}

uint32_t Tr2Painter::GetStainBrickCount() const
{
	return m_stainBrickCount;
}

uint32_t Tr2Painter::GetAliveBrickCount() const
{
	return m_aliveBrickCount;
}
