// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2Painter.h"
#include "Resources/Tr2GeometryProvider.h"
#include "Tr2PainterFootprint.h"

using namespace Tr2PainterLayout;

namespace
{
// Most top-level table entries a painter may have (8 MB of CPU table)
constexpr uint64_t MAX_TOP_ENTRIES = uint64_t( 1 ) << 21;

// ClearRegion clears texels (and coarse corners) on its box's faces too, whatever float rounding does: in texels, or
// in bricks for corners
constexpr float CLEAR_TOLERANCE = 1e-3f;

bool IsFinite( const Vector3& a )
{
	return std::isfinite( a.x ) && std::isfinite( a.y ) && std::isfinite( a.z );
}

uint32_t CombineStain( uint32_t existing, uint32_t painted, int32_t addMask )
{
	uint32_t result = 0;
	for( uint32_t c = 0; c < 4; ++c )
	{
		uint32_t e = StainChannel( existing, c );
		uint32_t p = StainChannel( painted, c );
		uint32_t v = ( addMask & ( 1 << c ) ) ? std::min( e + p, 255u ) : std::max( e, p );
		result |= v << ( 8 * c );
	}
	return result;
}
}

bool Tr2Painter::Brick::IsEmpty() const
{
	return !layers[STAIN].texels && !layers[ALIVE].texels;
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
		m_table.ReleaseRange();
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
		m_surface.MarkStale();
	}
	else if( IsMatch( value, m_coarseStain ) )
	{
		if( !m_coarseStain )
		{
			m_coarse.ReleaseAll();
			return true;
		}
		for( const auto& [key, brick] : m_bricks )
		{
			if( auto stain = brick.layers[STAIN].texels.get() )
			{
				m_coarse.WriteCorners( key, *stain );
			}
		}
	}
	return true;
}

void Tr2Painter::RebuildLayout()
{
	// The brick grid changes, so existing paint can't be kept, and the table changes size
	Clear();
	m_surface.Forget();
	m_grid = Tr2PainterGrid();
	m_table.Reset( 0 );

	if( !( m_metresPerUnit > 0.0f ) || !( m_texelSize > 0.0f ) )
	{
		return;
	}
	float texel = m_texelSize / m_metresPerUnit;
	float span = texel * BRICK_SPAN;
	double topEntries = 1.0;
	Tr2PainterGrid grid;
	for( int c = 0; c < 3; ++c )
	{
		float extent = m_boundsMax[c] - m_boundsMin[c];
		if( !( extent > 0.0f ) || !std::isfinite( extent ) )
		{
			return;
		}
		// Enough bricks that a point at boundsMax still has one
		float top = std::ceil( ( std::floor( extent / span ) + 1.0f ) / PAGE_BRICKS );
		topEntries *= top;
		if( topEntries > double( MAX_TOP_ENTRIES ) )
		{
			CCP_LOGERR( "Tr2Painter: bounds are too large for a texel size of %g m; use a larger texelSize", m_texelSize );
			return;
		}
		grid.top[c] = uint32_t( top );
		grid.bricks[c] = grid.top[c] * PAGE_BRICKS;
		grid.origin[c] = m_boundsMin[c];
	}
	grid.texel = texel;
	grid.valid = true;
	m_grid = grid;
	m_table.Reset( uint32_t( topEntries ) );
}

// --------------------------------------------------------------------------------------
// Bricks

bool Tr2Painter::HasPaint() const
{
	return !m_bricks.empty() || m_coarse.GetBlockCount() != 0;
}

bool Tr2Painter::AcquireBrick( uint32_t key )
{
	if( m_bricks.count( key ) )
	{
		return true;
	}
	if( m_table.AcquirePage( m_grid.TopIndex( key ) ) == NO_SLOT )
	{
		return false;
	}
	m_bricks.emplace( key, Brick() );
	return true;
}

Tr2Painter::Bricks::iterator Tr2Painter::ReleaseBrick( Bricks::iterator it )
{
	auto key = it->first;
	for( uint32_t layer = 0; layer < LAYER_COUNT; ++layer )
	{
		FreeLayer( it->second, Layer( layer ) );
	}
	auto top = m_grid.TopIndex( key );
	auto page = m_table.GetPage( top );
	if( page != NO_SLOT )
	{
		Tr2PainterPool::Get().SetPageEntry( page, m_grid.PageLocalIndex( key ), 0 );
	}
	m_table.ReleasePage( top );
	return m_bricks.erase( it );
}

void Tr2Painter::RemoveBrickIfEmpty( uint32_t key )
{
	auto it = m_bricks.find( key );
	if( it != m_bricks.end() && it->second.IsEmpty() )
	{
		ReleaseBrick( it );
	}
}

void Tr2Painter::UpdatePageEntry( uint32_t key, const Brick& brick )
{
	auto page = m_table.GetPage( m_grid.TopIndex( key ) );
	if( page == NO_SLOT )
	{
		return;
	}
	uint32_t slots[LAYER_COUNT];
	for( uint32_t layer = 0; layer < LAYER_COUNT; ++layer )
	{
		slots[layer] = brick.layers[layer].slot;
	}
	Tr2PainterPool::Get().SetPageEntry( page, m_grid.PageLocalIndex( key ), PackPageEntry( slots ) );
}

Tr2Painter::Texels* Tr2Painter::AcquireLayer( uint32_t key, Brick& brick, Layer layer )
{
	auto& texels = brick.layers[layer];
	if( !texels.texels )
	{
		auto slot = Tr2PainterPool::Get().AllocateSlot( layer, this, key );
		if( slot == NO_SLOT )
		{
			return nullptr;
		}
		texels.texels = std::make_unique<Texels>();
		texels.texels->fill( 0 );
		texels.slot = slot;
		++m_layerBrickCount[layer];
	}
	return texels.texels.get();
}

void Tr2Painter::MarkLayerDirty( uint32_t key, Brick& brick, Layer layer )
{
	auto& texels = brick.layers[layer];
	if( !texels.dirty )
	{
		texels.dirty = true;
		m_dirty[layer].push_back( key );
	}
}

void Tr2Painter::FreeLayer( Brick& brick, Layer layer )
{
	if( brick.layers[layer].texels )
	{
		Tr2PainterPool::Get().FreeSlot( layer, brick.layers[layer].slot );
		DropLayer( brick, layer );
	}
}

void Tr2Painter::DropLayer( Brick& brick, Layer layer )
{
	brick.layers[layer] = LayerBrick();
	--m_layerBrickCount[layer];
}

void Tr2Painter::OnSlotReleased( Layer layer, uint32_t brickKey )
{
	auto it = m_bricks.find( brickKey );
	if( it == m_bricks.end() || !it->second.layers[layer].texels )
	{
		return;
	}
	if( layer == STAIN )
	{
		// The pool only takes stain back to evict it: the coarse corners are all that's left of it
		m_coarse.MarkEvicted( brickKey );
	}
	DropLayer( it->second, layer );
	UpdatePageEntry( brickKey, it->second );
	RemoveBrickIfEmpty( brickKey );
}

void Tr2Painter::Clear()
{
	Tr2PainterPool::PaintCallScope scope;
	for( auto it = m_bricks.begin(); it != m_bricks.end(); )
	{
		it = ReleaseBrick( it );
	}
	m_coarse.ReleaseAll();
	for( auto& dirty : m_dirty )
	{
		dirty.clear();
	}
	m_epochValid = false;
	m_deferred.clear();
}

// --------------------------------------------------------------------------------------
// Alive clock

float Tr2Painter::ToTicks( double time ) const
{
	return float( ( time - m_epoch ) * ALIVE_TICKS_PER_SECOND );
}

double Tr2Painter::ToSeconds( uint32_t state ) const
{
	return m_epoch + double( AliveStateTicks( state ) ) / ALIVE_TICKS_PER_SECOND;
}

uint32_t Tr2Painter::ClockBits( double now ) const
{
	// Ticks since the epoch; no shader reads the clock while nothing is alive
	return FloatBits( m_epochValid ? ToTicks( now ) : 0.0f );
}

void Tr2Painter::RebaseEpoch( double earlierEpoch )
{
	// Move the epoch back by whole ticks and shift every stored death forward by as many
	uint64_t shift = uint64_t( std::ceil( ( m_epoch - earlierEpoch ) * ALIVE_TICKS_PER_SECOND ) );
	m_epoch -= double( shift ) / ALIVE_TICKS_PER_SECOND;
	for( auto& [key, brick] : m_bricks )
	{
		auto alive = brick.layers[ALIVE].texels.get();
		if( !alive )
		{
			continue;
		}
		for( auto& state : *alive )
		{
			if( state != 0 )
			{
				auto ticks = std::min<uint64_t>( AliveStateTicks( state ) + shift, ALIVE_MAX_TICKS );
				state = PackAliveState( uint32_t( ticks ), AliveStateBrush( state ) );
			}
		}
		// Shaders read the shifted state against the new epoch's clock
		MarkLayerDirty( key, brick, ALIVE );
	}
}

Vector4 Tr2Painter::EvaluateAliveTexel( uint32_t state, float nowTicks ) const
{
	if( state == 0 )
	{
		return Vector4( 0.0f, 0.0f, 0.0f, 0.0f );
	}
	float remainingTicks = float( AliveStateTicks( state ) ) - nowTicks;
	if( remainingTicks <= 0.0f )
	{
		return Vector4( 0.0f, 0.0f, 0.0f, 0.0f );
	}
	// The pool keeps a brush's entry while any paint painted with it can glow
	const Tr2PainterBrush* brush = Tr2PainterPool::Get().GetBrush( AliveStateBrush( state ) );
	if( !brush || !( brush->m_aliveTime > 0.0f ) )
	{
		return Vector4( 0.0f, 0.0f, 0.0f, 0.0f );
	}
	return brush->EvaluateAliveColor( 1.0f - remainingTicks / ( brush->m_aliveTime * float( ALIVE_TICKS_PER_SECOND ) ) );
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
// Painting

bool Tr2Painter::CanPaintNow() const
{
	return m_visible && !m_surface.IsPending();
}

BlueStdResult Tr2Painter::PaintSegment( const Vector3& p0, const Vector3& p1, Tr2PainterBrush* brush, double age )
{
	TRINITY_STATS_ZONE( "Tr2Painter::PaintSegment" );
	Tr2PainterPool::PaintCallScope scope;
	if( !m_grid.valid )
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
	UpdateSurface( true, false );
	if( !CanPaintNow() )
	{
		// Painted once the painter can, with the age it has by then
		if( m_deferred.size() >= MAX_DEFERRED_SEGMENTS )
		{
			// Keeps the queue bounded; the oldest is painted as it would be once shown
			auto oldest = std::move( m_deferred.front() );
			m_deferred.pop_front();
			PaintNow( oldest.p0, oldest.p1, oldest.brush, oldest.birth );
			scope.AddSegments( 1 );
		}
		m_deferred.push_back( { p0, p1, brush, birth } );
		pool.CountDeferredSegment();
		return BlueStdResult();
	}
	PaintNow( p0, p1, brush, birth );
	scope.AddSegments( 1 );
	return BlueStdResult();
}

bool Tr2Painter::PrepareFootprint( const Vector3& p0, const Vector3& p1, Tr2PainterBrush& brush, double birth, Tr2PainterFootprint& footprint )
{
	auto& pool = Tr2PainterPool::Get();
	double now = pool.GetPaintTime();

	// A texel dies at birth + aliveTime * weight, so nothing outlives the centre
	footprint.paints[ALIVE] = brush.PaintsAlive() && birth + double( brush.m_aliveTime ) > now;
	footprint.paints[STAIN] = brush.PaintsStain();
	if( !footprint.paints[ALIVE] && !footprint.paints[STAIN] )
	{
		return false;
	}

	float unitsPerMetre = 1.0f / m_metresPerUnit;
	float span = m_grid.GetBrickSpan();
	footprint.aliveRadius = brush.m_aliveRadius * unitsPerMetre;
	footprint.stainRadius = brush.m_stainRadius * unitsPerMetre;
	footprint.aliveFalloff = std::max( brush.m_aliveFalloff, 0.0f );
	double aliveTime = brush.m_aliveTime;
	footprint.stainValue = brush.m_stainValue;
	footprint.stainAddMask = brush.m_stainAddMask;

	footprint.segment = Tr2PainterSegment( p1 - p0 );
	footprint.origin = m_grid.origin - p0;
	footprint.reach = std::max( footprint.paints[ALIVE] ? footprint.aliveRadius : 0.0f, footprint.paints[STAIN] ? footprint.stainRadius : 0.0f );
	footprint.reach2 = footprint.reach * footprint.reach;
	for( int c = 0; c < 3; ++c )
	{
		footprint.lo[c] = std::min( 0.0f, footprint.segment.direction[c] ) - footprint.reach;
		footprint.hi[c] = std::max( 0.0f, footprint.segment.direction[c] ) + footprint.reach;
		// Brick b holds texels from 7b to 7b + 7 (faces included)
		float lo = ( footprint.lo[c] - footprint.origin[c] ) / span - 1.0f;
		float hi = ( footprint.hi[c] - footprint.origin[c] ) / span;
		if( !IndexRange( lo, hi, 0.0f, m_grid.bricks[c] - 1, footprint.brickRange[c] ) )
		{
			return false;
		}
	}

	footprint.brushEntry = 0;
	if( footprint.paints[ALIVE] )
	{
		// Shaders find the brush's alive curve through its entry in the pool's brush table
		footprint.brushEntry = pool.AcquireBrush( &brush, birth + aliveTime );
		if( footprint.brushEntry == NO_SLOT )
		{
			// Every entry holds a brush whose paint still glows: leave the stain without the glow
			footprint.paints[ALIVE] = false;
			if( !footprint.paints[STAIN] )
			{
				return false;
			}
		}
	}
	if( footprint.paints[ALIVE] )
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
	footprint.birthTicks = ToTicks( birth );
	footprint.nowTicks = ToTicks( now );
	footprint.aliveTicks = float( aliveTime * ALIVE_TICKS_PER_SECOND );
	return true;
}

void Tr2Painter::PaintNow( const Vector3& p0, const Vector3& p1, Tr2PainterBrush* brush, double birth )
{
	Tr2PainterFootprint footprint;
	if( !PrepareFootprint( p0, p1, *brush, birth, footprint ) )
	{
		return;
	}
	float span = m_grid.GetBrickSpan();
	float brickHalfDiagonal = span * std::sqrt( 3.0f ) * 0.5f;
	Tr2PainterBrickPaint paint;
	const auto& range = footprint.brickRange;
	for( uint32_t bz = range[2][0]; bz <= range[2][1]; ++bz )
	{
		for( uint32_t by = range[1][0]; by <= range[1][1]; ++by )
		{
			for( uint32_t bx = range[0][0]; bx <= range[0][1]; ++bx )
			{
				Vector3 brickOrigin = footprint.origin + Vector3( float( bx ), float( by ), float( bz ) ) * span;
				Vector3 brickCentre = brickOrigin + Vector3( 0.5f, 0.5f, 0.5f ) * span;
				if( std::sqrt( footprint.segment.Distance2( brickCentre ) ) > footprint.reach + brickHalfDiagonal )
				{
					continue;
				}
				// Shaders only sample on the surface, and only the brick a sample lies in
				if( !m_surface.Allows( bx, by, bz ) || !footprint.Measure( brickOrigin, m_grid.texel, paint ) )
				{
					continue;
				}
				PaintBrick( m_grid.BrickKey( bx, by, bz ), paint, footprint.stainAddMask );
			}
		}
	}
}

void Tr2Painter::PaintBrick( uint32_t key, const Tr2PainterBrickPaint& paint, int32_t stainAddMask )
{
	auto& pool = Tr2PainterPool::Get();
	if( !AcquireBrick( key ) )
	{
		pool.CountDroppedBrick();
		return;
	}
	// Taking a slot may evict other bricks, but never this one, so the reference stays valid
	Brick& brick = m_bricks[key];

	if( paint.any[STAIN] )
	{
		if( auto stain = AcquireLayer( key, brick, STAIN ) )
		{
			// A brick whose stain was evicted starts from the coarse stain, as shaders showed it
			m_coarse.FillEvicted( key, *stain );
			for( uint32_t index = 0; index < BRICK_TEXEL_COUNT; ++index )
			{
				if( paint.texels[STAIN][index] )
				{
					( *stain )[index] = CombineStain( ( *stain )[index], paint.texels[STAIN][index], stainAddMask );
				}
			}
			if( m_coarseStain )
			{
				m_coarse.WriteCorners( key, *stain );
			}
			// Stain doesn't die
			pool.OnSlotPainted( STAIN, brick.layers[STAIN].slot, std::numeric_limits<double>::infinity() );
			MarkLayerDirty( key, brick, STAIN );
		}
	}

	if( paint.any[ALIVE] )
	{
		if( auto alive = AcquireLayer( key, brick, ALIVE ) )
		{
			for( uint32_t index = 0; index < BRICK_TEXEL_COUNT; ++index )
			{
				( *alive )[index] = std::max( ( *alive )[index], paint.texels[ALIVE][index] );
			}
			// As stored: rounded up to whole ticks
			pool.OnSlotPainted( ALIVE, brick.layers[ALIVE].slot, ToSeconds( paint.maxState ) );
			MarkLayerDirty( key, brick, ALIVE );
		}
	}

	UpdatePageEntry( key, brick );
	RemoveBrickIfEmpty( key );
}

void Tr2Painter::PaintDeferred()
{
	if( m_deferred.empty() )
	{
		return;
	}
	TRINITY_STATS_ZONE( "Tr2Painter::PaintDeferred" );
	Tr2PainterPool::PaintCallScope scope( uint32_t( m_deferred.size() ) );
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
	UpdateSurface( true, true );
	PaintDeferred();
	Tr2PainterPool::PaintCallScope scope;
	if( !m_grid.valid )
	{
		return;
	}
	float texel = m_grid.texel;
	float span = m_grid.GetBrickSpan();
	float lo[3];
	float hi[3];
	for( int c = 0; c < 3; ++c )
	{
		lo[c] = std::min( boxMin[c], boxMax[c] );
		hi[c] = std::max( boxMin[c], boxMax[c] );
	}

	for( auto it = m_bricks.begin(); it != m_bricks.end(); )
	{
		auto& [key, brick] = *it;
		uint32_t b[3];
		m_grid.BrickCoord( key, b );
		uint32_t range[3][2];
		bool inBox = true;
		for( int c = 0; c < 3 && inBox; ++c )
		{
			float brickOrigin = m_grid.origin[c] + span * float( b[c] );
			inBox = IndexRange( ( lo[c] - brickOrigin ) / texel, ( hi[c] - brickOrigin ) / texel, CLEAR_TOLERANCE, BRICK_SPAN, range[c] );
		}
		if( !inBox )
		{
			++it;
			continue;
		}
		for( uint32_t layer = 0; layer < LAYER_COUNT; ++layer )
		{
			auto texels = brick.layers[layer].texels.get();
			if( !texels )
			{
				continue;
			}
			for( uint32_t k = range[2][0]; k <= range[2][1]; ++k )
			{
				for( uint32_t j = range[1][0]; j <= range[1][1]; ++j )
				{
					for( uint32_t i = range[0][0]; i <= range[0][1]; ++i )
					{
						( *texels )[TexelIndex( i, j, k )] = 0;
					}
				}
			}
			if( std::all_of( texels->begin(), texels->end(), []( uint32_t t ) { return t == 0; } ) )
			{
				FreeLayer( brick, Layer( layer ) );
			}
			else
			{
				MarkLayerDirty( key, brick, Layer( layer ) );
			}
		}
		UpdatePageEntry( key, brick );
		it = brick.IsEmpty() ? ReleaseBrick( it ) : std::next( it );
	}
	// Coarse corners in the box go too, also where their bricks' stain was evicted
	m_coarse.ClearBox( lo, hi, CLEAR_TOLERANCE );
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

void Tr2Painter::BeginFrame()
{
	bool reported = m_visibilityReported.exchange( false, std::memory_order_relaxed );
	bool visible = m_reportedVisible.exchange( false, std::memory_order_relaxed );
	// Shown in any view counts; a painter no owner reports on paints at once
	m_visible = !reported || visible;
	// Takes a finished surface list, or starts one queued segments wait for (the geometry may have loaded since)
	UpdateSurface( !m_deferred.empty(), false );
	if( CanPaintNow() )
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
	if( !m_grid.valid )
	{
		return;
	}
	// Painters without paint don't need room in the table region
	if( HasPaint() )
	{
		m_table.AcquireRange();
	}
	// The pool retired the bricks that died; death times count from the epoch only while some brick is alive
	if( m_layerBrickCount[ALIVE] == 0 )
	{
		m_epochValid = false;
	}

	auto& pool = Tr2PainterPool::Get();
	for( uint32_t layer = 0; layer < LAYER_COUNT; ++layer )
	{
		for( auto key : m_dirty[layer] )
		{
			auto it = m_bricks.find( key );
			if( it == m_bricks.end() )
			{
				continue;
			}
			auto& texels = it->second.layers[layer];
			if( texels.texels && texels.dirty )
			{
				texels.dirty = false;
				pool.UploadBrick( Layer( layer ), texels.slot, texels.texels->data() );
			}
		}
		m_dirty[layer].clear();
	}
	m_coarse.Upload();

	if( m_table.IsDirty() )
	{
		// The header Painter.fxh reads
		uint32_t header[PAINTER_HEADER_WORDS];
		for( uint32_t c = 0; c < 3; ++c )
		{
			header[PAINTER_HEADER_ORIGIN + c] = FloatBits( m_grid.origin[c] );
			header[PAINTER_HEADER_TOP_DIMENSIONS + c] = m_grid.top[c];
		}
		header[PAINTER_HEADER_INVERSE_TEXEL] = FloatBits( 1.0f / m_grid.texel );
		header[PAINTER_HEADER_CLOCK] = ClockBits( now );
		m_table.Upload( header );
	}
	else if( m_layerBrickCount[ALIVE] != 0 )
	{
		m_table.UploadClock( ClockBits( now ) );
	}
}

void Tr2Painter::MarkAllDirty()
{
	m_table.MarkDirty();
	for( auto& [key, brick] : m_bricks )
	{
		for( uint32_t layer = 0; layer < LAYER_COUNT; ++layer )
		{
			if( brick.layers[layer].texels )
			{
				MarkLayerDirty( key, brick, Layer( layer ) );
			}
		}
	}
	m_coarse.MarkDirty();
}

void Tr2Painter::OnBufferReleased()
{
	m_table.OnBufferReleased();
}

void Tr2Painter::OnTablesReset()
{
	m_table.OnRangesReset();
}

// --------------------------------------------------------------------------------------
// Surface

void Tr2Painter::SetSurface( Tr2GeometryProvider* geometry, uint32_t meshIndex )
{
	m_surface.SetGeometry( geometry, meshIndex );
}

BlueStdResult Tr2Painter::SetSurfaceTriangles( std::vector<Vector3> corners )
{
	// By value: Blue takes a trailing reference parameter of a BlueStdResult method for an output
	if( corners.size() % 3 != 0 )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "corners must hold three points per triangle" );
	}
	m_surface.SetTriangles( std::move( corners ) );
	return BlueStdResult();
}

Tr2GeometryProvider* Tr2Painter::GetSurface() const
{
	return m_surface.GetGeometry();
}

uint32_t Tr2Painter::GetSurfaceMeshIndex() const
{
	return m_surface.GetMeshIndex();
}

uint32_t Tr2Painter::GetSurfaceBrickCount() const
{
	auto list = m_surface.GetList();
	return list ? list->brickCount : 0;
}

uint32_t Tr2Painter::GetBuriedBrickCount() const
{
	auto list = m_surface.GetList();
	return list ? list->buriedCount : 0;
}

bool Tr2Painter::IsSurfacePending() const
{
	return m_surface.IsPending();
}

void Tr2Painter::UpdateSurface( bool start, bool wait )
{
	Tr2PainterSurface::Settings settings;
	settings.marginUnits = std::max( m_surfaceMargin, 0.0f ) / m_metresPerUnit;
	settings.shellOnly = m_shellOnly;
	settings.synchronous = m_synchronousSurface;
	if( !m_surface.Update( settings, start, wait ) )
	{
		return;
	}
	TRINITY_STATS_ZONE( "Tr2Painter::ApplySurfaceBuild" );
	// Bricks the surface no longer passes through are never sampled
	for( auto it = m_bricks.begin(); it != m_bricks.end(); )
	{
		uint32_t b[3];
		m_grid.BrickCoord( it->first, b );
		it = m_surface.Allows( b[0], b[1], b[2] ) ? std::next( it ) : ReleaseBrick( it );
	}
}

// --------------------------------------------------------------------------------------
// Consumers

uint32_t Tr2Painter::GetBufferIndex() const
{
	return HasPaint() ? m_table.GetBufferIndex() : 0;
}

std::pair<Vector4, Vector4> Tr2Painter::Sample( const Vector3& position )
{
	// Queued segments are part of the paint, and go by the surface list being built, if any
	UpdateSurface( true, true );
	PaintDeferred();
	Vector4 zero( 0.0f, 0.0f, 0.0f, 0.0f );
	if( !m_grid.valid )
	{
		return { zero, zero };
	}
	// The same steps as PainterSampleVolume: brick, top table, page entry, trilinear sample within the brick
	uint32_t b[3];
	float local[3];
	for( int c = 0; c < 3; ++c )
	{
		float texels = ( position[c] - m_grid.origin[c] ) / m_grid.texel;
		float brick = std::floor( texels / BRICK_SPAN );
		if( brick < 0.0f || brick >= float( m_grid.bricks[c] ) )
		{
			return { zero, zero };
		}
		b[c] = uint32_t( brick );
		local[c] = texels - BRICK_SPAN * brick;
	}
	auto page = m_table.GetPage( m_grid.TopIndex( b[0], b[1], b[2] ) );
	if( page == NO_SLOT )
	{
		return { zero, zero };
	}
	auto& pool = Tr2PainterPool::Get();
	auto entry = pool.GetPageEntry( page, Tr2PainterGrid::PageLocalIndex( b[0], b[1], b[2] ) );
	auto key = m_grid.BrickKey( b[0], b[1], b[2] );
	auto it = m_bricks.find( key );
	// Where the page entry says the brick has the layer
	const Texels* texels[LAYER_COUNT] = {};
	for( uint32_t layer = 0; it != m_bricks.end() && layer < LAYER_COUNT; ++layer )
	{
		if( PageEntrySlot( entry, Layer( layer ) ) != NO_SLOT )
		{
			texels[layer] = it->second.layers[layer].texels.get();
		}
	}

	uint32_t base[3];
	float fraction[3];
	for( int c = 0; c < 3; ++c )
	{
		base[c] = std::min( uint32_t( local[c] ), BRICK_SPAN - 1 );
		fraction[c] = local[c] - float( base[c] );
	}
	float nowTicks = ToTicks( pool.GetPaintTime() );
	Vector4 alive = zero;
	Vector4 stain = zero;
	for( uint32_t corner = 0; corner < 8; ++corner )
	{
		float weight = TrilinearWeight( corner, fraction );
		auto texel = TexelIndex( base[0] + ( corner & 1 ), base[1] + ( ( corner >> 1 ) & 1 ), base[2] + ( ( corner >> 2 ) & 1 ) );
		if( texels[STAIN] )
		{
			stain += UnpackStain( ( *texels[STAIN] )[texel] ) * weight;
		}
		if( texels[ALIVE] )
		{
			alive += EvaluateAliveTexel( ( *texels[ALIVE] )[texel], nowTicks ) * weight;
		}
	}
	if( PageEntrySlot( entry, STAIN ) == NO_SLOT )
	{
		// The brick's stain was evicted, or never painted: the coarse stain at its corners, if any
		m_coarse.Sample( key, local, stain );
	}
	return { alive, stain };
}

uint32_t Tr2Painter::GetBrickCount() const
{
	return uint32_t( m_bricks.size() );
}

uint32_t Tr2Painter::GetStainBrickCount() const
{
	return m_layerBrickCount[STAIN];
}

uint32_t Tr2Painter::GetAliveBrickCount() const
{
	return m_layerBrickCount[ALIVE];
}

uint32_t Tr2Painter::GetCoarseBlockCount() const
{
	return m_coarse.GetBlockCount();
}
