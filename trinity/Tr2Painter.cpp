// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2Painter.h"
#include "Resources/Tr2GeometryProvider.h"
#include "Tr2BackgroundWorker.h"
#include "Tr2DebugRenderer.h"
#include "Tr2Renderer.h"

#include <bitset>

using namespace Tr2PainterLayout;

namespace
{
// Most top-level table entries a painter may have (8 MB of CPU table)
constexpr uint64_t MAX_TOP_ENTRIES = uint64_t( 1 ) << 21;

// Spatial maths is in float, as the inputs are and as shaders sample. Absolute times (sim seconds, far too large for
// float) stay double; per texel, times are float ticks since the painter's epoch, which float holds to the tick.

bool IsFinite( const Vector3& a )
{
	return std::isfinite( a.x ) && std::isfinite( a.y ) && std::isfinite( a.z );
}

float Saturate( float v )
{
	return std::min( std::max( v, 0.0f ), 1.0f );
}

uint32_t TexelIndex( uint32_t i, uint32_t j, uint32_t k )
{
	return i + BRICK_TEXELS * ( j + BRICK_TEXELS * k );
}

uint32_t ToUnorm8( float v )
{
	return uint32_t( Saturate( v ) * 255.0f + 0.5f );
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

uint32_t CoarseIndex( uint32_t i, uint32_t j, uint32_t k )
{
	return i + COARSE_CORNERS * ( j + COARSE_CORNERS * k );
}

/**
 * @brief Weight of one of a cell's 8 corners (bit 0: x, bit 1: y, bit 2: z) at a position in it, for trilinear
 * filtering.
 */
float CornerWeight( uint32_t corner, const float fraction[3] )
{
	float weight = 1.0f;
	for( uint32_t c = 0; c < 3; ++c )
	{
		weight *= ( ( corner >> c ) & 1 ) ? fraction[c] : 1.0f - fraction[c];
	}
	return weight;
}

/**
 * @brief A segment, measured against in object units relative to its start, where float is most precise. Paint
 * depends only on the distance to it, so a hit paints the same whatever direction it came from: a surface the segment
 * lies on gets the footprint a head-on hit would leave.
 */
struct Segment
{
	// End minus start
	Vector3 direction;
	float length2;

	explicit Segment( const Vector3& startToEnd ) :
		direction( startToEnd ),
		length2( Dot( startToEnd, startToEnd ) )
	{
	}

	/**
	 * @brief Squared distance from a point, relative to the segment's start, to the segment.
	 */
	float Distance2( const Vector3& v ) const
	{
		float t = length2 > 1e-18f ? Saturate( Dot( v, direction ) / length2 ) : 0.0f;
		Vector3 offset = v - direction * t;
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
	// The worker may still hold the build; it drops it once it sees it cancelled
	CancelSurfaceBuild();
	if( m_surfaceGeometry )
	{
		m_surfaceGeometry->RemoveNotifyTarget( this );
	}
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
	else if( IsMatch( value, m_surfaceMargin ) || IsMatch( value, m_shellOnly ) )
	{
		// Rebuilt from the next paint, which frees the bricks the new list leaves off
		MarkSurfaceStale();
	}
	else if( IsMatch( value, m_coarseStain ) )
	{
		if( m_coarseStain )
		{
			CoarsenStain();
		}
		else
		{
			ReleaseCoarseBlocks();
		}
	}
	return true;
}

void Tr2Painter::RebuildLayout()
{
	// The brick grid changes, so existing paint can't be kept, and the table changes size
	Clear();
	ReleaseTable();
	ForgetSurface();
	m_layout = Layout();
	m_topTable.clear();
	m_tableFailed = false;

	if( !( m_metresPerUnit > 0.0f ) || !( m_texelSize > 0.0f ) )
	{
		return;
	}
	float texel = m_texelSize / m_metresPerUnit;
	float span = texel * BRICK_SPAN;
	uint64_t topEntries = 1;
	for( int c = 0; c < 3; ++c )
	{
		float extent = m_boundsMax[c] - m_boundsMin[c];
		if( !( extent > 0.0f ) || !std::isfinite( extent ) )
		{
			return;
		}
		// Enough bricks that a point at boundsMax still has one
		float bricks = std::floor( extent / span ) + 1.0f;
		float top = std::ceil( bricks / PAGE_BRICKS );
		if( top > float( MAX_TOP_ENTRIES ) )
		{
			CCP_LOGERR( "Tr2Painter: bounds are too large for a texel size of %g m; use a larger texelSize", m_texelSize );
			return;
		}
		m_layout.top[c] = uint32_t( top );
		m_layout.bricks[c] = m_layout.top[c] * PAGE_BRICKS;
		m_layout.origin[c] = m_boundsMin[c];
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
	return TopIndex( bx, by, bz );
}

uint32_t Tr2Painter::TopIndex( uint32_t bx, uint32_t by, uint32_t bz ) const
{
	return m_layout.TopIndex( bx, by, bz );
}

uint32_t Tr2Painter::TopPage( uint32_t top ) const
{
	auto page = m_topTable[top] & TOP_PAGE_MASK;
	return page != 0 ? page - 1 : NO_SLOT;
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
	// A coarse block keeps its page, so an entry without a page has no coarse block either
	uint32_t page = TopPage( top );
	if( page == NO_SLOT )
	{
		page = pool.AllocatePage();
		if( page == NO_SLOT )
		{
			return false;
		}
		m_topTable[top] = page + 1;
		m_topDirty = true;
	}
	pool.AddPageRef( page );
	m_bricks.emplace( key, Brick() );
	return true;
}

void Tr2Painter::UpdatePageEntry( uint32_t key, const Brick& brick )
{
	auto page = TopPage( TopIndex( key ) );
	if( page == NO_SLOT )
	{
		return;
	}
	uint32_t stain = brick.stainSlot != NO_SLOT ? brick.stainSlot + 1 : 0;
	uint32_t alive = brick.aliveSlot != NO_SLOT ? brick.aliveSlot + 1 : 0;
	Tr2PainterPool::Get().SetPageEntry( page, PageLocalIndex( key ), stain | ( alive << 16 ) );
}

void Tr2Painter::ReleaseBrick( uint32_t key )
{
	auto& pool = Tr2PainterPool::Get();
	auto top = TopIndex( key );
	auto page = TopPage( top );
	if( page != NO_SLOT )
	{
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
	if( auto coarse = FindCoarseBlock( TopIndex( brickKey ) ) )
	{
		// The corners are all that's left of its stain: shaders fall back to them, and painting it again starts there
		auto local = PageLocalIndex( brickKey );
		coarse->evicted[local >> 6] |= uint64_t( 1 ) << ( local & 63 );
	}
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

uint32_t Tr2Painter::ToState( float deathTicks, uint32_t brush ) const
{
	// Round up so a texel that is alive now still is after quantizing
	float ticks = std::ceil( deathTicks );
	uint32_t clamped = ticks < 1.0f ? 1u : ( ticks >= float( ALIVE_MAX_TICKS ) ? ALIVE_MAX_TICKS : uint32_t( ticks ) );
	return ( clamped << 8 ) | ( brush & 0xff );
}

float Tr2Painter::ToTicks( double time ) const
{
	return float( ( time - m_epoch ) * ALIVE_TICKS_PER_SECOND );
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

Vector4 Tr2Painter::EvaluateAliveTexel( uint32_t state, float nowTicks ) const
{
	if( state == 0 )
	{
		return Vector4( 0.0f, 0.0f, 0.0f, 0.0f );
	}
	float remainingTicks = float( state >> 8 ) - nowTicks;
	if( remainingTicks <= 0.0f )
	{
		return Vector4( 0.0f, 0.0f, 0.0f, 0.0f );
	}
	// The pool keeps a brush's entry while any paint painted with it can glow
	const Tr2PainterBrush* brush = Tr2PainterPool::Get().GetBrush( state & 0xff );
	if( !brush || !( brush->m_aliveTime > 0.0f ) )
	{
		return Vector4( 0.0f, 0.0f, 0.0f, 0.0f );
	}
	return brush->EvaluateAliveColor( 1.0f - remainingTicks / ( brush->m_aliveTime * float( ALIVE_TICKS_PER_SECOND ) ) );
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
	if( !IsFinite( p0 ) || !IsFinite( p1 ) || !std::isfinite( age ) )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "Segment points and age must be finite" );
	}

	RegisterWithPool();
	auto& pool = Tr2PainterPool::Get();
	// A slightly negative age can come from clock skew between whoever measured it and this client
	double birth = pool.GetPaintTime() - std::max( age, 0.0 );
	// The surface's list decides where paint goes: while it is built, or the geometry loads, segments wait for it
	bool surfacePending = UpdateSurfaceBuild( false );
	if( !m_visible || surfacePending )
	{
		// No owner shows the paint, or the list isn't ready: paint it once both are, with the age it has by then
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
	auto& pool = Tr2PainterPool::Get();
	double now = pool.GetPaintTime();

	// A texel dies at birth + aliveTime * weight, so nothing outlives the centre
	bool paintAlive = brush->PaintsAlive() && birth + double( brush->m_aliveTime ) > now;
	bool paintStain = brush->PaintsStain();
	if( !paintAlive && !paintStain )
	{
		return;
	}

	float unitsPerMetre = 1.0f / m_metresPerUnit;
	float texel = m_layout.texel;
	float span = texel * BRICK_SPAN;
	float aliveRadius = brush->m_aliveRadius * unitsPerMetre;
	float stainRadius = brush->m_stainRadius * unitsPerMetre;
	float aliveFalloff = std::max( brush->m_aliveFalloff, 0.0f );
	double aliveTime = brush->m_aliveTime;
	float stainValue[4] = { brush->m_stainValue.x, brush->m_stainValue.y, brush->m_stainValue.z, brush->m_stainValue.w };
	int32_t addMask = brush->m_stainAddMask;

	// Positions from here on are relative to the segment's start
	Segment segment( p1 - p0 );
	Vector3 origin = m_layout.origin - p0;
	// Every painted point lies within this distance of the segment
	float reach = std::max( paintAlive ? aliveRadius : 0.0f, paintStain ? stainRadius : 0.0f );
	float reach2 = reach * reach;

	float lo[3];
	float hi[3];
	int64_t brickLo[3];
	int64_t brickHi[3];
	for( int c = 0; c < 3; ++c )
	{
		lo[c] = std::min( 0.0f, segment.direction[c] ) - reach;
		hi[c] = std::max( 0.0f, segment.direction[c] ) + reach;
		// Brick b holds texels from 7b to 7b + 7 (faces included)
		brickLo[c] = std::max<int64_t>( int64_t( std::ceil( ( lo[c] - origin[c] ) / span - 1.0f ) ), 0 );
		brickHi[c] = std::min<int64_t>( int64_t( std::floor( ( hi[c] - origin[c] ) / span ) ), int64_t( m_layout.bricks[c] ) - 1 );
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
	// Per texel, times are ticks since the epoch (meaningful only while painting alive)
	float birthTicks = ToTicks( birth );
	float nowTicks = ToTicks( now );
	float aliveTicks = float( aliveTime * ALIVE_TICKS_PER_SECOND );

	float brickHalfDiagonal = span * std::sqrt( 3.0f ) * 0.5f;
	StainTexels stainPainted;
	AliveTexels alivePainted;

	for( int64_t bz = brickLo[2]; bz <= brickHi[2]; ++bz )
	{
		for( int64_t by = brickLo[1]; by <= brickHi[1]; ++by )
		{
			for( int64_t bx = brickLo[0]; bx <= brickHi[0]; ++bx )
			{
				Vector3 brickOrigin = origin + Vector3( float( bx ), float( by ), float( bz ) ) * span;
				Vector3 brickCentre = brickOrigin + Vector3( 0.5f, 0.5f, 0.5f ) * span;
				if( std::sqrt( segment.Distance2( brickCentre ) ) > reach + brickHalfDiagonal )
				{
					continue;
				}
				// Shaders only sample on the surface, and only the brick a sample lies in
				if( !IsSurfaceBrick( uint32_t( bx ), uint32_t( by ), uint32_t( bz ) ) )
				{
					continue;
				}

				// Texels of this brick inside the footprint's box
				uint32_t texelLo[3];
				uint32_t texelHi[3];
				bool empty = false;
				for( int c = 0; c < 3; ++c )
				{
					float first = std::ceil( ( lo[c] - brickOrigin[c] ) / texel );
					float last = std::floor( ( hi[c] - brickOrigin[c] ) / texel );
					first = std::max( first, 0.0f );
					last = std::min( last, float( BRICK_SPAN ) );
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
				// The brick's latest alive state; ticks are its high bits
				uint32_t maxState = 0;
				stainPainted.fill( 0 );
				alivePainted.fill( 0 );

				for( uint32_t k = texelLo[2]; k <= texelHi[2]; ++k )
				{
					for( uint32_t j = texelLo[1]; j <= texelHi[1]; ++j )
					{
						for( uint32_t i = texelLo[0]; i <= texelHi[0]; ++i )
						{
							Vector3 position = brickOrigin + Vector3( float( i ), float( j ), float( k ) ) * texel;
							float distance2 = segment.Distance2( position );
							if( distance2 >= reach2 )
							{
								continue;
							}
							float distance = std::sqrt( distance2 );
							uint32_t index = TexelIndex( i, j, k );
							if( paintStain && distance < stainRadius )
							{
								float proximity = 1.0f - distance / stainRadius;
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
								float weight = std::pow( 1.0f - distance / aliveRadius, aliveFalloff );
								float deathTicks = birthTicks + aliveTicks * Saturate( weight );
								if( weight > 0.0f && deathTicks > nowTicks )
								{
									uint32_t state = ToState( deathTicks, brushEntry );
									alivePainted[index] = state;
									maxState = std::max( maxState, state );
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
							// A brick painted again after its stain was evicted starts from the coarse stain
							FillFromCoarse( key, *brick.stain );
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
						WriteCoarseCorners( key, brick );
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
						// As stored: rounded up to whole ticks
						pool.RaiseAliveSlotDeath( brick.aliveSlot, ToSeconds( maxState ) );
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
	// Queued segments were painted before the clear; painted first, so their time isn't counted twice. They go by the
	// surface list being built, if any.
	UpdateSurfaceBuild( true );
	PaintDeferred();
	PaintCallTimer timer( 0 );
	if( !m_layout.valid )
	{
		return;
	}
	float texel = m_layout.texel;
	float span = texel * BRICK_SPAN;
	float lo[3];
	float hi[3];
	for( int c = 0; c < 3; ++c )
	{
		lo[c] = std::min( boxMin[c], boxMax[c] );
		hi[c] = std::max( boxMin[c], boxMax[c] );
	}
	// Texels on the box's faces are cleared too, whatever float rounding does (in texels, or bricks for corners)
	float tolerance = 1e-3f;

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
			float brickOrigin = m_layout.origin[c] + span * float( b[c] );
			float first = std::max( std::ceil( ( lo[c] - brickOrigin ) / texel - tolerance ), 0.0f );
			float last = std::min( std::floor( ( hi[c] - brickOrigin ) / texel + tolerance ), float( BRICK_SPAN ) );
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

	// Coarse corners in the box go too, also where their bricks' stain was evicted
	std::vector<uint32_t> emptied;
	for( auto& [top, coarse] : m_coarse )
	{
		uint32_t t[3] = { top % m_layout.top[0], ( top / m_layout.top[0] ) % m_layout.top[1], top / ( m_layout.top[0] * m_layout.top[1] ) };
		uint32_t cornerLo[3];
		uint32_t cornerHi[3];
		bool empty = false;
		for( int c = 0; c < 3; ++c )
		{
			// Corner i of the block is texel 7 (8 t + i)
			float first = std::ceil( ( lo[c] - m_layout.origin[c] ) / span - float( PAGE_BRICKS * t[c] ) - tolerance );
			float last = std::floor( ( hi[c] - m_layout.origin[c] ) / span - float( PAGE_BRICKS * t[c] ) + tolerance );
			first = std::max( first, 0.0f );
			last = std::min( last, float( COARSE_CORNERS - 1 ) );
			if( first > last )
			{
				empty = true;
				break;
			}
			cornerLo[c] = uint32_t( first );
			cornerHi[c] = uint32_t( last );
		}
		if( empty )
		{
			continue;
		}
		for( uint32_t k = cornerLo[2]; k <= cornerHi[2]; ++k )
		{
			for( uint32_t j = cornerLo[1]; j <= cornerHi[1]; ++j )
			{
				for( uint32_t i = cornerLo[0]; i <= cornerHi[0]; ++i )
				{
					auto& corner = coarse.corners[CoarseIndex( i, j, k )];
					if( corner != 0 )
					{
						corner = 0;
						coarse.dirty = true;
					}
				}
			}
		}
		if( std::all_of( coarse.corners.begin(), coarse.corners.end(), []( uint32_t corner ) { return corner == 0; } ) )
		{
			emptied.push_back( top );
		}
	}
	for( auto top : emptied )
	{
		ReleaseCoarseBlock( top );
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
		auto page = TopPage( TopIndex( key ) );
		if( page != NO_SLOT )
		{
			pool.SetPageEntry( page, PageLocalIndex( key ), 0 );
			pool.ReleasePageRef( page );
		}
	}
	m_bricks.clear();
	ReleaseCoarseBlocks();
	m_coarseFailed = false;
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
	// Takes a finished surface list, or starts one queued segments wait for (the geometry may have loaded since)
	if( m_surfaceBuild || ( m_surfaceStale && !m_deferred.empty() ) )
	{
		UpdateSurfaceBuild( false );
	}
	if( m_visible && !IsSurfacePending() )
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

	for( auto& [top, coarse] : m_coarse )
	{
		if( coarse.dirty )
		{
			coarse.dirty = false;
			pool.UploadCoarseBlock( coarse.block, coarse.corners.data() );
		}
	}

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
	return FloatBits( m_epochValid ? ToTicks( now ) : 0.0f );
}

void Tr2Painter::AcquireTable()
{
	// Painters without paint don't need room; ones that didn't fit try again every frame
	if( m_tableOffset != NO_SLOT || !m_layout.valid || ( m_bricks.empty() && m_coarse.empty() ) )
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
		FloatBits( m_layout.origin.x ),
		FloatBits( m_layout.origin.y ),
		FloatBits( m_layout.origin.z ),
		FloatBits( 1.0f / m_layout.texel ),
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
	for( auto& [top, coarse] : m_coarse )
	{
		coarse.dirty = true;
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
// Surface

void Tr2Painter::SetSurface( Tr2GeometryProvider* geometry, uint32_t meshIndex )
{
	if( geometry == m_surfaceGeometry && meshIndex == m_surfaceMeshIndex && m_surfaceTriangles.empty() )
	{
		return;
	}
	if( m_surfaceGeometry )
	{
		m_surfaceGeometry->RemoveNotifyTarget( this );
	}
	m_surfaceGeometry = geometry;
	m_surfaceMeshIndex = meshIndex;
	m_surfaceTriangles.clear();
	// The old list says nothing about the new surface: paint goes anywhere until the new one is built
	ForgetSurface();
	if( m_surfaceGeometry )
	{
		// Calls RebuildCachedData at once when the geometry is already loaded
		m_surfaceGeometry->AddNotifyTarget( this );
	}
}

BlueStdResult Tr2Painter::SetSurfaceTriangles( std::vector<Vector3> corners )
{
	// By value: Blue takes a trailing reference parameter of a BlueStdResult method for an output
	if( corners.size() % 3 != 0 )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "corners must hold three points per triangle" );
	}
	SetSurface( nullptr, 0 );
	m_surfaceTriangles = std::move( corners );
	ForgetSurface();
	return BlueStdResult();
}

bool Tr2Painter::HasSurface() const
{
	return m_surfaceGeometry || !m_surfaceTriangles.empty();
}

Tr2GeometryProvider* Tr2Painter::GetSurface() const
{
	return m_surfaceGeometry;
}

uint32_t Tr2Painter::GetSurfaceMeshIndex() const
{
	return m_surfaceMeshIndex;
}

uint32_t Tr2Painter::GetSurfaceBrickCount() const
{
	return m_surfaceKnown ? m_surfaceBrickCount : 0;
}

uint32_t Tr2Painter::GetBuriedBrickCount() const
{
	return m_surfaceKnown ? m_buriedBrickCount : 0;
}

bool Tr2Painter::IsSurfacePending() const
{
	// Stale with no readable triangles paints by the list there is, as before there was a background build
	return m_surfaceBuild != nullptr || ( m_surfaceStale && !m_surfaceUnreadable );
}

void Tr2Painter::ReleaseCachedData( BlueAsyncRes* )
{
	// The list stays valid while the geometry is unloaded; a reload or rebuild calls RebuildCachedData
}

void Tr2Painter::RebuildCachedData( BlueAsyncRes* resource )
{
	if( resource == m_surfaceGeometry )
	{
		MarkSurfaceStale();
	}
}

void Tr2Painter::ForgetSurface()
{
	CancelSurfaceBuild();
	m_surfaceBricks.clear();
	m_surfaceBrickCount = 0;
	m_buriedBrickCount = 0;
	m_surfaceKnown = false;
	m_surfaceStale = HasSurface();
	m_surfaceUnreadable = false;
}

void Tr2Painter::MarkSurfaceStale()
{
	CancelSurfaceBuild();
	m_surfaceStale = HasSurface();
	m_surfaceUnreadable = false;
}

void Tr2Painter::CancelSurfaceBuild()
{
	if( m_surfaceBuild )
	{
		m_surfaceBuild->cancelled.store( true, std::memory_order_relaxed );
		m_surfaceBuild.reset();
	}
}

void Tr2Painter::StartSurfaceBuild()
{
	if( m_surfaceBuild || !m_surfaceStale || !m_layout.valid || !HasSurface() )
	{
		return;
	}
	// Until the geometry is loaded, the last list (or none) stays, and paint waits
	if( m_surfaceGeometry && ( !m_surfaceGeometry->IsGood() || m_surfaceMeshIndex >= m_surfaceGeometry->GetMeshCount() ) )
	{
		return;
	}
	TRINITY_STATS_ZONE( "Tr2Painter::StartSurfaceBuild" );
	auto build = std::make_shared<SurfaceBuild>();
	build->layout = m_layout;
	build->metresPerUnit = m_metresPerUnit;
	build->margin = m_surfaceMargin;
	build->shellOnly = m_shellOnly;
	if( m_surfaceGeometry )
	{
		// Reading geometry maps its buffers, so it happens here on the main thread; the list is built from the copy
		m_surfaceGeometry->ProcessMeshTriangles(
			int( m_surfaceMeshIndex ),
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
		build->triangles = m_surfaceTriangles;
	}
	if( build->triangles.empty() )
	{
		// Nothing to go by (its buffers can't be read yet): paint goes anywhere, and the next paint tries again
		m_surfaceBricks.clear();
		m_surfaceBrickCount = 0;
		m_buriedBrickCount = 0;
		m_surfaceKnown = false;
		m_surfaceUnreadable = true;
		return;
	}
	m_surfaceStale = false;
	m_surfaceUnreadable = false;
	m_surfaceBuild = build;
	if( !m_synchronousSurface )
	{
		auto context = new std::shared_ptr<SurfaceBuild>( build );
		if( Tr2BackgroundWorker::Instance().Add( &RunSurfaceBuild, context, IBlueCallbackMan::BCBF_NONE, nullptr ) )
		{
			return;
		}
		delete context;
	}
	build->Claim();
	BuildSurfaceList( *build );
	build->Finish();
	ApplySurfaceBuild();
}

bool Tr2Painter::UpdateSurfaceBuild( bool wait )
{
	StartSurfaceBuild();
	if( m_surfaceBuild && wait )
	{
		auto build = m_surfaceBuild;
		// Run here if the worker hasn't started it, so waiting doesn't queue behind the worker's other jobs
		if( build->Claim() )
		{
			BuildSurfaceList( *build );
			build->Finish();
		}
		else
		{
			TRINITY_STATS_ZONE( "Tr2Painter::WaitForSurfaceBuild" );
			build->Wait();
		}
	}
	if( m_surfaceBuild && m_surfaceBuild->IsDone() )
	{
		ApplySurfaceBuild();
	}
	return IsSurfacePending();
}

void Tr2Painter::ApplySurfaceBuild()
{
	TRINITY_STATS_ZONE( "Tr2Painter::ApplySurfaceBuild" );
	auto build = std::move( m_surfaceBuild );
	m_surfaceBricks = std::move( build->bricks );
	m_surfaceBrickCount = build->brickCount;
	m_buriedBrickCount = build->buriedCount;
	m_surfaceKnown = true;

	// Bricks the surface no longer passes through are never sampled
	std::vector<uint32_t> offSurface;
	for( const auto& [key, brick] : m_bricks )
	{
		uint32_t bx, by, bz;
		BrickCoord( key, bx, by, bz );
		if( !IsSurfaceBrick( bx, by, bz ) )
		{
			offSurface.push_back( key );
		}
	}
	for( auto key : offSurface )
	{
		auto& brick = m_bricks[key];
		FreeStain( brick );
		FreeAlive( brick );
		ReleaseBrick( key );
	}
}

// --------------------------------------------------------------------------------------
// Building the surface list (any thread)

bool Tr2Painter::SurfaceBuild::Claim()
{
	bool expected = false;
	return m_claimed.compare_exchange_strong( expected, true );
}

void Tr2Painter::SurfaceBuild::Finish()
{
	{
		std::lock_guard<std::mutex> lock( m_mutex );
		m_done.store( true );
	}
	m_finished.notify_all();
}

void Tr2Painter::SurfaceBuild::Wait()
{
	std::unique_lock<std::mutex> lock( m_mutex );
	m_finished.wait( lock, [this] { return m_done.load(); } );
}

bool Tr2Painter::SurfaceBuild::IsDone() const
{
	return m_done.load();
}

void Tr2Painter::RunSurfaceBuild( void* context )
{
	// Holds the build while the worker runs it, whatever the painter does meanwhile
	std::unique_ptr<std::shared_ptr<SurfaceBuild>> holder( static_cast<std::shared_ptr<SurfaceBuild>*>( context ) );
	auto& build = **holder;
	if( build.Claim() )
	{
		BuildSurfaceList( build );
		build.Finish();
	}
}

void Tr2Painter::BuildSurfaceList( SurfaceBuild& build )
{
	TRINITY_STATS_ZONE( "Tr2Painter::BuildSurfaceList" );
	// The bricks the triangles themselves pass through wall the outside in. Without a margin they are the list itself.
	std::unordered_map<uint32_t, PageBits> walls;
	bool separateWalls = build.shellOnly && build.margin > 0.0f;
	for( size_t i = 0; i + 2 < build.triangles.size(); i += 3 )
	{
		if( i % ( 3 * 4096 ) == 0 && build.cancelled.load( std::memory_order_relaxed ) )
		{
			return;
		}
		MarkSurfaceTriangle( build, build.triangles[i], build.triangles[i + 1], build.triangles[i + 2], separateWalls ? &walls : nullptr );
	}
	if( build.shellOnly && !build.cancelled.load( std::memory_order_relaxed ) )
	{
		DropBuriedBricks( build, separateWalls ? walls : build.bricks );
	}
}

void Tr2Painter::MarkSurfaceTriangle( SurfaceBuild& build, const Vector3& a, const Vector3& b, const Vector3& c,
									  std::unordered_map<uint32_t, PageBits>* walls )
{
	const Layout& layout = build.layout;
	// In bricks from the origin: brick n covers [n, n + 1], faces included, so a point on a face marks both bricks
	float inverseSpan = 1.0f / ( layout.texel * BRICK_SPAN );
	const Vector3& origin = layout.origin;
	Vector3 v[3] = { ( a - origin ) * inverseSpan, ( b - origin ) * inverseSpan, ( c - origin ) * inverseSpan };
	if( !IsFinite( v[0] ) || !IsFinite( v[1] ) || !IsFinite( v[2] ) )
	{
		return;
	}
	// Plus a thousandth of a brick, so float rounding can't drop a brick a triangle touches
	constexpr float pad = 1e-3f;
	float margin = std::max( build.margin, 0.0f ) / build.metresPerUnit * inverseSpan + pad;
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
		hi[axis] = std::min<int64_t>( int64_t( std::floor( high + margin ) ), int64_t( layout.bricks[axis] ) - 1 );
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
				auto local = x % PAGE_BRICKS + PAGE_BRICKS * ( y % PAGE_BRICKS + PAGE_BRICKS * ( z % PAGE_BRICKS ) );
				auto top = layout.TopIndex( x, y, z );
				auto& bits = build.bricks[top];
				uint64_t bit = uint64_t( 1 ) << ( local & 63 );
				if( !( bits[local >> 6] & bit ) )
				{
					bits[local >> 6] |= bit;
					++build.brickCount;
				}
				if( wall )
				{
					( *walls )[top][local >> 6] |= bit;
				}
			}
		}
	}
}

void Tr2Painter::DropBuriedBricks( SurfaceBuild& build, const std::unordered_map<uint32_t, PageBits>& walls )
{
	TRINITY_STATS_ZONE( "Tr2Painter::DropBuriedBricks" );
	// Flood the bricks that aren't walls from beyond the box, page by page. Within a page, bits are bricks x fastest:
	// word z holds layer z, bit x + 8 y, so moving along x shifts by 1, along y by 8, and along z goes to the next word.
	static_assert( PAGE_BRICKS == 8 && std::tuple_size_v<PageBits> == PAGE_BRICKS, "the flood's bit maths takes 8 bricks a page side" );
	constexpr uint64_t columnX0 = 0x0101010101010101ull;
	constexpr uint64_t columnX7 = columnX0 << 7;
	constexpr uint64_t rowY0 = 0xffull;
	constexpr uint64_t rowY7 = rowY0 << 56;
	constexpr uint64_t allBits = ~uint64_t( 0 );

	const Layout& layout = build.layout;
	const int64_t top[3] = { layout.top[0], layout.top[1], layout.top[2] };
	const size_t pageCount = size_t( top[0] * top[1] * top[2] );

	// Pages with walls keep a bit per brick; open pages (no walls) are reached as a whole
	struct WallPage
	{
		PageBits walls;
		PageBits outside;
		bool queued;
	};
	std::vector<uint32_t> wallPageOf( pageCount, NO_SLOT );
	std::vector<WallPage> wallPages;
	wallPages.reserve( walls.size() );
	for( const auto& [page, bits] : walls )
	{
		wallPageOf[page] = uint32_t( wallPages.size() );
		wallPages.push_back( { bits, {}, false } );
	}
	std::vector<uint8_t> openOutside( pageCount, 0 );
	std::vector<uint32_t> queue;

	// Adds bricks reached from a neighbour to a page, and queues the page when that reached new ones
	auto reach = [&]( uint32_t page, const PageBits& from ) {
		auto wallPage = wallPageOf[page];
		if( wallPage == NO_SLOT )
		{
			if( !openOutside[page] && std::any_of( from.begin(), from.end(), []( uint64_t w ) { return w != 0; } ) )
			{
				openOutside[page] = 1;
				queue.push_back( page );
			}
			return;
		}
		auto& p = wallPages[wallPage];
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
			queue.push_back( page );
		}
	};
	auto pageIndex = [&]( int64_t tx, int64_t ty, int64_t tz ) {
		return uint32_t( tx + top[0] * ( ty + top[1] * tz ) );
	};

	// Beyond the box is outside: seed the box's faces
	for( int64_t tz = 0; tz < top[2]; ++tz )
	{
		for( int64_t ty = 0; ty < top[1]; ++ty )
		{
			for( int64_t tx = 0; tx < top[0]; ++tx )
			{
				if( tx != 0 && tx != top[0] - 1 && ty != 0 && ty != top[1] - 1 && tz != 0 && tz != top[2] - 1 )
				{
					continue;
				}
				PageBits seed{};
				for( uint32_t z = 0; z < PAGE_BRICKS; ++z )
				{
					seed[z] |= ( tx == 0 ? columnX0 : 0 ) | ( tx == top[0] - 1 ? columnX7 : 0 );
					seed[z] |= ( ty == 0 ? rowY0 : 0 ) | ( ty == top[1] - 1 ? rowY7 : 0 );
				}
				seed[0] |= tz == 0 ? allBits : 0;
				seed[PAGE_BRICKS - 1] |= tz == top[2] - 1 ? allBits : 0;
				reach( pageIndex( tx, ty, tz ), seed );
			}
		}
	}

	uint32_t processed = 0;
	while( !queue.empty() )
	{
		if( ++processed % 4096 == 0 && build.cancelled.load( std::memory_order_relaxed ) )
		{
			return;
		}
		uint32_t page = queue.back();
		queue.pop_back();
		PageBits outside;
		auto wallPage = wallPageOf[page];
		if( wallPage == NO_SLOT )
		{
			outside.fill( allBits );
		}
		else
		{
			// Spread through the page's open bricks until nothing changes
			auto& p = wallPages[wallPage];
			p.queued = false;
			for( ;; )
			{
				PageBits next;
				for( uint32_t z = 0; z < PAGE_BRICKS; ++z )
				{
					uint64_t w = p.outside[z];
					uint64_t spread = w | ( ( w << 1 ) & ~columnX0 ) | ( ( w >> 1 ) & ~columnX7 ) | ( w << 8 ) | ( w >> 8 );
					spread |= z > 0 ? p.outside[z - 1] : 0;
					spread |= z + 1 < PAGE_BRICKS ? p.outside[z + 1] : 0;
					next[z] = spread & ~p.walls[z];
				}
				if( next == p.outside )
				{
					break;
				}
				p.outside = next;
			}
			outside = p.outside;
		}
		// Hand the bricks on the page's faces to the neighbours, as the bricks on their facing sides
		int64_t tx = page % top[0];
		int64_t ty = ( page / top[0] ) % top[1];
		int64_t tz = page / ( top[0] * top[1] );
		PageBits face;
		if( tx + 1 < top[0] )
		{
			for( uint32_t z = 0; z < PAGE_BRICKS; ++z )
			{
				face[z] = ( outside[z] & columnX7 ) >> 7;
			}
			reach( pageIndex( tx + 1, ty, tz ), face );
		}
		if( tx > 0 )
		{
			for( uint32_t z = 0; z < PAGE_BRICKS; ++z )
			{
				face[z] = ( outside[z] & columnX0 ) << 7;
			}
			reach( pageIndex( tx - 1, ty, tz ), face );
		}
		if( ty + 1 < top[1] )
		{
			for( uint32_t z = 0; z < PAGE_BRICKS; ++z )
			{
				face[z] = outside[z] >> 56;
			}
			reach( pageIndex( tx, ty + 1, tz ), face );
		}
		if( ty > 0 )
		{
			for( uint32_t z = 0; z < PAGE_BRICKS; ++z )
			{
				face[z] = outside[z] << 56;
			}
			reach( pageIndex( tx, ty - 1, tz ), face );
		}
		if( tz + 1 < top[2] )
		{
			face.fill( 0 );
			face[0] = outside[PAGE_BRICKS - 1];
			reach( pageIndex( tx, ty, tz + 1 ), face );
		}
		if( tz > 0 )
		{
			face.fill( 0 );
			face[PAGE_BRICKS - 1] = outside[0];
			reach( pageIndex( tx, ty, tz - 1 ), face );
		}
	}

	// Keep the bricks of the list within reach of the outside (a box of reach bricks around each): a row of bricks along
	// x, padded by the reach on both sides, fits a 64-bit word
	float marginBricks = std::max( build.margin, 0.0f ) / build.metresPerUnit / ( layout.texel * BRICK_SPAN );
	int64_t reachBricks = std::min<int64_t>( SHELL_REACH + int64_t( std::ceil( marginBricks ) ), ( 64 - PAGE_BRICKS ) / 2 );
	const int64_t paddedSide = PAGE_BRICKS + 2 * reachBricks;
	const uint64_t paddedRow = paddedSide == 64 ? allBits : ( uint64_t( 1 ) << paddedSide ) - 1;
	auto floorPage = []( int64_t brick ) { return brick >= 0 ? brick / PAGE_BRICKS : ( brick - int64_t( PAGE_BRICKS ) + 1 ) / PAGE_BRICKS; };
	// The outside bricks of one row of a page, for its brick row y of layer z; beyond the box is all outside
	auto outsideRow = [&]( int64_t tx, int64_t ty, int64_t tz, int64_t y, int64_t z ) -> uint64_t {
		if( tx < 0 || ty < 0 || tz < 0 || tx >= top[0] || ty >= top[1] || tz >= top[2] )
		{
			return rowY0;
		}
		auto page = pageIndex( tx, ty, tz );
		auto wallPage = wallPageOf[page];
		if( wallPage == NO_SLOT )
		{
			return openOutside[page] ? rowY0 : 0;
		}
		return ( wallPages[wallPage].outside[size_t( z )] >> ( PAGE_BRICKS * y ) ) & rowY0;
	};

	std::vector<uint64_t> rows( size_t( paddedSide * paddedSide ) );
	std::vector<uint64_t> rowsY( size_t( PAGE_BRICKS * paddedSide ) );
	std::vector<uint32_t> emptied;
	for( auto& [page, bits] : build.bricks )
	{
		int64_t base[3] = { int64_t( page % top[0] ) * PAGE_BRICKS - reachBricks,
							int64_t( ( page / top[0] ) % top[1] ) * PAGE_BRICKS - reachBricks,
							int64_t( page / ( top[0] * top[1] ) ) * PAGE_BRICKS - reachBricks };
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
					uint64_t pageRow = outsideRow( tx, ty, tz, by - ty * PAGE_BRICKS, bz - tz * PAGE_BRICKS );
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
				keep |= ( ( widened >> reachBricks ) & rowY0 ) << ( PAGE_BRICKS * y );
			}
			uint64_t buried = bits[size_t( z )] & ~keep;
			if( buried )
			{
				auto count = uint32_t( std::bitset<64>( buried ).count() );
				build.buriedCount += count;
				build.brickCount -= count;
				bits[size_t( z )] &= keep;
			}
			empty &= bits[size_t( z )] == 0;
		}
		if( empty )
		{
			emptied.push_back( page );
		}
	}
	for( auto page : emptied )
	{
		build.bricks.erase( page );
	}
}

bool Tr2Painter::IsSurfaceBrick( uint32_t bx, uint32_t by, uint32_t bz ) const
{
	if( !m_surfaceKnown )
	{
		return true;
	}
	auto it = m_surfaceBricks.find( TopIndex( bx, by, bz ) );
	if( it == m_surfaceBricks.end() )
	{
		return false;
	}
	auto local = bx % PAGE_BRICKS + PAGE_BRICKS * ( by % PAGE_BRICKS + PAGE_BRICKS * ( bz % PAGE_BRICKS ) );
	return ( it->second[local >> 6] >> ( local & 63 ) ) & 1;
}

// --------------------------------------------------------------------------------------
// Coarse stain

Tr2Painter::CoarseBlock* Tr2Painter::FindCoarseBlock( uint32_t top )
{
	auto it = m_coarse.find( top );
	return it != m_coarse.end() ? &it->second : nullptr;
}

const Tr2Painter::CoarseBlock* Tr2Painter::FindCoarseBlock( uint32_t top ) const
{
	auto it = m_coarse.find( top );
	return it != m_coarse.end() ? &it->second : nullptr;
}

Tr2Painter::CoarseBlock* Tr2Painter::AcquireCoarseBlock( uint32_t top )
{
	if( !m_coarseStain )
	{
		return nullptr;
	}
	if( auto coarse = FindCoarseBlock( top ) )
	{
		return coarse;
	}
	auto page = TopPage( top );
	if( page == NO_SLOT )
	{
		return nullptr;
	}
	auto& pool = Tr2PainterPool::Get();
	auto block = pool.AllocateCoarseBlock();
	if( block == NO_SLOT )
	{
		if( !m_coarseFailed )
		{
			CCP_LOGERR( "Tr2Painter: coarseStain is on, but the painter pool has no free coarse block, so stain evicted from this painter's pages without one leaves holes. Raise coarseBlocks with SetCapacities" );
			m_coarseFailed = true;
		}
		return nullptr;
	}
	m_coarseFailed = false;
	// The block keeps the page, so shaders still find the corners once the page's bricks are gone
	pool.AddPageRef( page );
	m_topTable[top] = ( m_topTable[top] & TOP_PAGE_MASK ) | ( ( block + 1 ) << TOP_PAGE_BITS );
	m_topDirty = true;
	auto& coarse = m_coarse[top];
	coarse.block = block;
	coarse.dirty = true;
	return &coarse;
}

void Tr2Painter::ReleaseCoarseBlock( uint32_t top )
{
	auto it = m_coarse.find( top );
	if( it == m_coarse.end() )
	{
		return;
	}
	auto& pool = Tr2PainterPool::Get();
	pool.FreeCoarseBlock( it->second.block );
	m_coarse.erase( it );
	auto page = TopPage( top );
	m_topTable[top] &= TOP_PAGE_MASK;
	m_topDirty = true;
	if( page != NO_SLOT && pool.ReleasePageRef( page ) )
	{
		m_topTable[top] = 0;
	}
}

void Tr2Painter::ReleaseCoarseBlocks()
{
	std::vector<uint32_t> tops;
	tops.reserve( m_coarse.size() );
	for( const auto& [top, coarse] : m_coarse )
	{
		tops.push_back( top );
	}
	for( auto top : tops )
	{
		ReleaseCoarseBlock( top );
	}
}

void Tr2Painter::WriteCoarseCorners( uint32_t key, const Brick& brick )
{
	if( !brick.stain )
	{
		return;
	}
	auto coarse = AcquireCoarseBlock( TopIndex( key ) );
	if( !coarse )
	{
		return;
	}
	uint32_t b[3];
	BrickCoord( key, b[0], b[1], b[2] );
	for( uint32_t corner = 0; corner < 8; ++corner )
	{
		uint32_t dx = corner & 1;
		uint32_t dy = ( corner >> 1 ) & 1;
		uint32_t dz = ( corner >> 2 ) & 1;
		// The brick's corner texels are the corners neighbouring bricks share
		auto value = ( *brick.stain )[TexelIndex( dx * BRICK_SPAN, dy * BRICK_SPAN, dz * BRICK_SPAN )];
		auto& stored = coarse->corners[CoarseIndex( b[0] % PAGE_BRICKS + dx, b[1] % PAGE_BRICKS + dy, b[2] % PAGE_BRICKS + dz )];
		if( stored != value )
		{
			stored = value;
			coarse->dirty = true;
		}
	}
}

void Tr2Painter::FillFromCoarse( uint32_t key, StainTexels& texels )
{
	auto coarse = FindCoarseBlock( TopIndex( key ) );
	if( !coarse )
	{
		return;
	}
	auto local = PageLocalIndex( key );
	uint64_t bit = uint64_t( 1 ) << ( local & 63 );
	if( !( coarse->evicted[local >> 6] & bit ) )
	{
		return;
	}
	coarse->evicted[local >> 6] &= ~bit;
	for( uint32_t k = 0; k < BRICK_TEXELS; ++k )
	{
		for( uint32_t j = 0; j < BRICK_TEXELS; ++j )
		{
			for( uint32_t i = 0; i < BRICK_TEXELS; ++i )
			{
				float local[3] = { float( i ), float( j ), float( k ) };
				auto stain = SampleCoarse( *coarse, key, local );
				texels[TexelIndex( i, j, k )] = ToUnorm8( stain.x ) | ( ToUnorm8( stain.y ) << 8 ) | ( ToUnorm8( stain.z ) << 16 ) | ( ToUnorm8( stain.w ) << 24 );
			}
		}
	}
}

void Tr2Painter::CoarsenStain()
{
	for( const auto& [key, brick] : m_bricks )
	{
		WriteCoarseCorners( key, brick );
	}
}

Vector4 Tr2Painter::SampleCoarse( const CoarseBlock& coarse, uint32_t key, const float local[3] ) const
{
	uint32_t b[3];
	BrickCoord( key, b[0], b[1], b[2] );
	float fraction[3];
	for( int c = 0; c < 3; ++c )
	{
		fraction[c] = Saturate( local[c] / BRICK_SPAN );
	}
	float sum[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	for( uint32_t corner = 0; corner < 8; ++corner )
	{
		auto value = coarse.corners[CoarseIndex( b[0] % PAGE_BRICKS + ( corner & 1 ), b[1] % PAGE_BRICKS + ( ( corner >> 1 ) & 1 ), b[2] % PAGE_BRICKS + ( corner >> 2 ) )];
		float weight = CornerWeight( corner, fraction );
		for( uint32_t c = 0; c < 4; ++c )
		{
			sum[c] += weight * float( ( value >> ( 8 * c ) ) & 0xff ) / 255.0f;
		}
	}
	return Vector4( sum[0], sum[1], sum[2], sum[3] );
}

uint32_t Tr2Painter::GetCoarseBlockCount() const
{
	return uint32_t( m_coarse.size() );
}

// --------------------------------------------------------------------------------------
// Consumers

uint32_t Tr2Painter::GetBufferIndex() const
{
	if( !m_tableUploaded || ( m_bricks.empty() && m_coarse.empty() ) )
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

Vector4 Tr2Painter::GetAliveTexel( uint32_t key, uint32_t texel, float nowTicks ) const
{
	auto it = m_bricks.find( key );
	if( it == m_bricks.end() || !it->second.alive )
	{
		return Vector4( 0.0f, 0.0f, 0.0f, 0.0f );
	}
	return EvaluateAliveTexel( ( *it->second.alive )[texel], nowTicks );
}

std::pair<Vector4, Vector4> Tr2Painter::Sample( const Vector3& position )
{
	// Queued segments are part of the paint, and go by the surface list being built, if any
	UpdateSurfaceBuild( true );
	PaintDeferred();
	Vector4 zero( 0.0f, 0.0f, 0.0f, 0.0f );
	if( !m_layout.valid )
	{
		return { zero, zero };
	}
	// The same steps as PainterSampleVolume: brick, top table, page entry, trilinear sample within the brick
	uint32_t b[3];
	float local[3];
	for( int c = 0; c < 3; ++c )
	{
		float texels = ( position[c] - m_layout.origin[c] ) / m_layout.texel;
		float brick = std::floor( texels / BRICK_SPAN );
		if( brick < 0.0f || brick >= float( m_layout.bricks[c] ) )
		{
			return { zero, zero };
		}
		b[c] = uint32_t( brick );
		local[c] = texels - BRICK_SPAN * brick;
	}
	auto key = BrickKey( b[0], b[1], b[2] );
	auto top = TopIndex( key );
	auto page = TopPage( top );
	if( page == NO_SLOT )
	{
		return { zero, zero };
	}
	auto entry = Tr2PainterPool::Get().GetPageEntry( page, PageLocalIndex( key ) );
	bool hasStain = ( entry & 0xffff ) != 0;
	bool hasAlive = ( entry >> 16 ) != 0;

	uint32_t base[3];
	float fraction[3];
	for( int c = 0; c < 3; ++c )
	{
		base[c] = std::min( uint32_t( local[c] ), BRICK_SPAN - 1 );
		fraction[c] = local[c] - float( base[c] );
	}
	float nowTicks = ToTicks( Tr2PainterPool::Get().GetPaintTime() );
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
			alive = Add( alive, GetAliveTexel( key, texel, nowTicks ), weight );
		}
	}
	if( !hasStain )
	{
		// The brick's stain was evicted, or never painted: the coarse stain at its corners
		if( auto coarse = FindCoarseBlock( top ) )
		{
			stain = SampleCoarse( *coarse, key, local );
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

// --------------------------------------------------------------------------------------
// Debug rendering

namespace
{
// Debug colours (ARGB)
constexpr uint32_t DEBUG_COLOR_BOUNDS = 0xffc0c0c0;
constexpr uint32_t DEBUG_COLOR_STAIN = 0xff3090ff;
constexpr uint32_t DEBUG_COLOR_ALIVE = 0xffff7000;
constexpr uint32_t DEBUG_COLOR_STAIN_AND_ALIVE = 0xffffe000;
constexpr uint32_t DEBUG_COLOR_EVICTED = 0xff909090;
constexpr uint32_t DEBUG_COLOR_SURFACE = 0xff30c060;
constexpr uint32_t DEBUG_COLOR_LABEL = 0xffffffff;

/**
 * @brief A debug colour, drawn dimmer where geometry is in front of it, so bricks inside the target still show.
 */
Tr2DebugColor DebugColor( const Color& front )
{
	return Tr2DebugColor( front, Color( front.r * 0.35f, front.g * 0.35f, front.b * 0.35f, front.a ) );
}

/**
 * @brief The colour a texel's cross is drawn in: its glow while it glows, otherwise its stain, at full saturation (a
 * coverage without colour is white) and dimmer where there is less of it.
 */
Color DebugTexelColor( const Vector4& glow, uint32_t stain )
{
	float rgb[3];
	float amount;
	if( glow.x > 0.0f || glow.y > 0.0f || glow.z > 0.0f )
	{
		rgb[0] = glow.x;
		rgb[1] = glow.y;
		rgb[2] = glow.z;
		amount = 1.0f;
	}
	else
	{
		Vector4 value = UnpackStain( stain );
		rgb[0] = value.x;
		rgb[1] = value.y;
		rgb[2] = value.z;
		amount = std::max( { value.x, value.y, value.z, value.w } );
	}
	float peak = std::max( { rgb[0], rgb[1], rgb[2] } );
	float brightness = 0.3f + 0.7f * Saturate( amount );
	for( auto& c : rgb )
	{
		c = ( peak > 0.0f ? c / peak : 1.0f ) * brightness;
	}
	return Color( rgb[0], rgb[1], rgb[2], 1.0f );
}
}

void Tr2Painter::GetDebugOptions( std::set<std::string>& options )
{
	options.insert( DEBUG_OPTION_BRICKS );
	options.insert( DEBUG_OPTION_TEXELS );
	options.insert( DEBUG_OPTION_SURFACE );
}

void Tr2Painter::RenderDebugInfo( ITr2DebugRenderer2& renderer, IRoot* owner, const Matrix& objectToWorld )
{
	bool showBricks = renderer.HasOption( owner, DEBUG_OPTION_BRICKS );
	bool showTexels = renderer.HasOption( owner, DEBUG_OPTION_TEXELS );
	bool showSurface = renderer.HasOption( owner, DEBUG_OPTION_SURFACE );
	if( !m_layout.valid || !( showBricks || showTexels || showSurface ) )
	{
		return;
	}
	Tr2DebugObjectReference reference( owner );
	float span = m_layout.texel * BRICK_SPAN;

	// Only bricks in view are drawn, nearest the camera first, so the caps leave out what is furthest away. Only the
	// side planes are tested: together they reject what is behind the camera, and the near and far planes depend on
	// the depth convention, which the scene reverses for debug drawing
	Vector4 planes[4];
	for( size_t i = 0; i < 4; ++i )
	{
		Vector4 plane;
		Tr2Renderer::GetFrustumPlane( i + 1, plane );
		float length = std::sqrt( plane.x * plane.x + plane.y * plane.y + plane.z * plane.z );
		// Without a camera the planes are zero, and nothing is culled
		planes[i] = length > 0.0f ? Vector4( plane.x / length, plane.y / length, plane.z / length, plane.w / length ) : plane;
	}
	Vector3 eye = Tr2Renderer::GetViewPosition();
	float scale = std::max( { Length( TransformNormal( Vector3( 1.0f, 0.0f, 0.0f ), objectToWorld ) ),
							  Length( TransformNormal( Vector3( 0.0f, 1.0f, 0.0f ), objectToWorld ) ),
							  Length( TransformNormal( Vector3( 0.0f, 0.0f, 1.0f ), objectToWorld ) ) } );
	float radius = 0.5f * std::sqrt( 3.0f ) * span * scale;

	enum Kind : uint32_t
	{
		KIND_STAIN,
		KIND_ALIVE,
		KIND_STAIN_AND_ALIVE,
		KIND_EVICTED,
		KIND_SURFACE,
	};
	const Tr2DebugColor kindColors[] = {
		DebugColor( Color( DEBUG_COLOR_STAIN ) ),
		DebugColor( Color( DEBUG_COLOR_ALIVE ) ),
		DebugColor( Color( DEBUG_COLOR_STAIN_AND_ALIVE ) ),
		DebugColor( Color( DEBUG_COLOR_EVICTED ) ),
		DebugColor( Color( DEBUG_COLOR_SURFACE ) ),
	};
	struct DebugBrick
	{
		float distance2;
		uint32_t key;
		Kind kind;
	};
	auto nearer = []( const DebugBrick& a, const DebugBrick& b ) { return a.distance2 < b.distance2; };
	// Adds a brick, with its distance from the camera, if it is in view
	auto addInView = [&]( std::vector<DebugBrick>& list, uint32_t key, Kind kind ) {
		uint32_t b[3];
		BrickCoord( key, b[0], b[1], b[2] );
		Vector3 centre = TransformCoord( m_layout.origin + Vector3( b[0] + 0.5f, b[1] + 0.5f, b[2] + 0.5f ) * span, objectToWorld );
		for( const auto& plane : planes )
		{
			if( plane.x * centre.x + plane.y * centre.y + plane.z * centre.z + plane.w < -radius )
			{
				return;
			}
		}
		Vector3 offset = centre - eye;
		list.push_back( { Dot( offset, offset ), key, kind } );
	};
	// The key of a brick of a top-level entry's page, by its index in the page
	auto pageBrickKey = [&]( uint32_t top, uint32_t local ) {
		uint32_t t[3] = { top % m_layout.top[0], ( top / m_layout.top[0] ) % m_layout.top[1], top / ( m_layout.top[0] * m_layout.top[1] ) };
		uint32_t l[3] = { local % PAGE_BRICKS, ( local / PAGE_BRICKS ) % PAGE_BRICKS, local / ( PAGE_BRICKS * PAGE_BRICKS ) };
		return BrickKey( t[0] * PAGE_BRICKS + l[0], t[1] * PAGE_BRICKS + l[1], t[2] * PAGE_BRICKS + l[2] );
	};
	auto isEvicted = []( const CoarseBlock& coarse, uint32_t local ) { return ( ( coarse.evicted[local >> 6] >> ( local & 63 ) ) & 1 ) != 0; };

	uint32_t evicted = 0;
	for( const auto& [top, coarse] : m_coarse )
	{
		for( auto word : coarse.evicted )
		{
			evicted += uint32_t( std::bitset<64>( word ).count() );
		}
	}

	// Painted bricks in view, for their boxes and their texels
	std::vector<DebugBrick> painted;
	if( showBricks || showTexels )
	{
		painted.reserve( m_bricks.size() );
		for( const auto& [key, brick] : m_bricks )
		{
			addInView( painted, key, brick.stain ? ( brick.alive ? KIND_STAIN_AND_ALIVE : KIND_STAIN ) : KIND_ALIVE );
		}
	}

	// Painted and surface boxes share the cap, so near the camera both show
	size_t boxesInView = 0;
	size_t boxesDrawn = 0;
	if( showBricks || showSurface )
	{
		if( showBricks )
		{
			renderer.DrawBox( reference, objectToWorld, m_boundsMin, m_boundsMax, ITr2DebugRenderer2::Wireframe, DebugColor( Color( DEBUG_COLOR_BOUNDS ) ) );
		}
		std::vector<DebugBrick> boxes;
		if( showBricks )
		{
			boxes = painted;
			// Where stain was evicted, shaders blend the coarse corners; a brick that still glows is drawn as painted
			for( const auto& [top, coarse] : m_coarse )
			{
				for( uint32_t local = 0; local < PAGE_ENTRY_COUNT; ++local )
				{
					if( isEvicted( coarse, local ) )
					{
						auto key = pageBrickKey( top, local );
						if( !m_bricks.count( key ) )
						{
							addInView( boxes, key, KIND_EVICTED );
						}
					}
				}
			}
		}
		if( showSurface && m_surfaceKnown )
		{
			for( const auto& [top, bits] : m_surfaceBricks )
			{
				auto coarse = showBricks ? m_coarse.find( top ) : m_coarse.end();
				for( uint32_t local = 0; local < PAGE_ENTRY_COUNT; ++local )
				{
					if( !( ( bits[local >> 6] >> ( local & 63 ) ) & 1 ) )
					{
						continue;
					}
					auto key = pageBrickKey( top, local );
					// A brick drawn as painted or evicted isn't drawn again
					if( showBricks && ( m_bricks.count( key ) || ( coarse != m_coarse.end() && isEvicted( coarse->second, local ) ) ) )
					{
						continue;
					}
					addInView( boxes, key, KIND_SURFACE );
				}
			}
		}
		boxesInView = boxes.size();
		boxesDrawn = std::min<size_t>( boxes.size(), MAX_DEBUG_BOXES );
		if( boxesDrawn < boxes.size() )
		{
			std::nth_element( boxes.begin(), boxes.begin() + boxesDrawn, boxes.end(), nearer );
		}
		for( size_t i = 0; i < boxesDrawn; ++i )
		{
			uint32_t bx, by, bz;
			BrickCoord( boxes[i].key, bx, by, bz );
			Vector3 lo = m_layout.origin + Vector3( float( bx ), float( by ), float( bz ) ) * span;
			renderer.DrawBox( reference, objectToWorld, lo, lo + Vector3( span, span, span ), ITr2DebugRenderer2::Wireframe, kindColors[boxes[i].kind] );
		}
	}

	uint32_t texels = 0;
	size_t texelBricks = 0;
	bool texelsCapped = false;
	if( showTexels )
	{
		// Crosses a fifth of a texel each way, along the painter's axes
		Vector3 arms[3] = {
			TransformNormal( Vector3( 0.2f * m_layout.texel, 0.0f, 0.0f ), objectToWorld ),
			TransformNormal( Vector3( 0.0f, 0.2f * m_layout.texel, 0.0f ), objectToWorld ),
			TransformNormal( Vector3( 0.0f, 0.0f, 0.2f * m_layout.texel ), objectToWorld ),
		};
		float nowTicks = ToTicks( Tr2PainterPool::Get().GetPaintTime() );
		Vector4 none( 0.0f, 0.0f, 0.0f, 0.0f );
		std::sort( painted.begin(), painted.end(), nearer );
		for( const auto& entry : painted )
		{
			if( texelsCapped )
			{
				break;
			}
			const auto& brick = m_bricks.find( entry.key )->second;
			uint32_t b[3];
			BrickCoord( entry.key, b[0], b[1], b[2] );
			++texelBricks;
			// Texels on a face shared with a painted neighbour are drawn by the neighbour
			bool shared[3];
			for( int c = 0; c < 3; ++c )
			{
				uint32_t n[3] = { b[0], b[1], b[2] };
				++n[c];
				shared[c] = n[c] < m_layout.bricks[c] && m_bricks.count( BrickKey( n[0], n[1], n[2] ) );
			}
			for( uint32_t k = 0; k < BRICK_TEXELS && !texelsCapped; ++k )
			{
				for( uint32_t j = 0; j < BRICK_TEXELS && !texelsCapped; ++j )
				{
					for( uint32_t i = 0; i < BRICK_TEXELS; ++i )
					{
						if( ( shared[0] && i == BRICK_SPAN ) || ( shared[1] && j == BRICK_SPAN ) || ( shared[2] && k == BRICK_SPAN ) )
						{
							continue;
						}
						auto index = TexelIndex( i, j, k );
						uint32_t stain = brick.stain ? ( *brick.stain )[index] : 0;
						Vector4 glow = brick.alive ? EvaluateAliveTexel( ( *brick.alive )[index], nowTicks ) : none;
						if( stain == 0 && !( glow.x > 0.0f || glow.y > 0.0f || glow.z > 0.0f ) )
						{
							continue;
						}
						if( texels >= MAX_DEBUG_TEXELS )
						{
							texelsCapped = true;
							break;
						}
						Vector3 position = m_layout.origin + Vector3( float( b[0] * BRICK_SPAN + i ), float( b[1] * BRICK_SPAN + j ), float( b[2] * BRICK_SPAN + k ) ) * m_layout.texel;
						Vector3 centre = TransformCoord( position, objectToWorld );
						Tr2DebugColor color( DebugTexelColor( glow, stain ) );
						for( const auto& arm : arms )
						{
							renderer.DrawLine( reference, centre - arm, centre + arm, color );
						}
						++texels;
					}
				}
			}
		}
	}

	// Sizes in metres: object units are metresPerUnit metres
	float texelM = m_layout.texel * m_metresPerUnit;
	char surface[64];
	if( m_surfaceKnown )
	{
		snprintf( surface, sizeof( surface ), "%u bricks, %u buried%s", m_surfaceBrickCount, m_buriedBrickCount, m_surfaceBuild ? ", rebuilding" : "" );
	}
	else
	{
		snprintf( surface, sizeof( surface ), "%s", m_surfaceBuild ? "building" : HasSurface() ? "not built yet" : "none" );
	}
	std::string drawn;
	if( showBricks || showSurface )
	{
		drawn += " | drew " + std::to_string( boxesDrawn ) + " of " + std::to_string( boxesInView ) + " boxes in view";
	}
	if( showTexels )
	{
		drawn += " | drew " + std::to_string( texels ) + " texels from the nearest " + std::to_string( texelBricks ) + " of " +
				 std::to_string( painted.size() ) + " painted bricks in view";
	}
	renderer.DrawText(
		TRI_DBG_FONT_SMALL,
		TransformCoord( m_boundsMax, objectToWorld ),
		Color( DEBUG_COLOR_LABEL ),
		"Painter: texel %.3g m, brick %.3g m, page %.3g m | %u bricks (%u stain, %u glow, %u evicted), %u coarse blocks | surface %s%s",
		texelM,
		texelM * BRICK_SPAN,
		texelM * BRICK_SPAN * PAGE_BRICKS,
		uint32_t( m_bricks.size() ),
		m_stainBrickCount,
		m_aliveBrickCount,
		evicted,
		uint32_t( m_coarse.size() ),
		surface,
		drawn.c_str() );
}
