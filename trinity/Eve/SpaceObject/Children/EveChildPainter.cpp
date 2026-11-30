// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "EveChildPainter.h"
#include "Eve/SpaceObject/EveSpaceObject2.h"
#include "Painter/Tr2PainterPool.h"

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

bool IsFinite( const Vector3& a )
{
	return std::isfinite( a.x ) && std::isfinite( a.y ) && std::isfinite( a.z );
}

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

EveChildPainter::EveChildPainter( IRoot* )
{
	// From the start, so the pool's PaintSegment reaches painters that haven't been painted yet
	Tr2PainterPool::Get().RegisterPainter( this );
}

EveChildPainter::~EveChildPainter()
{
	Clear();
	Tr2PainterPool::Get().UnregisterPainter( this );
}

bool EveChildPainter::Initialize()
{
	RebuildGrid();
	return true;
}

bool EveChildPainter::OnModified( Be::Var* value )
{
	if( IsMatch( value, m_boundsMin ) || IsMatch( value, m_boundsMax ) || IsMatch( value, m_metresPerUnit ) || IsMatch( value, m_texelSize ) )
	{
		RebuildGrid();
	}
	return true;
}

uint32_t EveChildPainter::Grid::TopIndex( const uint32_t brick[3] ) const
{
	auto shift = NODE_SIDE_BITS * depth;
	return ( brick[0] >> shift ) + top[0] * ( ( brick[1] >> shift ) + top[1] * ( brick[2] >> shift ) );
}

uint32_t EveChildPainter::Grid::NodeIndex( const uint32_t brick[3], uint32_t level )
{
	auto shift = NODE_SIDE_BITS * level;
	uint32_t mask = NODE_SIDE - 1;
	return ( ( brick[0] >> shift ) & mask ) + NODE_SIDE * ( ( ( brick[1] >> shift ) & mask ) + NODE_SIDE * ( ( brick[2] >> shift ) & mask ) );
}

bool EveChildPainter::HasBounds() const
{
	return m_boundsMax.x > m_boundsMin.x && m_boundsMax.y > m_boundsMin.y && m_boundsMax.z > m_boundsMin.z;
}

void EveChildPainter::TakeOwnerLayout()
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

void EveChildPainter::RebuildGrid()
{
	// The bricks move, and strokes are in units the metres per unit may have changed, so the paint can't be kept
	Clear();
	m_level = 0;
	m_wantsCoarser = false;
	m_grid = MakeGrid( 0, MAX_TOP_ENTRIES );
	m_top.assign( size_t( m_grid.GetTopEntries() ), NO_SLOT );
	// Coarser levels keep their top-level table within level 0's, so the table is allocated for level 0's. Clear freed
	// the table, so none is allocated with the old size.
	m_tableWords = Tr2PainterLayout::PAINTER_HEADER_WORDS + m_grid.GetTopEntries();
}

EveChildPainter::Grid EveChildPainter::MakeGrid( uint32_t level, uint64_t maxTopEntries ) const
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
			CCP_LOGERR( "EveChildPainter: bounds are too large for a texel size of %g m; use a larger texelSize", m_texelSize );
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

void EveChildPainter::UpdateLevel( double now )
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

void EveChildPainter::SetLevel( uint32_t level )
{
	// The bricks are a cache of the strokes: the pool paints the strokes into the new ones within its budget a frame
	DropBricks();
	m_level = level;
	// The top-level table is a prefix of the one allocated for level 0. Its header changes, so it is uploaded again.
	m_grid = MakeGrid( level, m_tableWords - Tr2PainterLayout::PAINTER_HEADER_WORDS );
	m_top.assign( size_t( m_grid.GetTopEntries() ), NO_SLOT );
	m_tableDirty = true;
}

uint32_t EveChildPainter::GetLevel() const
{
	return m_level;
}

float EveChildPainter::GetLevelTexelSize() const
{
	return m_grid.valid ? m_texelSize * float( 1u << m_level ) : 0.0f;
}

// --------------------------------------------------------------------------------------
// Owner

void EveChildPainter::UpdateAsyncronous( const EveUpdateContext&, const EveChildUpdateParams& params )
{
	if( params.spaceObjectParent )
	{
		// The owner's, not the parent child's: its shaders sample the paint in its object space
		Matrix objectToWorld;
		params.spaceObjectParent->GetLocalToWorldTransform( objectToWorld );
		m_worldToObject = Inverse( objectToWorld );
		// For the bounds and metresPerUnit left to the owner: its scale, its largest axis's, and its box. BeginFrame takes
		// them on the pool's side, as making the grid frees bricks.
		if( !( m_metresPerUnit > 0.0f ) || !HasBounds() )
		{
			const auto& m = objectToWorld;
			float scale = std::sqrt( std::max( { LengthSq( Vector3( m._11, m._12, m._13 ) ), LengthSq( Vector3( m._21, m._22, m._23 ) ), LengthSq( Vector3( m._31, m._32, m._33 ) ) } ) );
			m_ownerMetresPerUnit = std::isfinite( scale ) ? scale : 0.0f;
			Vector3 boxMin, boxMax;
			m_ownerHasBox = params.spaceObjectParent->GetLocalBoundingBox( boxMin, boxMax ) && boxMax.x > boxMin.x && boxMax.y > boxMin.y && boxMax.z > boxMin.z && IsFinite( boxMin ) && IsFinite( boxMax );
			if( m_ownerHasBox )
			{
				m_ownerBoundsMin = boxMin;
				m_ownerBoundsMax = boxMax;
			}
		}
	}
	// The owner forgets its painter before updating its children, so it has none once the painter is removed
	if( auto owner = dynamic_cast<EveSpaceObject2*>( params.spaceObjectParent ) )
	{
		float metresPerPixel = 0.0f;
		bool shown = owner->AttachPainter( GetBufferIndex(), metresPerPixel );
		// No view measured it (the first frame after attaching, say): keep the last measure rather than go to level 0
		ReportVisibility( shown, metresPerPixel > 0.0f ? metresPerPixel : m_reportedMetresPerPixel );
	}
}

void EveChildPainter::ReportVisibility( bool shown, float metresPerPixel )
{
	m_visibilityReported = true;
	m_reportedShown = shown;
	m_reportedMetresPerPixel = metresPerPixel;
}

bool EveChildPainter::IsShown() const
{
	return !m_visibilityReported || m_reportedShown;
}

double EveChildPainter::GetLastShown() const
{
	return m_lastShown;
}

// --------------------------------------------------------------------------------------
// Painting

bool EveChildPainter::PaintSegment( const Vector3& worldP0, const Vector3& worldP1, Tr2Brush* brush, double now, double birth )
{
	if( !m_grid.valid )
	{
		return false;
	}
	// Through the owner's transform as of its last update, the one a caller sees between frames
	Vector3 p0 = TransformCoord( worldP0, m_worldToObject );
	Vector3 p1 = TransformCoord( worldP1, m_worldToObject );
	if( !IsFinite( p0 ) || !IsFinite( p1 ) )
	{
		// An owner scaled to nothing has no object space to paint in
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

bool EveChildPainter::ReachesBounds( const Vector3& p0, const Vector3& p1, float reach ) const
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

bool EveChildPainter::BrickRange( const Vector3& p0, const Vector3& p1, float reach, uint32_t range[3][2] ) const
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

uint32_t EveChildPainter::PaintStrokes( uint32_t budget )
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

void EveChildPainter::PaintStroke( const Stroke& stroke )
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

void EveChildPainter::PaintBrick( const uint32_t brick[3], uint32_t type, double expiry, uint32_t segment )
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

uint32_t EveChildPainter::FindPage( const uint32_t brick[3], bool make )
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

void EveChildPainter::DropBricks()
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

void EveChildPainter::Clear()
{
	DropBricks();
	m_strokes.clear();
	m_impacts.clear();
	ReleaseTable();
}

// --------------------------------------------------------------------------------------
// Per frame

void EveChildPainter::BeginFrame( double now )
{
	if( !m_grid.valid )
	{
		TakeOwnerLayout();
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

void EveChildPainter::PackImpacts( double now, uint32_t regionBase, uint32_t capacity, std::vector<uint32_t>& words )
{
	using Tr2PainterLayout::IMPACT_WORDS;
	uint32_t start = 0;
	uint32_t count = 0;
	if( IsShown() && m_table != NO_SLOT )
	{
		auto room = capacity - uint32_t( words.size() / IMPACT_WORDS );
		count = uint32_t( std::min( { m_impacts.size(), MAX_IMPACTS_DRAWN, size_t( room ) } ) );
		start = count != 0 ? regionBase + uint32_t( words.size() ) : 0;
		for( size_t i = m_impacts.size() - count; i < m_impacts.size(); ++i )
		{
			const auto& impact = m_impacts[i];
			float age = float( ( now - impact.birth ) / ( impact.end - impact.birth ) );
			auto colour = PackHalf4( impact.type == 0 ? impact.brush->EvaluateColor( age ) : Vector4( 0.0f, 0.0f, 0.0f, 0.0f ) );
			// As Painter.fxh reads it
			uint32_t packed[IMPACT_WORDS] = {
				FloatBits( impact.p0.x ),
				FloatBits( impact.p0.y ),
				FloatBits( impact.p0.z ),
				FloatBits( impact.radius ),
				FloatBits( impact.p1.x ),
				FloatBits( impact.p1.y ),
				FloatBits( impact.p1.z ),
				FloatBits( impact.falloff ),
				impact.type,
				FloatBits( age ),
				uint32_t( colour ),
				uint32_t( colour >> 32 ),
			};
			words.insert( words.end(), std::begin( packed ), std::end( packed ) );
		}
	}
	if( m_table != NO_SLOT && ( start != m_impactStart || count != m_impactCount ) )
	{
		m_impactStart = start;
		m_impactCount = count;
		uint32_t header[2] = { start, count };
		Tr2PainterPool::Get().Upload( m_table + Tr2PainterLayout::PAINTER_IMPACT_START, 2, header );
	}
}

void EveChildPainter::ShiftTimes( double shift )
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
	m_lastShown += shift;
	m_coarserSince += shift;
}

uint32_t EveChildPainter::GetStrokesWaiting() const
{
	return uint32_t( m_strokes.size() - m_strokesPainted );
}

// --------------------------------------------------------------------------------------
// Table

bool EveChildPainter::AcquireTable()
{
	if( m_table == NO_SLOT )
	{
		m_table = Tr2PainterPool::Get().AllocateTable( m_tableWords );
		m_tableDirty = true;
	}
	return m_table != NO_SLOT;
}

void EveChildPainter::ReleaseTable()
{
	if( m_table != NO_SLOT )
	{
		Tr2PainterPool::Get().FreeTable( m_table, m_tableWords );
		m_table = NO_SLOT;
		m_tableUploaded = false;
		m_impactStart = 0;
		m_impactCount = 0;
	}
}

void EveChildPainter::UploadTable( bool all )
{
	if( m_table == NO_SLOT || !( m_tableDirty || all ) )
	{
		return;
	}
	// The header and table Painter.fxh reads
	std::vector<uint32_t> words( Tr2PainterLayout::PAINTER_HEADER_WORDS + m_top.size() );
	for( uint32_t c = 0; c < 3; ++c )
	{
		words[c] = FloatBits( m_grid.origin[c] );
		words[4 + c] = m_grid.top[c];
	}
	words[3] = FloatBits( 1.0f / m_grid.texel );
	words[PAINTER_DEPTH] = m_grid.depth;
	words[PAINTER_IMPACT_START] = m_impactStart;
	words[PAINTER_IMPACT_START + 1] = m_impactCount;
	for( size_t top = 0; top < m_top.size(); ++top )
	{
		words[Tr2PainterLayout::PAINTER_HEADER_WORDS + top] = m_top[top] != NO_SLOT ? m_top[top] + 1 : 0;
	}
	m_tableUploaded = Tr2PainterPool::Get().Upload( m_table, uint32_t( words.size() ), words.data() );
	m_tableDirty = !m_tableUploaded;
}

uint32_t EveChildPainter::GetBufferIndex() const
{
	return m_tableUploaded ? m_table : 0;
}

void EveChildPainter::OnTopFreed( uint32_t top )
{
	m_top[top] = NO_SLOT;
	--m_topUsed;
	m_tableDirty = true;
}

Vector3 EveChildPainter::GetBrickOrigin( const uint32_t brick[3] ) const
{
	return m_grid.origin + Vector3( float( brick[0] ), float( brick[1] ), float( brick[2] ) ) * m_grid.GetBrickSpan();
}

float EveChildPainter::GetTexel() const
{
	return m_grid.texel;
}

// --------------------------------------------------------------------------------------
// Counts

uint32_t EveChildPainter::GetBrickCount() const
{
	return Tr2PainterPool::Get().CountBricks( this );
}

uint32_t EveChildPainter::GetDepth() const
{
	return m_grid.valid ? m_grid.depth : 0;
}

uint32_t EveChildPainter::GetStrokeCount() const
{
	return uint32_t( m_strokes.size() );
}

uint32_t EveChildPainter::GetImpactCount() const
{
	return uint32_t( m_impacts.size() );
}
