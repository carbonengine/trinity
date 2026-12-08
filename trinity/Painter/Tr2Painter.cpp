// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2Painter.h"
#include "Painter/Tr2PainterPool.h"
#include "Eve/IEveSpaceObject2.h"
#include "include/TriMath.h"
#include "Utilities/BoundingBox.h"

using namespace Tr2PainterLayout;

namespace
{
// Most top-level table entries a painter has: larger bounds get another level of nodes below the table instead. The
// table takes a word per entry in the pool's table region, and each level takes a node more on the way to a brick.
constexpr uint64_t MAX_TOP_ENTRIES = uint64_t( 1 ) << 15;
// Most texels along each axis of the bounds: float positions resolve 1/16 texel there
constexpr float MAX_TEXELS = float( 1 << 20 );
// The coarsest level: its texel is texelSize * 2^MAX_LEVEL
constexpr uint32_t MAX_LEVEL = 8;
// A painter goes coarser only once it has wanted to for COARSER_DELAY seconds, by COARSER_MARGIN levels more than it
// takes to go finer, so a camera moving back and forth doesn't have it paint its strokes again each time
constexpr double COARSER_DELAY = 1.0;
constexpr float COARSER_MARGIN = 0.25f;
// The smallest stain radius, in texels: just over sqrt(3) / 2, the furthest a point can be from the nearest texel, so
// a stain always reaches one
constexpr float MIN_STAIN_TEXELS = 0.87f;
// Most segments waiting for the bounds; more drop the oldest
constexpr size_t MAX_PENDING_SEGMENTS = 1024;

// Whether a box is finite and not inside out; a flat one counts
bool IsBox( const Vector3& min, const Vector3& max )
{
	return IsFinite( min ) && IsFinite( max ) && min.x <= max.x && min.y <= max.y && min.z <= max.z;
}

// A level rounded down to a whole one, from 0 to MAX_LEVEL
uint32_t ClampLevel( float level )
{
	return uint32_t( std::min( std::max( std::floor( level ), 0.0f ), float( MAX_LEVEL ) ) );
}

// The ValueError's message for bad PaintSegment arguments; null when they are good
const char* CheckPaintArguments( const Vector3& p0, const Vector3& p1, const Tr2Brush* brush, double age )
{
	if( !IsFinite( p0 ) || !IsFinite( p1 ) )
	{
		return "p0 and p1 must be finite";
	}
	if( !brush )
	{
		return "brush is None";
	}
	if( !brush->HasValidTypes() )
	{
		return "The brush's brushType and stainType must be 0 to 255";
	}
	if( !std::isfinite( age ) )
	{
		return "age must be finite";
	}
	return nullptr;
}
}

Tr2Painter::Tr2Painter( IRoot* )
{
	// From the start, so the pool's update takes the bounds of painters that haven't been painted yet
	Tr2PainterPool::Get().RegisterPainter( this );
}

Tr2Painter::~Tr2Painter()
{
	Clear();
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

void Tr2Painter::FitOwnerLayout( Vector3 needMin, Vector3 needMax )
{
	// The scale is taken once: afterwards it is set, as if by the caller
	bool taken = false;
	if( !( m_metresPerUnit > 0.0f ) && m_ownerMetresPerUnit > 0.0f )
	{
		m_metresPerUnit = m_ownerMetresPerUnit;
		taken = true;
	}
	if( m_ownerHasBox )
	{
		BoundingBoxUpdate( needMin, needMax, m_ownerBoundsMin, m_ownerBoundsMax );
	}
	if( GrowBounds( needMin, needMax ) || taken )
	{
		RebuildGrid();
	}
}

bool Tr2Painter::GrowBounds( const Vector3& needMin, const Vector3& needMax )
{
	// Nothing needed while the box is inside out, as BoundingBoxInitialize leaves it
	if( !IsBox( needMin, needMax ) )
	{
		return false;
	}
	// Exactly the box while the bounds have no volume, if it has
	if( !HasBounds() )
	{
		if( IsBoundingBoxEmpty( needMin, needMax ) )
		{
			return false;
		}
		m_boundsMin = needMin;
		m_boundsMax = needMax;
		return true;
	}
	// Else with a margin of an eighth of the axis on each side that grew, so a mesh that keeps growing rebuilds the grid
	// (and repaints) seldom
	bool grown = false;
	for( int c = 0; c < 3; ++c )
	{
		float margin = ( std::max( needMax[c], m_boundsMax[c] ) - std::min( needMin[c], m_boundsMin[c] ) ) * 0.125f;
		if( needMin[c] < m_boundsMin[c] )
		{
			m_boundsMin[c] = needMin[c] - margin;
			grown = true;
		}
		if( needMax[c] > m_boundsMax[c] )
		{
			m_boundsMax[c] = needMax[c] + margin;
			grown = true;
		}
	}
	return grown;
}

void Tr2Painter::RebuildGrid()
{
	// The strokes and impacts are in object space, so they keep their size on the object whatever the metres per unit:
	// only the bricks, a cache of the strokes, are dropped, and the pool paints the strokes into the new grid's at the
	// current level. Segments waiting for the bounds are painted on the new grid.
	bool painted = m_table != NO_SLOT;
	ReleaseTable();
	// Coarser levels keep their top-level table within level 0's, so the table is allocated for level 0's. It was freed
	// above, so none is allocated with the old size.
	Grid levelZero = MakeGrid( 0, MAX_TOP_ENTRIES );
	m_tableWords = Tr2PainterLayout::PAINTER_HEADER_WORDS + levelZero.GetTopEntries();
	SetLevel( levelZero.valid ? m_level : 0 );
	// The paint can't be kept without a grid, nor without a table in the pool
	if( painted && !( m_grid.valid && AcquireTable() ) )
	{
		ClearPaint();
	}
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
		SetLevel( coarser );
	}
}

void Tr2Painter::SetLevel( uint32_t level )
{
	// The bricks are a cache of the strokes: the pool paints the strokes into the new ones within its budget a frame
	DropBricks();
	m_level = level;
	m_wantsCoarser = false;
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

void Tr2Painter::UpdateOwner( IEveSpaceObject2& owner, const PEveSpaceObjectChildVector& children )
{
	// The paintable child meshes with opaque areas, as they are now
	m_paintableMeshes.clear();
	for( const auto& child : children )
	{
		child->CollectPaintableMeshes( IdentityMatrix(), m_paintableMeshes );
	}
	// For the metresPerUnit left to the owner: its scale, its largest axis's. BeginFrame takes it on the pool's side, as
	// making the grid frees bricks.
	if( !( m_metresPerUnit > 0.0f ) )
	{
		Matrix m;
		owner.GetLocalToWorldTransform( m );
		float scale = std::sqrt( std::max( { LengthSq( Vector3( m._11, m._12, m._13 ) ), LengthSq( Vector3( m._21, m._22, m._23 ) ), LengthSq( Vector3( m._31, m._32, m._33 ) ) } ) );
		m_ownerMetresPerUnit = std::isfinite( scale ) ? scale : 0.0f;
	}
	// The owner's box, every update: the bounds grow to hold it, and the paintable meshes' boxes, in BeginFrame
	Vector3 boxMin( 0.0f, 0.0f, 0.0f ), boxMax( 0.0f, 0.0f, 0.0f );
	m_ownerHasBox = owner.GetLocalBoundingBox( boxMin, boxMax ) && IsBox( boxMin, boxMax );
	if( m_ownerHasBox )
	{
		m_ownerBoundsMin = boxMin;
		m_ownerBoundsMax = boxMax;
	}
}

void Tr2Painter::ReportVisibility( bool shown, float metresPerPixel )
{
	m_reportedShown = shown;
	if( metresPerPixel > 0.0f )
	{
		m_reportedMetresPerPixel = metresPerPixel;
	}
}

bool Tr2Painter::IsShown() const
{
	return m_reportedShown;
}

double Tr2Painter::GetLastShown() const
{
	return m_lastShown;
}

// --------------------------------------------------------------------------------------
// Painting

BlueStdResult Tr2Painter::PaintSegment( const Vector3& p0, const Vector3& p1, Tr2Brush* brush, double age, bool& kept )
{
	TRINITY_STATS_ZONE( "Tr2Painter::PaintSegment" );
	kept = false;
	if( auto error = CheckPaintArguments( p0, p1, brush, age ) )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, error );
	}
	auto& pool = Tr2PainterPool::Get();
	auto start = CcpGetTimestamp();
	ON_BLOCK_EXIT( [&] { pool.CountPaintTime( start ); } );
	double now = pool.GetPaintTime();
	// A slightly negative age can come from clock skew
	double birth = now - std::max( age, 0.0 );
	if( !m_grid.valid )
	{
		m_pendingSegments.push_back( { p0, p1, brush, birth } );
		if( m_pendingSegments.size() > MAX_PENDING_SEGMENTS )
		{
			m_pendingSegments.pop_front();
		}
		return BlueStdResult();
	}
	// In the order painted
	PaintPendingSegments( now );
	kept = KeepSegment( p0, p1, brush, now, birth );
	return BlueStdResult();
}

void Tr2Painter::PaintPendingSegments( double now )
{
	for( const auto& segment : m_pendingSegments )
	{
		KeepSegment( segment.p0, segment.p1, segment.brush, now, segment.birth );
	}
	m_pendingSegments.clear();
}

bool Tr2Painter::KeepSegment( const Vector3& p0, const Vector3& p1, Tr2Brush* brush, double now, double birth )
{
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
		Tr2PainterImpacts::Impact impact;
		impact.p0 = p0;
		impact.p1 = p1;
		impact.radius = impactRadius;
		impact.falloff = std::max( brush->m_falloff, 0.0f );
		impact.type = uint32_t( brush->m_brushType );
		impact.birth = birth;
		impact.end = birth + brush->m_time;
		impact.brush = brush;
		m_impacts.Add( impact );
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
		pool.PlaceSlot( slot, this, brick, page, local );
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
		node = pool.AllocateNode();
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
			child = pool.AllocateNode();
			pool.SetEntry( node, index, child );
		}
		node = child;
	}
	return node;
}

void Tr2Painter::FreeTree( uint32_t node, uint32_t level )
{
	auto& pool = Tr2PainterPool::Get();
	for( uint32_t index = 0; index < NODE_ENTRIES; ++index )
	{
		auto entry = pool.GetEntry( node, index );
		if( entry == NO_SLOT )
		{
			continue;
		}
		if( level == 0 )
		{
			pool.ReleaseSlot( entry );
		}
		else
		{
			FreeTree( entry, level - 1 );
		}
	}
	pool.FreeNode( node );
}

void Tr2Painter::DropBrick( const uint32_t brick[3] )
{
	// The nodes on the way down to the brick's page, by level. MakeGrid stops by depth 9, where one top-level entry
	// covers the most bricks the bounds hold along an axis.
	static_assert( ( uint64_t( 1 ) << ( NODE_SIDE_BITS * 9 ) ) * BRICK_SPAN >= uint64_t( MAX_TEXELS ) + BRICK_SPAN, "A top-level entry at depth 9 covers MAX_TEXELS" );
	auto& pool = Tr2PainterPool::Get();
	auto top = m_grid.TopIndex( brick );
	uint32_t path[9];
	path[m_grid.depth - 1] = m_top[top];
	for( uint32_t level = m_grid.depth - 1; level > 0; --level )
	{
		path[level - 1] = pool.GetEntry( path[level], Grid::NodeIndex( brick, level ) );
	}
	pool.SetEntry( path[0], Grid::NodeIndex( brick, 0 ), NO_SLOT );
	// Back up, freeing the nodes left empty
	for( uint32_t level = 0; level < m_grid.depth && pool.IsNodeEmpty( path[level] ); ++level )
	{
		pool.FreeNode( path[level] );
		if( level + 1 < m_grid.depth )
		{
			pool.SetEntry( path[level + 1], Grid::NodeIndex( brick, level + 1 ), NO_SLOT );
		}
		else
		{
			m_top[top] = NO_SLOT;
			--m_topUsed;
			m_tableDirty = true;
		}
	}
}

void Tr2Painter::DropBricks()
{
	for( auto& node : m_top )
	{
		if( node != NO_SLOT )
		{
			FreeTree( node, m_grid.depth - 1 );
			node = NO_SLOT;
			m_tableDirty = true;
		}
	}
	m_topUsed = 0;
	m_strokesPainted = 0;
}

void Tr2Painter::Clear()
{
	m_pendingSegments.clear();
	ClearPaint();
}

void Tr2Painter::ClearPaint()
{
	DropBricks();
	m_strokes.clear();
	m_impacts.Clear();
	ReleaseTable();
}

// --------------------------------------------------------------------------------------
// Per frame

void Tr2Painter::BeginFrame( double now )
{
	// The entries first: the bounds grow to hold the meshes where their entries sample them
	Vector3 needMin, needMax;
	BoundingBoxInitialize( needMin, needMax );
	SyncMeshEntries( needMin, needMax );
	FitOwnerLayout( needMin, needMax );
	if( m_grid.valid )
	{
		PaintPendingSegments( now );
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
	m_impacts.Expire( now );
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

uint32_t Tr2Painter::PackImpacts( double now, uint32_t regionBase, uint32_t regionWords, std::vector<uint32_t>& frameWords )
{
	uint32_t start = 0;
	uint32_t count = 0;
	if( IsShown() && m_table != NO_SLOT )
	{
		auto at = uint32_t( frameWords.size() );
		count = m_impacts.Pack( now, m_grid.origin, m_boundsMax - m_grid.origin, regionWords - at, frameWords );
		start = count != 0 ? regionBase + at : 0;
		if( count < m_impacts.GetCountToDraw() )
		{
			Tr2PainterPool::Get().LogImpactRegionFull();
		}
	}
	if( m_table != NO_SLOT && ( start != m_impactStart || count != m_impactCount ) )
	{
		m_impactStart = start;
		m_impactCount = count;
		// Just these fields of the header, which are neighbours
		static_assert( PAINTER_IMPACT_COUNT == PAINTER_IMPACT_START + 1, "impactCount follows impactStart" );
		uint32_t words[2] = { m_impactStart, m_impactCount };
		Tr2PainterPool::Get().Upload( m_table + PAINTER_IMPACT_START, 2, words );
	}
	return count;
}

void Tr2Painter::ShiftTimes( double shift )
{
	for( auto& stroke : m_strokes )
	{
		stroke.expiry += shift;
	}
	m_impacts.ShiftTimes( shift );
	for( auto& segment : m_pendingSegments )
	{
		segment.birth += shift;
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

void Tr2Painter::SyncMeshEntries( Vector3& meshesMin, Vector3& meshesMax )
{
	auto paintableOf = [this]( const EveSpaceObjectChild* mesh ) {
		return std::find_if( m_paintableMeshes.begin(), m_paintableMeshes.end(), [mesh]( const EveChildPaintableMesh& p ) { return p.mesh == mesh; } );
	};
	// The owner's entry, first, always stays
	for( size_t i = 1; i < m_meshEntries.size(); )
	{
		if( paintableOf( m_meshEntries[i].mesh ) == m_paintableMeshes.end() )
		{
			FreeMeshEntry( m_meshEntries[i] );
			m_meshEntries.erase( m_meshEntries.begin() + i );
		}
		else
		{
			++i;
		}
	}
	for( const auto& paintable : m_paintableMeshes )
	{
		if( !paintable.mesh )
		{
			continue;
		}
		auto entry = std::find_if( m_meshEntries.begin(), m_meshEntries.end(), [&]( const MeshEntry& e ) { return e.mesh == paintable.mesh; } );
		if( entry == m_meshEntries.end() )
		{
			// Its transform to the owner now, kept: the grid stays where the mesh was when it became paintable
			MeshEntry added;
			added.mesh = paintable.mesh;
			added.toGrid = paintable.childToObject;
			entry = m_meshEntries.insert( m_meshEntries.end(), added );
		}
		if( paintable.hasBox && IsBox( paintable.boxMin, paintable.boxMax ) )
		{
			Vector3 boxMin = paintable.boxMin;
			Vector3 boxMax = paintable.boxMax;
			BoundingBoxTransform( boxMin, boxMax, entry->toGrid );
			BoundingBoxUpdate( meshesMin, meshesMax, boxMin, boxMax );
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
	return m_impacts.GetCount();
}
