// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2Painter.h"
#include "Painter/Tr2PainterPool.h"
#include "include/TriMath.h"

using namespace Tr2PainterLayout;

namespace
{
/**
 * @brief A segment, measured against in object units relative to its start, where float is most precise.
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
		float t = length2 > 1e-18f ? std::min( std::max( Dot( v, direction ) / length2, 0.0f ), 1.0f ) : 0.0f;
		Vector3 offset = v - direction * t;
		return Dot( offset, offset );
	}
};

// Most top-level table entries a painter has: larger bounds get another level of nodes below the table instead. The
// table takes a word per entry in the pool's table region, and each level takes a node more on the way to a brick.
constexpr uint64_t MAX_TOP_ENTRIES = uint64_t( 1 ) << 15;
// Most texels along each axis of the bounds: float positions resolve 1/16 texel there
constexpr float MAX_TEXELS = float( 1 << 20 );
// Most impacts of a painter drawn a frame, the newest: every pixel of the owner tests each of them
constexpr size_t MAX_IMPACTS_DRAWN = 64;
// The coarsest level: its texel is texelSize * 2^MAX_LEVEL
constexpr uint32_t MAX_LEVEL = 8;
// A painter goes coarser only once it has wanted to for COARSER_DELAY seconds, by COARSER_MARGIN levels more than it
// takes to go finer, so a camera moving back and forth doesn't have it paint its strokes again each time
constexpr double COARSER_DELAY = 1.0;
constexpr float COARSER_MARGIN = 0.25f;
// The smallest stain radius, in texels: just over sqrt(3) / 2, the furthest a point can be from the nearest texel, so
// a stain always reaches one
constexpr float MIN_STAIN_TEXELS = 0.87f;
// A stroke's start and end hits on one painter are painted as a segment when no further apart than this many times the
// gap between its rays at the start hit's distance: a beam sweeping a surface sloped up to 60 degrees from facing it.
// Further apart, the beam is taken to have jumped between parts of the surface, and the hits are painted as points.
constexpr float MAX_JOIN_SPREAD = 2.0f;
// Most strokes waiting for PaintLocalRay; more drop the oldest
constexpr size_t MAX_PENDING_RAYS = 1024;

// A level rounded down to a whole one, from 0 to MAX_LEVEL
uint32_t ClampLevel( float level )
{
	return uint32_t( std::min( std::max( std::floor( level ), 0.0f ), float( MAX_LEVEL ) ) );
}

uint64_t PackHalf4( const Vector4& c )
{
	Float_16 halves[4] = { Float_16( c.x ), Float_16( c.y ), Float_16( c.z ), Float_16( c.w ) };
	uint64_t packed;
	memcpy( &packed, halves, sizeof( packed ) );
	return packed;
}
}

Tr2Painter::Tr2Painter( IRoot* )
{
	// From the start, so the pool's PaintRay reaches painters that haven't been painted yet
	Tr2PainterPool::Get().RegisterPainter( this );
}

Tr2Painter::~Tr2Painter()
{
	Clear();
	ReleaseSurface();
	Tr2PainterPool::Get().UnregisterPainter( this );
}

bool Tr2Painter::Initialize()
{
	RebuildGrid();
	return true;
}

bool Tr2Painter::OnModified( Be::Var* value )
{
	if( IsMatch( value, m_boundsMin ) || IsMatch( value, m_boundsMax ) || IsMatch( value, m_metresPerUnit ) || IsMatch( value, m_texelSize ) )
	{
		RebuildGrid();
	}
	return true;
}

uint32_t Tr2Painter::Grid::TopIndex( const uint32_t brick[3] ) const
{
	auto shift = NODE_SIDE_BITS * depth;
	return ( brick[0] >> shift ) + top[0] * ( ( brick[1] >> shift ) + top[1] * ( brick[2] >> shift ) );
}

uint32_t Tr2Painter::Grid::NodeIndex( const uint32_t brick[3], uint32_t level )
{
	auto shift = NODE_SIDE_BITS * level;
	uint32_t mask = NODE_SIDE - 1;
	return ( ( brick[0] >> shift ) & mask ) + NODE_SIDE * ( ( ( brick[1] >> shift ) & mask ) + NODE_SIDE * ( ( brick[2] >> shift ) & mask ) );
}

bool Tr2Painter::HasBounds() const
{
	return m_boundsMax.x > m_boundsMin.x && m_boundsMax.y > m_boundsMin.y && m_boundsMax.z > m_boundsMin.z;
}

void Tr2Painter::TakeOwnerLayout()
{
	// Each is taken once: afterwards it is set, as if by the caller
	bool taken = false;
	if( !( m_metresPerUnit > 0.0f ) && m_ownerMetresPerUnit > 0.0f )
	{
		m_metresPerUnit = m_ownerMetresPerUnit;
		taken = true;
	}
	if( !HasBounds() && m_ownerHasBox )
	{
		m_boundsMin = m_ownerBoundsMin;
		m_boundsMax = m_ownerBoundsMax;
		taken = true;
	}
	if( taken )
	{
		RebuildGrid();
	}
}

void Tr2Painter::RebuildGrid()
{
	// The bricks move, and strokes are in units the metres per unit may have changed, so the paint can't be kept. Strokes
	// waiting for PaintLocalRay are painted on the new grid.
	ClearPaint();
	m_level = 0;
	m_wantsCoarser = false;
	m_grid = MakeGrid( 0, MAX_TOP_ENTRIES );
	m_top.assign( size_t( m_grid.GetTopEntries() ), NO_SLOT );
	// Coarser levels keep their top-level table within level 0's, so the table is allocated for level 0's. ClearPaint
	// freed the table, so none is allocated with the old size.
	m_tableWords = Tr2PainterLayout::PAINTER_HEADER_WORDS + m_grid.GetTopEntries();
}

Tr2Painter::Grid Tr2Painter::MakeGrid( uint32_t level, uint64_t maxTopEntries ) const
{
	if( !( m_metresPerUnit > 0.0f ) || !( m_texelSize > 0.0f ) )
	{
		return Grid();
	}
	Grid grid;
	grid.texel = m_texelSize * float( 1u << level ) / m_metresPerUnit;
	for( int c = 0; c < 3; ++c )
	{
		float extent = m_boundsMax[c] - m_boundsMin[c];
		if( !( extent > 0.0f ) || !std::isfinite( extent ) )
		{
			return Grid();
		}
		if( extent / grid.texel > MAX_TEXELS )
		{
			CCP_LOGERR( "Tr2Painter: bounds are too large for a texel size of %g m; use a larger texelSize", m_texelSize );
			return Grid();
		}
		// Enough bricks that a point at boundsMax still has one
		grid.bricks[c] = uint32_t( std::floor( extent / grid.GetBrickSpan() ) ) + 1;
		grid.origin[c] = m_boundsMin[c];
	}
	// The fewest levels that keep the top-level table within maxTopEntries: each covers NODE_SIDE times as many bricks
	// along each axis as the one below. At most 7 for MAX_TEXELS and MAX_TOP_ENTRIES; a coarser level, under level 0's
	// entry count, takes no more than level 0. maxTopEntries is at least 1, so the loop ends once one entry covers the
	// bricks (by depth 9), well before the shift reaches 64.
	for( grid.depth = 1;; ++grid.depth )
	{
		uint64_t covered = uint64_t( 1 ) << ( NODE_SIDE_BITS * grid.depth );
		uint64_t topEntries = 1;
		for( int c = 0; c < 3; ++c )
		{
			grid.top[c] = uint32_t( ( grid.bricks[c] + covered - 1 ) / covered );
			topEntries *= grid.top[c];
		}
		if( topEntries <= maxTopEntries )
		{
			break;
		}
	}
	grid.valid = true;
	return grid;
}

// --------------------------------------------------------------------------------------
// Level

void Tr2Painter::UpdateLevel( double now )
{
	// The coarsest level whose texel spans at most texelPixels pixels where the owner is nearest; level 0 without a
	// report. Going coarser takes a margin, so the painter doesn't go back and forth at the level's edge.
	uint32_t finer = 0;
	uint32_t coarser = 0;
	if( m_reportedMetresPerPixel > 0.0f && std::isfinite( m_reportedMetresPerPixel ) )
	{
		float wanted = std::log2( m_reportedMetresPerPixel * Tr2PainterPool::Get().GetTexelPixels() / m_texelSize );
		finer = ClampLevel( wanted );
		coarser = ClampLevel( wanted - COARSER_MARGIN );
	}
	if( finer < m_level )
	{
		m_wantsCoarser = false;
		SetLevel( finer );
	}
	else if( coarser <= m_level )
	{
		m_wantsCoarser = false;
	}
	else if( !m_wantsCoarser )
	{
		m_wantsCoarser = true;
		m_coarserSince = now;
	}
	else if( now - m_coarserSince >= COARSER_DELAY )
	{
		m_wantsCoarser = false;
		SetLevel( coarser );
	}
}

void Tr2Painter::SetLevel( uint32_t level )
{
	// The bricks are a cache of the strokes: the pool paints the strokes into the new ones within its budget a frame
	DropBricks();
	m_level = level;
	// The top-level table is a prefix of the one allocated for level 0. Its header changes, so it is uploaded again.
	m_grid = MakeGrid( level, m_tableWords - Tr2PainterLayout::PAINTER_HEADER_WORDS );
	m_top.assign( size_t( m_grid.GetTopEntries() ), NO_SLOT );
	m_tableDirty = true;
}

uint32_t Tr2Painter::GetLevel() const
{
	return m_level;
}

float Tr2Painter::GetLevelTexelSize() const
{
	return m_grid.valid ? m_texelSize * float( 1u << m_level ) : 0.0f;
}

// --------------------------------------------------------------------------------------
// Owner

void Tr2Painter::UpdateOwner( const Matrix& objectToWorld, const Vector3& boxMin, const Vector3& boxMax, Tr2MeshBase* mesh, const PEveSpaceObjectChildVector* children )
{
	m_worldToObject = Inverse( objectToWorld );
	// The surface, as it is now: the opaque areas of the mesh and of the paintable child meshes
	m_ownerGeometry.clear();
	m_ownerAreas.clear();
	if( mesh && mesh->GetGeometryResource() )
	{
		SurfaceGeometry geometry;
		geometry.geometry = mesh->GetGeometryResource();
		EveCollectAreas( TRIBATCHTYPE_OPAQUE, mesh, m_ownerAreas );
		geometry.areaCount = uint32_t( m_ownerAreas.size() );
		if( geometry.areaCount != 0 )
		{
			m_ownerGeometry.push_back( geometry );
		}
	}
	if( children )
	{
		m_childGeometry.clear();
		for( const auto& child : *children )
		{
			child->CollectOwnedGeometry( TRIBATCHTYPE_OPAQUE, IdentityMatrix(), m_childGeometry, m_ownerAreas );
		}
		for( const auto& child : m_childGeometry )
		{
			if( child.paintable && child.areaCount != 0 )
			{
				SurfaceGeometry geometry;
				geometry.geometry = child.geometry;
				geometry.fromObject = Inverse( child.childToObject );
				geometry.areaStart = child.areaStart;
				geometry.areaCount = child.areaCount;
				geometry.mesh = child.owner;
				m_ownerGeometry.push_back( geometry );
			}
		}
	}
	// For the bounds and metresPerUnit left to the owner: its scale, its largest axis's, and its box. BeginFrame takes
	// them on the pool's side, as making the grid frees bricks.
	if( !( m_metresPerUnit > 0.0f ) || !HasBounds() )
	{
		const auto& m = objectToWorld;
		float scale = std::sqrt( std::max( { LengthSq( Vector3( m._11, m._12, m._13 ) ), LengthSq( Vector3( m._21, m._22, m._23 ) ), LengthSq( Vector3( m._31, m._32, m._33 ) ) } ) );
		m_ownerMetresPerUnit = std::isfinite( scale ) ? scale : 0.0f;
		m_ownerHasBox = boxMax.x > boxMin.x && boxMax.y > boxMin.y && boxMax.z > boxMin.z && IsFinite( boxMin ) && IsFinite( boxMax );
		if( m_ownerHasBox )
		{
			m_ownerBoundsMin = boxMin;
			m_ownerBoundsMax = boxMax;
		}
	}
}

void Tr2Painter::ReportVisibility( bool shown, float metresPerPixel )
{
	m_visibilityReported = true;
	m_reportedShown = shown;
	m_reportedMetresPerPixel = metresPerPixel;
}

void Tr2Painter::ReportMeasuredVisibility( bool shown, float metresPerPixel )
{
	ReportVisibility( shown, metresPerPixel > 0.0f ? metresPerPixel : m_reportedMetresPerPixel );
}

bool Tr2Painter::IsShown() const
{
	return !m_visibilityReported || m_reportedShown;
}

double Tr2Painter::GetLastShown() const
{
	return m_lastShown;
}

// --------------------------------------------------------------------------------------
// Surface

bool Tr2Painter::PrepareSurface()
{
	SyncMeshEntries();
	bool same = m_surface.size() == m_ownerGeometry.size();
	for( size_t i = 0; same && i < m_surface.size(); ++i )
	{
		same = m_surface[i].geometry == m_ownerGeometry[i].geometry;
	}
	if( !same )
	{
		// Other geometry is gathered again once it has all loaded
		ReleaseSurface();
		for( const auto& owned : m_ownerGeometry )
		{
			if( !owned.geometry->IsPrepared() )
			{
				return false;
			}
		}
		m_surface = m_ownerGeometry;
		m_surfaceAreas = m_ownerAreas;
		for( auto& geometry : m_surface )
		{
			if( geometry.geometry->IsGood() )
			{
				geometry.geometry->PrepareRayCaster();
			}
			else
			{
				// Kept without areas, so that it isn't gathered again
				geometry.areaCount = 0;
			}
		}
	}
	// The same geometry takes the transforms of the owner's last update, and its mesh's way into the grid
	for( size_t i = 0; i < m_surface.size(); ++i )
	{
		auto& geometry = m_surface[i];
		geometry.fromObject = m_ownerGeometry[i].fromObject;
		auto entry = std::find_if( m_meshEntries.begin(), m_meshEntries.end(), [&]( const MeshEntry& e ) { return e.mesh == geometry.mesh; } );
		geometry.toGrid = entry != m_meshEntries.end() ? entry->toGrid : IdentityMatrix();
	}
	if( !m_grid.valid )
	{
		return false;
	}
	for( auto& geometry : m_surface )
	{
		// Geometry without a ray caster, procedural geometry for one, is cast at the slow way, on the main thread
		if( geometry.areaCount != 0 && !geometry.geometry->IsRayCasterReady() && !geometry.geometry->HasRayCasterPreparationFailed() )
		{
			return false;
		}
	}
	return true;
}

void Tr2Painter::ReleaseSurface()
{
	for( auto& geometry : m_surface )
	{
		if( geometry.areaCount != 0 )
		{
			geometry.geometry->ResetRayCaster();
		}
	}
	m_surface.clear();
	m_surfaceAreas.clear();
}

bool Tr2Painter::ClipToBounds( const Vector3& origin, const Vector3& direction, float& enter, float& leave ) const
{
	enter = -std::numeric_limits<float>::infinity();
	leave = std::numeric_limits<float>::infinity();
	for( int c = 0; c < 3; ++c )
	{
		if( direction[c] == 0.0f )
		{
			// Parallel to the faces across this axis: between them all along, or never
			if( origin[c] < m_boundsMin[c] || origin[c] > m_boundsMax[c] )
			{
				return false;
			}
			continue;
		}
		float t0 = ( m_boundsMin[c] - origin[c] ) / direction[c];
		float t1 = ( m_boundsMax[c] - origin[c] ) / direction[c];
		enter = std::max( enter, std::min( t0, t1 ) );
		leave = std::min( leave, std::max( t0, t1 ) );
	}
	return enter <= leave;
}

bool Tr2Painter::CastRay( const Vector3& origin, const Vector3& direction, float& distance, RayHit& hit )
{
	float enter, leave;
	if( !IsFinite( origin ) || !IsFinite( direction ) || !ClipToBounds( origin, direction, enter, leave ) || leave < 0.0f || enter >= distance )
	{
		return false;
	}
	if( std::none_of( m_surface.begin(), m_surface.end(), []( const SurfaceGeometry& geometry ) { return geometry.areaCount != 0; } ) )
	{
		// The box: from outside, the ray meets it where it enters; from inside, where it leaves, from behind
		bool outside = enter >= 0.0f;
		float t = outside ? enter : leave;
		if( t >= distance )
		{
			return false;
		}
		distance = t;
		hit.painter = outside ? this : nullptr;
		hit.position = origin + direction * t;
		hit.distance = t;
		return true;
	}
	bool found = false;
	for( auto& geometry : m_surface )
	{
		// Not normalized in the geometry's space, so distances there are along direction, as the damage filter has them
		Vector3 localOrigin = TransformCoord( origin, geometry.fromObject );
		Vector3 localDirection = TransformNormal( direction, geometry.fromObject );
		for( uint32_t a = geometry.areaStart; a < geometry.areaStart + geometry.areaCount; ++a )
		{
			const auto& area = m_surfaceAreas[a];
			for( uint32_t index = area.index; index < area.index + area.count; ++index )
			{
				RayCastResult result;
				if( geometry.geometry->GetIntersectionPoints( localOrigin, localDirection, result, index, distance ) )
				{
					distance = result.distance;
					// Opaque areas include alpha cutouts, which may be one-sided: both their sides are fronts
					bool front = area.alphaCutout || ( ( Dot( result.unnormalizedNormal, localDirection ) > 0.0f ) == area.reversed );
					hit.painter = front ? this : nullptr;
					// Into the grid through the mesh's entry, so paint on a moving part stays where it was painted on it
					hit.position = TransformCoord( localOrigin + localDirection * distance, geometry.toGrid );
					hit.distance = distance;
					found = true;
				}
			}
		}
	}
	return found;
}

// --------------------------------------------------------------------------------------
// Painting

BlueStdResult Tr2Painter::PaintLocalRay( Tr2BrushStroke* stroke, Tr2Brush* brush, double age )
{
	TRINITY_STATS_ZONE( "Tr2Painter::PaintLocalRay" );
	if( auto error = Tr2PainterPool::CheckPaintArguments( stroke, brush, age ) )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, error );
	}
	auto& pool = Tr2PainterPool::Get();
	auto start = CcpGetTimestamp();
	ON_BLOCK_EXIT( [&] { pool.CountPaintTime( start ); } );
	PendingRay ray;
	ray.beam = Beam( *stroke );
	ray.brush = brush;
	// A slightly negative age can come from clock skew
	ray.birth = pool.GetPaintTime() - std::max( age, 0.0 );
	m_pendingRays.push_back( ray );
	if( m_pendingRays.size() > MAX_PENDING_RAYS )
	{
		m_pendingRays.pop_front();
	}
	if( PrepareSurface() )
	{
		PaintPendingRays( pool.GetPaintTime() );
	}
	return BlueStdResult();
}

void Tr2Painter::PaintPendingRays( double now )
{
	RayCaster cast = [this]( const Vector3& origin, const Vector3& direction ) {
		RayHit hit;
		float distance = std::numeric_limits<float>::infinity();
		CastRay( origin, direction, distance, hit );
		return hit;
	};
	for( const auto& ray : m_pendingRays )
	{
		PaintBeam( ray.beam, cast, ray.brush, now, ray.birth );
	}
	m_pendingRays.clear();
}

Tr2Painter::Beam::Beam( const Tr2BrushStroke& stroke ) :
	startPosition( stroke.m_startPosition ),
	startDirection( Normalize( stroke.m_startDirection ) ),
	endPosition( stroke.m_endPosition ),
	endDirection( Normalize( stroke.m_endDirection ) )
{
}

uint32_t Tr2Painter::PaintBeam( const Beam& beam, const RayCaster& cast, Tr2Brush* brush, double now, double birth )
{
	bool impact = brush->LeavesImpact();
	bool stain = brush->LeavesStain();
	if( !impact && !stain )
	{
		return 0;
	}
	RayHit start = cast( beam.startPosition, beam.startDirection );
	RayHit end = cast( beam.endPosition, beam.endDirection );
	if( start.painter && start.painter == end.painter )
	{
		// The radius in the painter's object units; the gaps in the space of the beam cast, relative to the start ray
		float radius = std::min( impact ? brush->m_radius : std::numeric_limits<float>::max(), stain ? brush->m_stainRadius : std::numeric_limits<float>::max() );
		float limit = radius / start.painter->m_metresPerUnit;
		Vector3 move = beam.endPosition - beam.startPosition;
		Vector3 spread = move + ( beam.endDirection - beam.startDirection ) * start.distance;
		Vector3 gap = move + beam.endDirection * end.distance - beam.startDirection * start.distance;
		if( LengthSq( end.position - start.position ) <= limit * limit || LengthSq( gap ) <= MAX_JOIN_SPREAD * MAX_JOIN_SPREAD * LengthSq( spread ) )
		{
			return start.painter->PaintSegment( start.position, end.position, brush, now, birth ) ? 1 : 0;
		}
	}
	bool startKept = start.painter && start.painter->PaintSegment( start.position, start.position, brush, now, birth );
	bool endKept = end.painter && end.painter->PaintSegment( end.position, end.position, brush, now, birth );
	if( startKept && endKept && start.painter == end.painter )
	{
		return 1;
	}
	return uint32_t( startKept ) + uint32_t( endKept );
}

bool Tr2Painter::PaintSegment( const Vector3& p0, const Vector3& p1, Tr2Brush* brush, double now, double birth )
{
	if( !m_grid.valid || !IsFinite( p0 ) || !IsFinite( p1 ) )
	{
		return false;
	}

	// Each part is kept only while it shows, and only where it reaches the painter
	Stroke stroke = { p0, p1, brush->m_stainRadius / m_metresPerUnit, uint32_t( brush->m_stainType ), birth + std::min( brush->m_stainTime, Tr2PainterPool::Get().GetMaxStainTime() ) };
	uint32_t range[3][2];
	bool keepsStroke = brush->LeavesStain() && stroke.expiry > now && BrickRange( p0, p1, stroke.radius, range );
	float impactRadius = brush->m_radius / m_metresPerUnit;
	bool keepsImpact = brush->LeavesImpact() && birth + brush->m_time > now && ReachesBounds( p0, p1, impactRadius );
	if( !( keepsStroke || keepsImpact ) || !AcquireTable() )
	{
		return false;
	}
	if( keepsStroke )
	{
		m_strokes.push_back( stroke );
	}
	if( keepsImpact )
	{
		Impact impact;
		impact.p0 = p0;
		impact.p1 = p1;
		impact.radius = impactRadius;
		impact.falloff = std::max( brush->m_falloff, 0.0f );
		impact.type = uint32_t( brush->m_brushType );
		impact.birth = birth;
		impact.end = birth + brush->m_time;
		impact.brush = brush;
		m_impacts.push_back( impact );
	}
	return true;
}

bool Tr2Painter::ReachesBounds( const Vector3& p0, const Vector3& p1, float reach ) const
{
	for( int c = 0; c < 3; ++c )
	{
		if( std::min( p0[c], p1[c] ) - reach > m_boundsMax[c] || std::max( p0[c], p1[c] ) + reach < m_boundsMin[c] )
		{
			return false;
		}
	}
	return true;
}

bool Tr2Painter::BrickRange( const Vector3& p0, const Vector3& p1, float reach, uint32_t range[3][2] ) const
{
	float span = m_grid.GetBrickSpan();
	for( int c = 0; c < 3; ++c )
	{
		float lo = ( std::min( p0[c], p1[c] ) - reach - m_grid.origin[c] ) / span - 1.0f;
		float hi = ( std::max( p0[c], p1[c] ) + reach - m_grid.origin[c] ) / span;
		if( !IndexRange( lo, hi, 0.0f, m_grid.bricks[c] - 1, range[c] ) )
		{
			return false;
		}
	}
	return true;
}

uint32_t Tr2Painter::PaintStrokes( uint32_t budget )
{
	// A stroke lasts at most maxStainTime from now: it may have been kept under a longer one, and the bricks hold expiries
	// on a clock that only reaches that far ahead
	auto& pool = Tr2PainterPool::Get();
	double latest = pool.GetPaintTime() + double( pool.GetMaxStainTime() );
	uint32_t painted = 0;
	while( m_strokesPainted < m_strokes.size() && painted < budget )
	{
		auto& stroke = m_strokes[m_strokesPainted];
		stroke.expiry = std::min( stroke.expiry, latest );
		PaintStroke( stroke );
		++m_strokesPainted;
		++painted;
	}
	return painted;
}

void Tr2Painter::PaintStroke( const Stroke& stroke )
{
	// A stain smaller than the texel still marks the texel nearest it
	float radius = std::max( stroke.radius, MIN_STAIN_TEXELS * m_grid.texel );
	uint32_t range[3][2];
	if( !BrickRange( stroke.p0, stroke.p1, radius, range ) )
	{
		return;
	}
	auto segment = Tr2PainterPool::Get().AddSegment( stroke.p0, stroke.p1, radius );

	// Of the bricks in its box, those it can reach, measured from its start where float is most precise
	float span = m_grid.GetBrickSpan();
	Segment line( stroke.p1 - stroke.p0 );
	float reachToCentre = radius + span * std::sqrt( 3.0f ) * 0.5f;
	uint32_t brick[3];
	for( brick[2] = range[2][0]; brick[2] <= range[2][1]; ++brick[2] )
	{
		for( brick[1] = range[1][0]; brick[1] <= range[1][1]; ++brick[1] )
		{
			for( brick[0] = range[0][0]; brick[0] <= range[0][1]; ++brick[0] )
			{
				Vector3 centre = m_grid.origin - stroke.p0 + Vector3( float( brick[0] ) + 0.5f, float( brick[1] ) + 0.5f, float( brick[2] ) + 0.5f ) * span;
				if( line.Distance2( centre ) <= reachToCentre * reachToCentre )
				{
					PaintBrick( brick, stroke.type, stroke.expiry, segment );
				}
			}
		}
	}
}

void Tr2Painter::PaintBrick( const uint32_t brick[3], uint32_t type, double expiry, uint32_t segment )
{
	auto& pool = Tr2PainterPool::Get();
	auto local = Grid::NodeIndex( brick, 0 );
	auto page = FindPage( brick, false );
	if( page == NO_SLOT || pool.GetEntry( page, local ) == NO_SLOT )
	{
		// The slot before the page: taking it may free other bricks, and the nodes they leave empty on the way here
		auto slot = pool.TakeSlot( expiry );
		page = FindPage( brick, true );
		if( page == NO_SLOT )
		{
			pool.ReturnSlot( slot );
			return;
		}
		pool.PlaceSlot( slot, page, local );
	}
	pool.PaintBrick( page, local, type, expiry, segment );
}

uint32_t Tr2Painter::FindPage( const uint32_t brick[3], bool make )
{
	auto& pool = Tr2PainterPool::Get();
	auto top = m_grid.TopIndex( brick );
	auto node = m_top[top];
	if( node == NO_SLOT )
	{
		if( !make || !pool.HasFreeNodes( m_grid.depth ) )
		{
			return NO_SLOT;
		}
		node = pool.AllocateNode( this, NO_SLOT, top, m_grid.depth - 1, brick );
		m_top[top] = node;
		++m_topUsed;
		m_tableDirty = true;
	}
	for( uint32_t level = m_grid.depth - 1; level > 0; --level )
	{
		auto index = Grid::NodeIndex( brick, level );
		auto child = pool.GetEntry( node, index );
		if( child == NO_SLOT )
		{
			// This level's node and one on each level below it
			if( !make || !pool.HasFreeNodes( level ) )
			{
				return NO_SLOT;
			}
			child = pool.AllocateNode( this, node, index, level - 1, brick );
		}
		node = child;
	}
	return node;
}

void Tr2Painter::DropBricks()
{
	auto& pool = Tr2PainterPool::Get();
	for( auto& node : m_top )
	{
		if( node != NO_SLOT )
		{
			pool.FreeTree( node );
			node = NO_SLOT;
			m_tableDirty = true;
		}
	}
	m_topUsed = 0;
	m_strokesPainted = 0;
}

void Tr2Painter::Clear()
{
	m_pendingRays.clear();
	ClearPaint();
}

void Tr2Painter::ClearPaint()
{
	DropBricks();
	m_strokes.clear();
	m_impacts.clear();
	ReleaseTable();
}

// --------------------------------------------------------------------------------------
// Per frame

void Tr2Painter::BeginFrame( double now )
{
	if( !m_grid.valid )
	{
		TakeOwnerLayout();
	}
	// Every frame, so the ray casters are ready by the time anything is painted
	if( PrepareSurface() )
	{
		PaintPendingRays( now );
	}
	// Expired strokes aren't painted again; their bricks are freed once all the stain in them has expired
	size_t kept = 0;
	size_t paintedKept = 0;
	for( size_t i = 0; i < m_strokes.size(); ++i )
	{
		if( m_strokes[i].expiry > now )
		{
			paintedKept += i < m_strokesPainted ? 1 : 0;
			m_strokes[kept++] = m_strokes[i];
		}
	}
	m_strokes.erase( m_strokes.begin() + kept, m_strokes.end() );
	m_strokesPainted = paintedKept;
	m_impacts.erase( std::remove_if( m_impacts.begin(), m_impacts.end(), [now]( const Impact& impact ) { return impact.end <= now; } ), m_impacts.end() );
	// A hidden painter keeps its level, and how long it has wanted a coarser one
	if( IsShown() )
	{
		m_lastShown = now;
		if( m_grid.valid )
		{
			UpdateLevel( now );
		}
	}
}

void Tr2Painter::PackImpacts( double now, uint32_t regionBase, uint32_t capacity, std::vector<DrawnImpact>& frameImpacts )
{
	uint32_t start = 0;
	uint32_t count = 0;
	if( IsShown() && m_table != NO_SLOT )
	{
		auto room = capacity - uint32_t( frameImpacts.size() );
		count = uint32_t( std::min( { m_impacts.size(), MAX_IMPACTS_DRAWN, size_t( room ) } ) );
		start = count != 0 ? regionBase + uint32_t( frameImpacts.size() ) * IMPACT_WORDS : 0;
		for( size_t i = m_impacts.size() - count; i < m_impacts.size(); ++i )
		{
			const auto& impact = m_impacts[i];
			float age = float( ( now - impact.birth ) / ( impact.end - impact.birth ) );
			auto colour = PackHalf4( impact.type == 0 ? impact.brush->EvaluateColor( age ) : Vector4( 0.0f, 0.0f, 0.0f, 0.0f ) );
			// As Painter.fxh reads it
			DrawnImpact drawn = {};
			drawn.p0 = impact.p0;
			drawn.radius = impact.radius;
			drawn.p1 = impact.p1;
			drawn.falloff = impact.falloff;
			drawn.brushType = impact.type;
			drawn.age = age;
			drawn.colour[0] = uint32_t( colour );
			drawn.colour[1] = uint32_t( colour >> 32 );
			frameImpacts.push_back( drawn );
		}
	}
	if( m_table != NO_SLOT && ( start != m_impactStart || count != m_impactCount ) )
	{
		m_impactStart = start;
		m_impactCount = count;
		// Just these fields of the header: the pool sends uploads to neighbouring words as one
		auto& pool = Tr2PainterPool::Get();
		pool.Upload( m_table + PAINTER_IMPACT_START, 1, &m_impactStart );
		pool.Upload( m_table + PAINTER_IMPACT_COUNT, 1, &m_impactCount );
	}
}

void Tr2Painter::ShiftTimes( double shift )
{
	for( auto& stroke : m_strokes )
	{
		stroke.expiry += shift;
	}
	for( auto& impact : m_impacts )
	{
		impact.birth += shift;
		impact.end += shift;
	}
	for( auto& ray : m_pendingRays )
	{
		ray.birth += shift;
	}
	m_lastShown += shift;
	m_coarserSince += shift;
}

uint32_t Tr2Painter::GetStrokesWaiting() const
{
	return uint32_t( m_strokes.size() - m_strokesPainted );
}

// --------------------------------------------------------------------------------------
// Table

bool Tr2Painter::AcquireTable()
{
	if( m_table == NO_SLOT )
	{
		m_table = Tr2PainterPool::Get().AllocateTable( m_tableWords );
		m_tableDirty = true;
		PlaceMeshEntries();
	}
	return m_table != NO_SLOT;
}

void Tr2Painter::ReleaseTable()
{
	if( m_table != NO_SLOT )
	{
		for( auto& entry : m_meshEntries )
		{
			FreeMeshEntry( entry );
		}
		Tr2PainterPool::Get().FreeTable( m_table, m_tableWords );
		m_table = NO_SLOT;
		m_tableUploaded = false;
		m_impactStart = 0;
		m_impactCount = 0;
	}
}

void Tr2Painter::SyncMeshEntries()
{
	auto geometryOf = [this]( const EveSpaceObjectChild* mesh ) {
		return std::find_if( m_ownerGeometry.begin(), m_ownerGeometry.end(), [mesh]( const SurfaceGeometry& g ) { return g.mesh == mesh; } );
	};
	// The owner's entry, first, always stays
	for( size_t i = 1; i < m_meshEntries.size(); )
	{
		if( geometryOf( m_meshEntries[i].mesh ) == m_ownerGeometry.end() )
		{
			FreeMeshEntry( m_meshEntries[i] );
			m_meshEntries.erase( m_meshEntries.begin() + i );
		}
		else
		{
			++i;
		}
	}
	for( const auto& geometry : m_ownerGeometry )
	{
		bool known = std::any_of( m_meshEntries.begin(), m_meshEntries.end(), [&]( const MeshEntry& e ) { return e.mesh == geometry.mesh; } );
		if( geometry.mesh && !known )
		{
			// Its transform to the owner now, kept: the grid stays where the mesh was when it became paintable
			MeshEntry entry;
			entry.mesh = geometry.mesh;
			entry.toGrid = Inverse( geometry.fromObject );
			m_meshEntries.push_back( entry );
		}
	}
	if( m_table != NO_SLOT )
	{
		PlaceMeshEntries();
	}
}

void Tr2Painter::PlaceMeshEntries()
{
	for( auto& entry : m_meshEntries )
	{
		if( entry.offset == NO_SLOT )
		{
			entry.offset = Tr2PainterPool::Get().AllocateTable( MESH_ENTRY_WORDS );
			entry.uploadedHeader = NO_SLOT;
		}
	}
}

void Tr2Painter::FreeMeshEntry( MeshEntry& entry )
{
	if( entry.offset != NO_SLOT )
	{
		Tr2PainterPool::Get().FreeTable( entry.offset, MESH_ENTRY_WORDS );
		entry.offset = NO_SLOT;
		entry.uploadedHeader = NO_SLOT;
	}
}

void Tr2Painter::UploadTable( bool all )
{
	if( m_table == NO_SLOT )
	{
		return;
	}
	if( m_tableDirty || all )
	{
		UploadHeader();
	}
	UploadMeshEntries( all );
}

void Tr2Painter::UploadMeshEntries( bool all )
{
	// Once the header they point at is there
	if( !m_tableUploaded )
	{
		return;
	}
	for( auto& entry : m_meshEntries )
	{
		if( entry.offset != NO_SLOT && ( all || entry.uploadedHeader != m_table ) )
		{
			const auto& m = entry.toGrid;
			PainterMeshEntry words = { { { m._11, m._12, m._13 }, { m._21, m._22, m._23 }, { m._31, m._32, m._33 }, { m._41, m._42, m._43 } }, m_table };
			if( Tr2PainterPool::Get().Upload( entry.offset, MESH_ENTRY_WORDS, &words ) )
			{
				entry.uploadedHeader = m_table;
			}
		}
	}
}

void Tr2Painter::UploadHeader()
{
	// The header and table Painter.fxh reads
	PainterHeader header = {};
	header.origin = m_grid.origin;
	header.texelsPerUnit = 1.0f / m_grid.texel;
	std::copy_n( m_grid.top, 3, header.topDimensions );
	header.depth = m_grid.depth;
	header.impactStart = m_impactStart;
	header.impactCount = m_impactCount;
	std::vector<uint32_t> words( PAINTER_HEADER_WORDS + m_top.size() );
	memcpy( words.data(), &header, sizeof( header ) );
	for( size_t top = 0; top < m_top.size(); ++top )
	{
		words[PAINTER_HEADER_WORDS + top] = m_top[top] != NO_SLOT ? m_top[top] + 1 : 0;
	}
	m_tableUploaded = Tr2PainterPool::Get().Upload( m_table, uint32_t( words.size() ), words.data() );
	m_tableDirty = !m_tableUploaded;
}

uint32_t Tr2Painter::GetBufferIndex() const
{
	return m_tableUploaded ? m_table : 0;
}

uint32_t Tr2Painter::GetSampleIndex( const EveSpaceObjectChild* mesh ) const
{
	if( !m_tableUploaded )
	{
		return 0;
	}
	for( const auto& entry : m_meshEntries )
	{
		if( entry.mesh == mesh )
		{
			return entry.uploadedHeader == m_table ? entry.offset : 0;
		}
	}
	return 0;
}

void Tr2Painter::OnTopFreed( uint32_t top )
{
	m_top[top] = NO_SLOT;
	--m_topUsed;
	m_tableDirty = true;
}

Vector3 Tr2Painter::GetBrickOrigin( const uint32_t brick[3] ) const
{
	return m_grid.origin + Vector3( float( brick[0] ), float( brick[1] ), float( brick[2] ) ) * m_grid.GetBrickSpan();
}

float Tr2Painter::GetTexel() const
{
	return m_grid.texel;
}

// --------------------------------------------------------------------------------------
// Counts

uint32_t Tr2Painter::GetBrickCount() const
{
	return Tr2PainterPool::Get().CountBricks( this );
}

uint32_t Tr2Painter::GetDepth() const
{
	return m_grid.valid ? m_grid.depth : 0;
}

uint32_t Tr2Painter::GetStrokeCount() const
{
	return uint32_t( m_strokes.size() );
}

uint32_t Tr2Painter::GetImpactCount() const
{
	return uint32_t( m_impacts.size() );
}
