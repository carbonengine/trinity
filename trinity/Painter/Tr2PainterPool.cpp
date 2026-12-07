// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterPool.h"
#include "Painter/Tr2Painter.h"
#include "include/TriMath.h"
#include "Painter/Tr2Brush.h"
#include "Painter/Tr2BrushStroke.h"
#include "Shader/Tr2Effect.h"
#include "Tr2Renderer.h"
#include "Tr2VariableStore.h"

#include <tuple>

using namespace Tr2PainterLayout;

// Per frame
CCP_STATS_DECLARE( painterPaintTime, "Trinity/Painter/PaintTime", true, CST_TIME, "Per-frame CPU time of paint calls: the pool's PaintRay and painters' PaintLocalRay" );
CCP_STATS_DECLARE( painterUpdateTime, "Trinity/Painter/UpdateTime", true, CST_TIME, "Per-frame CPU time of the painter pool's update: strokes into bricks, uploads and the Splat dispatch" );
CCP_STATS_DECLARE( painterSegments, "Trinity/Painter/Segments", true, CST_COUNTER_LOW, "Stroke segments going into bricks per frame, new or painted again" );
CCP_STATS_DECLARE( painterSplatBricks, "Trinity/Painter/SplatBricks", true, CST_COUNTER_LOW, "Bricks the Splat pass painted per frame" );
CCP_STATS_DECLARE( painterBytesUploaded, "Trinity/Painter/BytesUploaded", true, CST_COUNTER_HIGH, "Bytes sent to the GPU per frame: buffer updates and the Splat input" );
CCP_STATS_DECLARE( painterEvictedBricks, "Trinity/Painter/EvictedBricks", true, CST_COUNTER_LOW, "Stain bricks evicted per frame, as no slot was free" );
CCP_STATS_DECLARE( painterPaletteEvictions, "Trinity/Painter/PaletteEvictions", true, CST_COUNTER_LOW, "Stains lost per frame from bricks whose palette was full" );
// What the pool holds, at the end of each update
CCP_STATS_DECLARE( painterPainters, "Trinity/Painter/Painters", false, CST_COUNTER_LOW, "Tr2Painters" );
CCP_STATS_DECLARE( painterStainBricks, "Trinity/Painter/StainBricks", false, CST_COUNTER_LOW, "Stain bricks in use" );
CCP_STATS_DECLARE( painterNodes, "Trinity/Painter/Nodes", false, CST_COUNTER_LOW, "Tree nodes in use" );
CCP_STATS_DECLARE( painterTableWords, "Trinity/Painter/TableWords", false, CST_COUNTER_HIGH, "Table words in use: painters' headers and top-level tables" );
CCP_STATS_DECLARE( painterStrokes, "Trinity/Painter/Strokes", false, CST_COUNTER_LOW, "Strokes kept, their stain not yet expired" );
CCP_STATS_DECLARE( painterStrokesWaiting, "Trinity/Painter/StrokesWaiting", false, CST_COUNTER_LOW, "Strokes not yet painted into bricks" );
CCP_STATS_DECLARE( painterImpacts, "Trinity/Painter/Impacts", false, CST_COUNTER_LOW, "Impacts drawn" );
CCP_STATS_DECLARE( painterBufferBytes, "Trinity/Painter/BufferBytes", false, CST_MEMORY, "Size of the paint buffer (0 while it doesn't exist)" );

namespace
{
const char* const EFFECT_PATH = "res:/graphics/effect/managed/space/system/painter.fx";

// Most strokes painted into the bricks a frame, so painting a painter's strokes again when it is shown is spread over
// frames rather than stalling one
constexpr uint32_t STROKES_PER_FRAME = 4096;

uint64_t NanosecondsSince( uint64_t timestamp )
{
	return uint64_t( double( CcpGetTimestamp() - timestamp ) * 1e9 / double( CcpGetTimestampFrequency() ) );
}

// Never destroyed, like the global variable store; the device releases its buffers
RootNoLock<Tr2PainterPool>* g_pool = nullptr;
}

// --------------------------------------------------------------------------------------
// Construction

Tr2PainterPool::Tr2PainterPool( IRoot* )
{
	m_gpuBuffer.CreateInstance();
	m_gpuInput.CreateInstance();
	// Consumers declare PainterData with AutoRegister, so they find it in the global store
	GlobalStore().RegisterVariable( "PainterData", static_cast<ITr2GpuBuffer*>( m_gpuBuffer ) );
	// The Splat pass finds its buffers in a store of its own
	m_variables.CreateInstance();
	m_variables->RegisterVariable( "PainterData", static_cast<ITr2GpuBuffer*>( m_gpuBuffer ) );
	m_variables->RegisterVariable( "PainterInput", static_cast<ITr2GpuBuffer*>( m_gpuInput ) );
	m_effect.CreateInstance();
	m_effect->StartUpdate();
	m_effect->SetEffectPathName( EFFECT_PATH );
	m_effect->SetVariableStore( m_variables );
	m_effect->EndUpdate();
	ResetAll();
	if( BeOS )
	{
		BeOS->RegisterForSimTimeRebase( this );
	}
}

Tr2PainterPool::~Tr2PainterPool()
{
	if( BeOS )
	{
		BeOS->UnregisterForSimTimeRebase( this );
	}
}

Tr2PainterPool& Tr2PainterPool::Get()
{
	if( !g_pool )
	{
		g_pool = new RootNoLock<Tr2PainterPool>();
	}
	return *g_pool;
}

Tr2PainterPool* Tr2PainterPool::GetIfCreated()
{
	return g_pool;
}

double Tr2PainterPool::SimTimeToSeconds( Be::Time simTime )
{
	return double( simTime ) / 10000000.0;
}

double Tr2PainterPool::GetPaintTime() const
{
	if( m_hasTime )
	{
		return m_now;
	}
	return BeOS ? SimTimeToSeconds( BeOS->GetInfo()->mSimTime ) : 0.0;
}

void Tr2PainterPool::RegisterPainter( Tr2Painter* painter )
{
	m_painters.push_back( painter );
}

void Tr2PainterPool::UnregisterPainter( Tr2Painter* painter )
{
	m_painters.erase( std::remove( m_painters.begin(), m_painters.end(), painter ), m_painters.end() );
}

void Tr2PainterPool::CountPaintTime( uint64_t startTimestamp )
{
	auto nanoseconds = NanosecondsSince( startTimestamp );
	m_paintNanoseconds += nanoseconds;
	g_ccpStatistics_painterPaintTime.Add( double( nanoseconds ) * 1e-9 );
}

void Tr2PainterPool::CountUpload( uint64_t bytes )
{
	m_bytesUploaded += bytes;
	CCP_STATS_ADD( painterBytesUploaded, bytes );
}

// --------------------------------------------------------------------------------------
// Painting

BlueStdResult Tr2PainterPool::PaintRay( Tr2BrushStroke* stroke, Tr2Brush* brush, double age, uint32_t& painted )
{
	TRINITY_STATS_ZONE( "Tr2PainterPool::PaintRay" );
	painted = 0;
	if( auto error = CheckPaintArguments( stroke, brush, age ) )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, error );
	}
	auto start = CcpGetTimestamp();
	ON_BLOCK_EXIT( [&] { CountPaintTime( start ); } );
	// A slightly negative age can come from clock skew
	double now = GetPaintTime();
	double birth = now - std::max( age, 0.0 );
	std::vector<Tr2Painter*> painters;
	for( auto painter : m_painters )
	{
		if( painter->PrepareSurface() )
		{
			painters.push_back( painter );
		}
	}
	// Each painter takes the ray through its owner's transform as of the owner's last update. The direction isn't
	// normalized there, so distances along it are the same for every painter, and the nearest hit wins.
	Tr2Painter::RayCaster cast = [&painters]( const Vector3& origin, const Vector3& direction ) {
		Tr2Painter::RayHit hit;
		float distance = std::numeric_limits<float>::infinity();
		for( auto painter : painters )
		{
			painter->CastRay( TransformCoord( origin, painter->m_worldToObject ), TransformNormal( direction, painter->m_worldToObject ), distance, hit );
		}
		return hit;
	};
	painted = Tr2Painter::PaintBeam( Tr2Painter::Beam( *stroke ), cast, brush, now, birth );
	return BlueStdResult();
}

const char* Tr2PainterPool::CheckPaintArguments( const Tr2BrushStroke* stroke, const Tr2Brush* brush, double age )
{
	if( !stroke )
	{
		return "stroke is None";
	}
	if( !stroke->IsValid() )
	{
		return "The stroke's positions must be finite, and its directions finite and not zero";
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

// --------------------------------------------------------------------------------------
// Capacities, stain times and stats

void Tr2PainterPool::ResetAll()
{
	m_nodeBase = POOL_HEADER_WORDS;
	m_stainBase = m_nodeBase + m_nodeCapacity * NODE_ENTRIES;
	m_tableBase = m_stainBase + m_stainCapacity * STAIN_SLOT_WORDS;
	m_impactBase = m_tableBase + m_tableCapacity;
	// SetCapacities keeps this within MAX_BUFFER_WORDS
	m_bufferWords = m_impactBase + m_impactCapacity * IMPACT_WORDS;

	m_slots.assign( m_stainCapacity, Slot() );
	m_slotOrder.clear();
	m_freeSlots.resize( m_stainCapacity );
	for( uint32_t i = 0; i < m_stainCapacity; ++i )
	{
		// Popped from the back, so slot 0 goes first
		m_freeSlots[i] = m_stainCapacity - 1 - i;
	}
	m_dirtyPalettes.clear();
	m_nodes.assign( m_nodeCapacity, Node() );
	m_nodeEntries.assign( size_t( m_nodeCapacity ) * NODE_ENTRIES, 0u );
	m_freeNodes.resize( m_nodeCapacity );
	for( uint32_t i = 0; i < m_nodeCapacity; ++i )
	{
		m_freeNodes[i] = m_nodeCapacity - 1 - i;
	}
	m_dirtyNodes.clear();
	m_freeTable.clear();
	m_freeTable.emplace( m_tableBase, m_tableCapacity );
	m_tableUsed = 0;
	m_segments.clear();
	m_hits.clear();
}

BlueStdResult Tr2PainterPool::SetCapacities( uint32_t stainBricks, uint32_t nodes, uint32_t tableWords, uint32_t impacts )
{
	if( stainBricks == 0 )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "Stain brick capacity must be at least 1" );
	}
	if( nodes == 0 || nodes > MAX_NODES )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "Node capacity must be between 1 and 1048575" );
	}
	uint64_t words = POOL_HEADER_WORDS + uint64_t( nodes ) * NODE_ENTRIES + uint64_t( stainBricks ) * STAIN_SLOT_WORDS + tableWords + uint64_t( impacts ) * IMPACT_WORDS;
	if( words > MAX_BUFFER_WORDS )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "Capacities need more than 2^27 words of buffer; lower them" );
	}
	if( m_freeNodes.size() != m_nodes.size() || m_tableUsed != 0 )
	{
		return BlueStdResult( BLUE_STD_RESULT_RUNTIME_ERROR, "Capacities can only change while no painter holds a table; clear the painters first" );
	}
	m_stainCapacity = stainBricks;
	m_nodeCapacity = nodes;
	m_tableCapacity = tableWords;
	m_impactCapacity = impacts;
	ResetAll();
	// Recreated at the new size on the next update
	DropBuffers();
	return BlueStdResult();
}

BlueStdResult Tr2PainterPool::SetStainTimes( float maxStainTime, float fadeTime )
{
	if( !( maxStainTime > 0.0f ) || !std::isfinite( maxStainTime ) || !( fadeTime >= 0.0f ) || !std::isfinite( fadeTime ) )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "maxStainTime must be above 0, and fadeTime 0 or above" );
	}
	// The bricks hold expiries on the clock, which a new step would move
	if( maxStainTime != m_maxStainTime && m_freeNodes.size() != m_nodes.size() )
	{
		return BlueStdResult( BLUE_STD_RESULT_RUNTIME_ERROR, "maxStainTime can only change while no painter holds bricks; clear the painters first" );
	}
	m_maxStainTime = maxStainTime;
	m_stainFadeTime = fadeTime;
	m_stainStep = double( maxStainTime ) / MAX_STAIN_STEPS;
	return BlueStdResult();
}

float Tr2PainterPool::GetMaxStainTime() const
{
	return m_maxStainTime;
}

float Tr2PainterPool::GetStainFadeTime() const
{
	return m_stainFadeTime;
}

BlueStdResult Tr2PainterPool::SetTexelPixels( float texelPixels )
{
	if( !( texelPixels > 0.0f ) || !std::isfinite( texelPixels ) )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "texelPixels must be above 0 and finite" );
	}
	// Painters take it at the next update
	m_texelPixels = texelPixels;
	return BlueStdResult();
}

float Tr2PainterPool::GetTexelPixels() const
{
	return m_texelPixels;
}

void Tr2PainterPool::CountStrokes( uint64_t& strokes, uint64_t& strokesWaiting ) const
{
	strokes = 0;
	strokesWaiting = 0;
	for( auto painter : m_painters )
	{
		strokes += painter->GetStrokeCount();
		strokesWaiting += painter->GetStrokesWaiting();
	}
}

uint64_t Tr2PainterPool::GetBufferBytes() const
{
	return m_buffer.IsValid() ? uint64_t( m_bufferWords ) * sizeof( uint32_t ) : 0;
}

std::map<std::string, uint64_t> Tr2PainterPool::GetStats() const
{
	uint64_t strokes;
	uint64_t strokesWaiting;
	CountStrokes( strokes, strokesWaiting );
	std::map<std::string, uint64_t> stats{
		{ "stainBricksCapacity", m_stainCapacity },
		{ "stainBricksUsed", m_slotOrder.size() },
		{ "evictedStainBricks", m_evicted },
		{ "droppedHiddenPainters", m_droppedHiddenPainters },
		{ "nodesCapacity", m_nodes.size() },
		{ "nodesUsed", m_nodes.size() - m_freeNodes.size() },
		{ "tableWordsCapacity", m_tableCapacity },
		{ "tableWordsUsed", m_tableUsed },
		{ "impactsCapacity", m_impactCapacity },
		{ "impactsDrawn", m_impactsDrawn },
		{ "bufferBytes", GetBufferBytes() },
		{ "painters", m_painters.size() },
		{ "strokes", strokes },
		{ "strokesWaiting", strokesWaiting },
		{ "droppedBricks", m_droppedBricks },
		{ "segmentsQueued", m_segments.size() },
		{ "segmentsTotal", m_segmentsTotal },
		{ "jobsTotal", m_jobsTotal },
		{ "bytesUploadedTotal", m_bytesUploaded },
		{ "paletteMerges", m_paletteMerges },
		{ "paletteEvictions", m_paletteEvictions },
		{ "framesTotal", m_framesTotal },
		{
			"paintMicrosecondsTotal",
			m_paintNanoseconds / 1000,
		},
		{ "updateMicrosecondsTotal", m_updateNanoseconds / 1000 }
	};
	return stats;
}

// --------------------------------------------------------------------------------------
// Clock

double Tr2PainterPool::ToStainSteps( double time ) const
{
	return ( time - m_stainClockOrigin ) / m_stainStep;
}

void Tr2PainterPool::OnSimClockRebase( Be::Time oldTime, Be::Time newTime )
{
	// Move every stored time with the clock, so paint keeps the age it had; the stain clock's origin moves too, so the
	// steps the bricks hold still mean the same times
	double shift = SimTimeToSeconds( newTime ) - SimTimeToSeconds( oldTime );
	if( m_hasTime )
	{
		m_now += shift;
	}
	m_stainClockOrigin += shift;
	m_slotOrder.clear();
	for( uint32_t slot = 0; slot < m_slots.size(); ++slot )
	{
		if( m_slots[slot].page != NO_SLOT )
		{
			m_slots[slot].expiry += shift;
			for( auto& expiry : m_slots[slot].entryExpiry )
			{
				expiry += shift;
			}
			m_slotOrder.emplace( m_slots[slot].expiry, slot );
		}
	}
	for( auto painter : m_painters )
	{
		painter->ShiftTimes( shift );
	}
}

// --------------------------------------------------------------------------------------
// Table region

uint32_t Tr2PainterPool::AllocateTable( uint32_t words )
{
	// First fit
	for( auto it = m_freeTable.begin(); it != m_freeTable.end(); ++it )
	{
		if( it->second >= words )
		{
			auto offset = it->first;
			auto remaining = it->second - words;
			m_freeTable.erase( it );
			if( remaining != 0 )
			{
				m_freeTable.emplace( offset + words, remaining );
			}
			m_tableUsed += words;
			return offset;
		}
	}
	if( !m_tableFullLogged )
	{
		CCP_LOGERR( "Tr2Painter: the painter pool's table region has no room for a %u-word table, so that painter paints nothing; raise tableWords with SetCapacities, or use a larger texelSize", words );
		m_tableFullLogged = true;
	}
	return NO_SLOT;
}

void Tr2PainterPool::FreeTable( uint32_t offset, uint32_t words )
{
	m_tableFullLogged = false;
	m_tableUsed -= words;
	// Merge with the free ranges on either side
	auto next = m_freeTable.lower_bound( offset );
	if( next != m_freeTable.end() && offset + words == next->first )
	{
		words += next->second;
		next = m_freeTable.erase( next );
	}
	if( next != m_freeTable.begin() && std::prev( next )->first + std::prev( next )->second == offset )
	{
		std::prev( next )->second += words;
		return;
	}
	m_freeTable.emplace( offset, words );
}

// --------------------------------------------------------------------------------------
// Nodes

bool Tr2PainterPool::HasFreeNodes( uint32_t count ) const
{
	return m_freeNodes.size() >= count;
}

uint32_t Tr2PainterPool::AllocateNode( Tr2Painter* painter, uint32_t parent, uint32_t index, uint32_t level, const uint32_t brick[3] )
{
	auto node = m_freeNodes.back();
	m_freeNodes.pop_back();
	auto& n = m_nodes[node];
	n.painter = painter;
	n.parent = parent;
	n.index = index;
	n.level = level;
	// It covers NODE_SIDE^(level + 1) bricks along each axis
	auto shift = NODE_SIDE_BITS * ( level + 1 );
	for( int c = 0; c < 3; ++c )
	{
		n.brick[c] = ( brick[c] >> shift ) << shift;
	}
	n.used = 0;
	// Its entries are all 0 since it was freed: uploaded before the GPU reaches it through the entry above
	m_dirtyNodes.insert( node );
	if( parent != NO_SLOT )
	{
		SetEntry( parent, index, node );
	}
	return node;
}

void Tr2PainterPool::FreeNode( uint32_t node )
{
	// Cleared now and uploaded when it is taken again: the entry above it goes, so the GPU doesn't read it meanwhile
	std::fill_n( m_nodeEntries.begin() + size_t( node ) * NODE_ENTRIES, NODE_ENTRIES, 0u );
	m_nodes[node].painter = nullptr;
	m_nodes[node].used = 0;
	++m_nodes[node].generation;
	m_freeNodes.push_back( node );
}

void Tr2PainterPool::FreeTree( uint32_t node )
{
	for( uint32_t index = 0; index < NODE_ENTRIES; ++index )
	{
		auto entry = GetEntry( node, index );
		if( entry == NO_SLOT )
		{
			continue;
		}
		if( m_nodes[node].level == 0 )
		{
			ReleaseSlot( entry );
		}
		else
		{
			FreeTree( entry );
		}
	}
	FreeNode( node );
}

uint32_t Tr2PainterPool::GetEntry( uint32_t node, uint32_t index ) const
{
	auto entry = m_nodeEntries[size_t( node ) * NODE_ENTRIES + index];
	return entry != 0 ? entry - 1 : NO_SLOT;
}

void Tr2PainterPool::SetEntry( uint32_t node, uint32_t index, uint32_t value )
{
	auto& entry = m_nodeEntries[size_t( node ) * NODE_ENTRIES + index];
	if( entry == 0 && value != NO_SLOT )
	{
		++m_nodes[node].used;
	}
	else if( entry != 0 && value == NO_SLOT )
	{
		--m_nodes[node].used;
	}
	entry = value != NO_SLOT ? value + 1 : 0;
	m_dirtyNodes.insert( node );
}

void Tr2PainterPool::ClearEntry( uint32_t node, uint32_t index )
{
	SetEntry( node, index, NO_SLOT );
	// Up the tree while that leaves a node empty
	while( m_nodes[node].used == 0 )
	{
		auto painter = m_nodes[node].painter;
		auto parent = m_nodes[node].parent;
		auto above = m_nodes[node].index;
		FreeNode( node );
		if( parent == NO_SLOT )
		{
			painter->OnTopFreed( above );
			return;
		}
		SetEntry( parent, above, NO_SLOT );
		node = parent;
	}
}

uint32_t Tr2PainterPool::CountBricks( const Tr2Painter* painter ) const
{
	uint32_t count = 0;
	for( const auto& slot : m_slots )
	{
		count += slot.page != NO_SLOT && m_nodes[slot.page].painter == painter ? 1 : 0;
	}
	return count;
}

// --------------------------------------------------------------------------------------
// Slots

uint32_t Tr2PainterPool::TakeSlot( double expiry )
{
	if( m_freeSlots.empty() && !DropHiddenPainter() )
	{
		++m_evicted;
		CCP_STATS_INC( painterEvictedBricks );
		DropSlot( m_slotOrder.begin()->second );
	}
	auto slot = m_freeSlots.back();
	m_freeSlots.pop_back();
	m_slots[slot] = Slot();
	m_slots[slot].expiry = expiry;
	// Its texels hold whatever the last brick left: Splat empties them all
	m_slots[slot].clear = STAIN_ALL_ENTRIES;
	m_slotOrder.emplace( expiry, slot );
	return slot;
}

void Tr2PainterPool::PlaceSlot( uint32_t slot, uint32_t page, uint32_t local )
{
	m_slots[slot].page = page;
	m_slots[slot].local = local;
	SetEntry( page, local, slot );
}

void Tr2PainterPool::ReturnSlot( uint32_t slot )
{
	++m_droppedBricks;
	ReleaseSlot( slot );
}

void Tr2PainterPool::SetSlotExpiry( uint32_t slot, double expiry )
{
	m_slotOrder.erase( { m_slots[slot].expiry, slot } );
	m_slots[slot].expiry = expiry;
	m_slotOrder.emplace( expiry, slot );
}

void Tr2PainterPool::ReleaseSlot( uint32_t slot )
{
	m_slotOrder.erase( { m_slots[slot].expiry, slot } );
	// Its palette too: the next brick's first paint makes the palette dirty, and nothing reads the slot until then
	m_slots[slot] = Slot();
	m_freeSlots.push_back( slot );
}

void Tr2PainterPool::DropSlot( uint32_t slot )
{
	auto page = m_slots[slot].page;
	auto local = m_slots[slot].local;
	ReleaseSlot( slot );
	ClearEntry( page, local );
}

bool Tr2PainterPool::DropHiddenPainter()
{
	// The painters, not the nodes: this runs for every slot taken while none is free
	Tr2Painter* hidden = nullptr;
	for( auto painter : m_painters )
	{
		if( painter->HoldsBricks() && !painter->IsShown() && ( !hidden || painter->GetLastShown() < hidden->GetLastShown() ) )
		{
			hidden = painter;
		}
	}
	if( !hidden )
	{
		return false;
	}
	++m_droppedHiddenPainters;
	hidden->DropBricks();
	return true;
}

void Tr2PainterPool::PaintBrick( uint32_t page, uint32_t local, uint32_t type, double expiry, uint32_t segment )
{
	auto slot = GetEntry( page, local );
	uint32_t stales = 0;
	auto entry = AssignPaletteEntry( slot, type, expiry, stales );
	if( expiry > m_slots[slot].expiry )
	{
		SetSlotExpiry( slot, expiry );
	}
	m_hits.push_back( { page, local, m_nodes[page].generation, segment, entry, stales } );
}

uint32_t Tr2PainterPool::AssignPaletteEntry( uint32_t slotIndex, uint32_t type, double expiry, uint32_t& stales )
{
	auto& slot = m_slots[slotIndex];
	// Segments queued for the brick before the slot's first paint were for a slot it held before
	stales = slot.assigned == 0 ? STAIN_ALL_ENTRIES : 0;
	bool changed = false;
	// Expired entries are emptied first: their texels show no stain, and the entry can be reused. A brick lives at most
	// MAX_STAIN_STEPS after it was last painted, so until then an expired entry still reads as expired; but painting
	// keeps the brick alive, and an entry that expired long before would come round on the 256-step clock as one still
	// to come.
	for( uint32_t entry = 1; entry < STAIN_PALETTE_ENTRIES; ++entry )
	{
		if( slot.entries[entry] != 0 && slot.entryExpiry[entry] <= m_now )
		{
			slot.entries[entry] = 0;
			changed = true;
		}
	}
	// The step it expires at is rounded up, so a stain shows for all of its time, even one shorter than a step. The CPU
	// empties the entry, or frees the brick, at the exact expiry, at most a step before the GPU would.
	auto step = uint32_t( int64_t( std::ceil( ToStainSteps( expiry ) ) ) & ( STAIN_CLOCK_STEPS - 1 ) );
	uint32_t value = PackPaletteEntry( type, step );
	// The entry holding this stain, the first empty entry, the entry of this type that expires last and the entry that
	// expires soonest; 0 for none
	uint32_t same = 0;
	uint32_t empty = 0;
	uint32_t sameType = 0;
	uint32_t soonest = 0;
	for( uint32_t entry = 1; entry < STAIN_PALETTE_ENTRIES; ++entry )
	{
		uint32_t current = slot.entries[entry];
		if( current == 0 )
		{
			if( empty == 0 )
			{
				empty = entry;
			}
			continue;
		}
		if( current == value )
		{
			same = entry;
		}
		if( PaletteEntryType( current ) == type && ( sameType == 0 || slot.entryExpiry[entry] > slot.entryExpiry[sameType] ) )
		{
			sameType = entry;
		}
		if( soonest == 0 || slot.entryExpiry[entry] < slot.entryExpiry[soonest] )
		{
			soonest = entry;
		}
	}
	uint32_t entry = 0;
	if( same != 0 )
	{
		entry = same;
		slot.entryExpiry[entry] = std::max( slot.entryExpiry[entry], expiry );
	}
	else if( empty != 0 )
	{
		entry = empty;
		if( ( slot.assigned & ( 1u << entry ) ) != 0 )
		{
			// Texels still point at it, with a stain that has expired
			slot.clear |= 1u << entry;
			stales |= 1u << entry;
		}
		slot.assigned |= 1u << entry;
		slot.entries[entry] = uint16_t( value );
		slot.entryExpiry[entry] = expiry;
		changed = true;
	}
	else if( sameType != 0 )
	{
		// Every entry holds a live stain, so the segment shares the entry of its type that expires last. That entry
		// takes the later expiry of the two: when it is the new one, the entry's older texels last a little longer, and
		// otherwise the new texels do.
		++m_paletteMerges;
		entry = sameType;
		if( expiry > slot.entryExpiry[entry] )
		{
			slot.entries[entry] = uint16_t( value );
			slot.entryExpiry[entry] = expiry;
			changed = true;
		}
	}
	else
	{
		// Every entry holds a live stain of another type: the one that expires soonest loses its texels' stain now
		++m_paletteEvictions;
		CCP_STATS_INC( painterPaletteEvictions );
		entry = soonest;
		slot.clear |= 1u << entry;
		stales |= 1u << entry;
		slot.entries[entry] = uint16_t( value );
		slot.entryExpiry[entry] = expiry;
		changed = true;
	}
	if( changed && !slot.dirty )
	{
		slot.dirty = true;
		m_dirtyPalettes.push_back( slotIndex );
	}
	return entry;
}

void Tr2PainterPool::RetireExpiredStain( double now )
{
	// A brick whose latest stain has expired shows nothing: give its slot back
	while( !m_slotOrder.empty() && m_slotOrder.begin()->first <= now )
	{
		DropSlot( m_slotOrder.begin()->second );
	}
}

// --------------------------------------------------------------------------------------
// Strokes and impacts

uint32_t Tr2PainterPool::AddSegment( const Vector3& p0, const Vector3& p1, float radius )
{
	// As Painter.fx's Splat reads it. The stain it leaves is a palette entry, which differs per brick: each brick's
	// segment list holds it.
	SplatSegment segment = {};
	segment.p0 = p0;
	segment.radius = radius;
	segment.p1 = p1;
	m_segments.push_back( segment );
	++m_segmentsTotal;
	CCP_STATS_INC( painterSegments );
	return uint32_t( m_segments.size() - 1 );
}

void Tr2PainterPool::PaintStrokes()
{
	// Hidden painters' strokes wait until they are shown
	uint32_t budget = STROKES_PER_FRAME;
	for( auto painter : m_painters )
	{
		if( painter->IsShown() )
		{
			budget -= painter->PaintStrokes( budget );
		}
	}
}

void Tr2PainterPool::UploadImpacts( double now )
{
	std::vector<DrawnImpact> impacts;
	for( auto painter : m_painters )
	{
		painter->PackImpacts( now, m_impactBase, m_impactCapacity, impacts );
	}
	m_impactsDrawn = uint32_t( impacts.size() );
	if( !impacts.empty() )
	{
		Upload( m_impactBase, m_impactsDrawn * IMPACT_WORDS, impacts.data() );
	}
}

void Tr2PainterPool::Splat( Tr2RenderContext& renderContext )
{
	// One job per brick, listing the segments that reach it in the order they were painted, each with the palette entry
	// it leaves, as Painter.fx's Splat reads them
	std::sort( m_hits.begin(), m_hits.end(), []( const Hit& a, const Hit& b ) {
		return std::tie( a.page, a.local, a.segment ) < std::tie( b.page, b.local, b.segment );
	} );
	std::vector<SplatJob> jobs;
	std::vector<uint32_t> lists;
	for( size_t first = 0, end = 0; first < m_hits.size(); first = end )
	{
		auto pageIndex = m_hits[first].page;
		auto local = m_hits[first].local;
		end = first;
		while( end < m_hits.size() && m_hits[end].page == pageIndex && m_hits[end].local == local )
		{
			++end;
		}
		// The slot the brick has now: the one taken for the segments may have been freed since
		auto slot = GetEntry( pageIndex, local );
		if( slot == NO_SLOT )
		{
			continue;
		}
		const auto& page = m_nodes[pageIndex];
		// From the last segment back, leaving out those whose stain is gone. Segments that reached the page before it
		// was freed were for a brick that is gone. A segment whose entry a later one reassigned, or that came before
		// the brick took this slot, points at an entry that now holds another stain.
		auto listStart = uint32_t( lists.size() );
		lists.push_back( 0 );
		uint32_t stale = 0;
		for( size_t i = end; i > first; --i )
		{
			const auto& hit = m_hits[i - 1];
			if( hit.generation != page.generation )
			{
				continue;
			}
			if( ( stale & ( 1u << hit.entry ) ) == 0 )
			{
				// The segment's index for now, made into where it starts below
				lists.push_back( hit.segment | hit.entry << LIST_ENTRY_SHIFT );
			}
			stale |= hit.stales;
		}
		std::reverse( lists.begin() + listStart + 1, lists.end() );
		lists[listStart] = uint32_t( lists.size() ) - listStart - 1;
		if( lists[listStart] == 0 )
		{
			lists.resize( listStart );
			continue;
		}
		uint32_t brick[3] = { page.brick[0] + local % NODE_SIDE, page.brick[1] + local / NODE_SIDE % NODE_SIDE, page.brick[2] + local / ( NODE_SIDE * NODE_SIDE ) };
		SplatJob job = {};
		job.origin = page.painter->GetBrickOrigin( brick );
		job.texelSize = page.painter->GetTexel();
		job.stainStart = m_stainBase + slot * STAIN_SLOT_WORDS;
		job.clearEntries = m_slots[slot].clear;
		job.listStart = listStart;
		m_slots[slot].clear = 0;
		jobs.push_back( job );
	}
	m_hits.clear();
	auto jobCount = uint32_t( jobs.size() );
	if( jobCount == 0 )
	{
		m_segments.clear();
		return;
	}
	GPU_REGION( renderContext, "Painter Splat" );

	// Dispatched as rows of up to MAX_DISPATCH_GROUPS groups, the last padded with jobs that have no slot, which the
	// pass skips
	uint32_t groupsX = std::min( jobCount, MAX_DISPATCH_GROUPS );
	uint32_t groupsY = ( jobCount + groupsX - 1 ) / groupsX;
	SplatJob padding = {};
	padding.stainStart = NO_SLOT;
	jobs.resize( size_t( groupsX ) * groupsY, padding );
	// The input is the jobs, then the lists, then the segments. A list entry holds where its segment starts below the
	// palette entry's bits.
	uint64_t inputWords = uint64_t( jobs.size() ) * JOB_WORDS + lists.size() + uint64_t( m_segments.size() ) * SEGMENT_WORDS;
	if( inputWords > LIST_OFFSET_MASK )
	{
		if( !m_inputTooLargeLogged )
		{
			CCP_LOGERR( "Tr2Painter: the splat input needs 2^%u words or more; this frame's paint is lost, and the painters paint their strokes again", LIST_ENTRY_SHIFT );
			m_inputTooLargeLogged = true;
		}
		m_segments.clear();
		// The palettes changed for the lost paint, so texels may point at entries that now hold other stains
		m_bufferLost = true;
		return;
	}
	// Make list starts and segment indices into words
	auto listBase = uint32_t( jobs.size() ) * JOB_WORDS;
	auto segmentBase = listBase + uint32_t( lists.size() );
	for( uint32_t job = 0; job < jobCount; ++job )
	{
		auto& listStart = jobs[job].listStart;
		for( uint32_t i = 1; i <= lists[listStart]; ++i )
		{
			auto& word = lists[listStart + i];
			word = ( segmentBase + ( word & LIST_OFFSET_MASK ) * SEGMENT_WORDS ) | ( word & ~LIST_OFFSET_MASK );
		}
		listStart += listBase;
	}
	std::vector<uint32_t> input = std::vector<uint32_t>( size_t( inputWords ) );
	memcpy( input.data(), jobs.data(), jobs.size() * sizeof( SplatJob ) );
	memcpy( input.data() + listBase, lists.data(), lists.size() * sizeof( uint32_t ) );
	memcpy( input.data() + segmentBase, m_segments.data(), m_segments.size() * sizeof( SplatSegment ) );
	m_segments.clear();

	if( !m_input.IsValid() || m_input.GetSize() < input.size() * sizeof( uint32_t ) )
	{
		// A power of two, so painting a little more each frame doesn't recreate it each time
		uint32_t words = 1024;
		while( words < input.size() )
		{
			words *= 2;
		}
		m_input = Tr2BufferAL();
		if( FAILED( m_input.Create( uint32_t( sizeof( uint32_t ) ), words, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE_OFTEN, nullptr, renderContext.GetPrimaryRenderContext() ) ) )
		{
			CCP_LOGERR( "Tr2Painter: failed to create the %u-word splat input buffer; this frame's paint is lost, and the painters paint their strokes again", words );
			// The palettes changed for the lost paint, as when the input is too large
			m_bufferLost = true;
			return;
		}
		m_input.SetName( "Tr2PainterPool input" );
		m_gpuInput->SetGpuBuffer( m_input );
	}
	if( FAILED( m_input.UpdateBuffer( 0, uint32_t( input.size() * sizeof( uint32_t ) ), input.data(), renderContext ) ) )
	{
		CCP_LOGERR( "Tr2Painter: failed to upload the splat input; this frame's paint is lost, and the painters paint their strokes again" );
		m_bufferLost = true;
		return;
	}
	CountUpload( input.size() * sizeof( uint32_t ) );
	Tr2Renderer::RunComputeShader( m_effect, BlueSharedString( "Splat" ), groupsX, groupsY, 1, renderContext );
	m_jobsTotal += jobCount;
	CCP_STATS_ADD( painterSplatBricks, jobCount );
}

// --------------------------------------------------------------------------------------
// Per frame

void Tr2PainterPool::UpdateForFrame( uint64_t frameNumber, double now, Tr2RenderContext& renderContext )
{
	if( m_hasFrame && frameNumber == m_lastFrame )
	{
		return;
	}
	m_hasFrame = true;
	m_lastFrame = frameNumber;
	RunFrame( now, renderContext );
}

void Tr2PainterPool::Update( double now )
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	RunFrame( now, renderContext );
}

void Tr2PainterPool::RunFrame( double now, Tr2RenderContext& renderContext )
{
	TRINITY_STATS_ZONE( "Tr2PainterPool::RunFrame" );
	auto start = CcpGetTimestamp();
	ON_BLOCK_EXIT( [&] { EndFrame( NanosecondsSince( start ) ); } );
	m_now = now;
	m_hasTime = true;
	++m_framesTotal;
	m_impactsDrawn = 0;
	RetireExpiredStain( now );
	for( auto painter : m_painters )
	{
		painter->BeginFrame( now );
	}

	PrepareResources();
	if( m_bufferLost && m_buffer.IsValid() )
	{
		// The bricks' texels are lost, or don't match their palettes: paint the strokes into bricks again
		m_bufferLost = false;
		for( auto painter : m_painters )
		{
			painter->DropBricks();
		}
	}
	PaintStrokes();
	// Until the Splat pass can run, the painted strokes stay queued: page entries can point at slots Splat hasn't
	// cleared
	if( !m_buffer.IsValid() || !m_effect->GetShaderStateInterface() )
	{
		return;
	}
	double clock = ToStainSteps( now );
	clock -= STAIN_CLOCK_STEPS * std::floor( clock / STAIN_CLOCK_STEPS );
	PoolHeader header = {};
	header.nodeBase = m_nodeBase;
	header.stainBase = m_stainBase;
	header.stainClock = float( clock );
	header.stainFadeSteps = float( m_stainFadeTime / m_stainStep );
	Upload( 0, POOL_HEADER_WORDS, &header );
	// Before the tables, which hold where each painter's impacts are
	UploadImpacts( now );
	for( auto painter : m_painters )
	{
		painter->UploadTable( m_uploadAll );
	}
	m_uploadAll = false;
	for( auto node : m_dirtyNodes )
	{
		Upload( m_nodeBase + node * NODE_ENTRIES, NODE_ENTRIES, &m_nodeEntries[size_t( node ) * NODE_ENTRIES] );
	}
	m_dirtyNodes.clear();
	// Splat writes only the texels after a slot's palette, so the palettes go with the other uploads, before it
	for( auto slot : m_dirtyPalettes )
	{
		auto& s = m_slots[slot];
		if( s.dirty )
		{
			uint32_t palette[STAIN_PALETTE_WORDS];
			for( uint32_t i = 0; i < STAIN_PALETTE_WORDS; ++i )
			{
				palette[i] = uint32_t( s.entries[2 * i] ) | uint32_t( s.entries[2 * i + 1] ) << 16;
			}
			Upload( m_stainBase + slot * STAIN_SLOT_WORDS, STAIN_PALETTE_WORDS, palette );
			s.dirty = false;
		}
	}
	m_dirtyPalettes.clear();
	FlushUploads( renderContext );
	if( !m_buffer.IsValid() )
	{
		// The upload failed and dropped it
		return;
	}

	Splat( renderContext );
	// Unbinds the buffer as writable now: on DX12 that queues its move back to the state uploads and shaders expect,
	// which would otherwise wait for the next draw or dispatch
	renderContext.ResetResourceBindings();
}

void Tr2PainterPool::EndFrame( uint64_t updateNanoseconds )
{
	m_updateNanoseconds += updateNanoseconds;
	g_ccpStatistics_painterUpdateTime.Add( double( updateNanoseconds ) * 1e-9 );
	uint64_t strokes;
	uint64_t strokesWaiting;
	CountStrokes( strokes, strokesWaiting );
	CCP_STATS_SET( painterPainters, m_painters.size() );
	CCP_STATS_SET( painterStainBricks, m_slotOrder.size() );
	CCP_STATS_SET( painterNodes, m_nodes.size() - m_freeNodes.size() );
	CCP_STATS_SET( painterTableWords, m_tableUsed );
	CCP_STATS_SET( painterStrokes, strokes );
	CCP_STATS_SET( painterStrokesWaiting, strokesWaiting );
	CCP_STATS_SET( painterImpacts, m_impactsDrawn );
	CCP_STATS_SET( painterBufferBytes, GetBufferBytes() );
}

// --------------------------------------------------------------------------------------
// Buffers

void Tr2PainterPool::DropBuffers()
{
	m_buffer = Tr2BufferAL();
	m_gpuBuffer->SetGpuBuffer( m_buffer );
	m_input = Tr2BufferAL();
	m_gpuInput->SetGpuBuffer( m_input );
	m_pendingWords.clear();
	m_pendingRegions.clear();
}

void Tr2PainterPool::ReleaseResources( TriStorage )
{
	DropBuffers();
	m_bufferLost = true;
}

bool Tr2PainterPool::OnPrepareResources()
{
	if( m_buffer.IsValid() || m_painters.empty() )
	{
		return true;
	}
	USE_MAIN_THREAD_RENDER_CONTEXT();
	// Uploads write it, and the Splat pass
	if( FAILED( m_buffer.Create( uint32_t( sizeof( uint32_t ) ), m_bufferWords, Tr2GpuUsage::SHADER_RESOURCE | Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::WRITE, nullptr, renderContext ) ) )
	{
		CCP_LOGERR( "Tr2Painter: failed to create the %u-word paint buffer", m_bufferWords );
		return true;
	}
	m_buffer.SetName( "Tr2PainterPool" );
	m_gpuBuffer->SetGpuBuffer( m_buffer );
	m_uploadAll = true;
	return true;
}

bool Tr2PainterPool::Upload( uint32_t offset, uint32_t count, const void* data )
{
	if( !m_buffer.IsValid() )
	{
		return false;
	}
	auto first = m_pendingWords.size();
	auto srcOffset = uint32_t( first * sizeof( uint32_t ) );
	auto dstOffset = offset * uint32_t( sizeof( uint32_t ) );
	auto size = count * uint32_t( sizeof( uint32_t ) );
	// Copied as bytes, so data can be a header struct as well as words
	m_pendingWords.resize( first + count );
	memcpy( m_pendingWords.data() + first, data, size );
	// A write that continues the last one extends its region
	if( !m_pendingRegions.empty() && m_pendingRegions.back().dstOffset + m_pendingRegions.back().size == dstOffset )
	{
		m_pendingRegions.back().size += size;
	}
	else
	{
		m_pendingRegions.push_back( { dstOffset, srcOffset, size } );
	}
	return true;
}

void Tr2PainterPool::FlushUploads( Tr2RenderContext& renderContext )
{
	if( m_pendingRegions.empty() )
	{
		return;
	}
	// One batched update a frame, so per-update costs (staging and barriers on DX12) are paid once
	auto bytes = uint32_t( m_pendingWords.size() * sizeof( uint32_t ) );
	bool failed = FAILED( m_buffer.UpdateBufferRegions( m_pendingRegions.data(), uint32_t( m_pendingRegions.size() ), m_pendingWords.data(), bytes, renderContext ) );
	m_pendingWords.clear();
	m_pendingRegions.clear();
	if( failed )
	{
		// What the buffer holds is unknown
		CCP_LOGERR( "Tr2Painter: paint buffer upload failed; treating the buffer as lost" );
		ReleaseResources( TriStorage( 0 ) );
		return;
	}
	CountUpload( bytes );
}
