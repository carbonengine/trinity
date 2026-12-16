// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterPool.h"
#include "Painter/ITr2Paintable.h"
#include "Painter/Tr2Painter.h"
#include "include/TriMath.h"
#include "Shader/Tr2Effect.h"
#include "Tr2Renderer.h"
#include "Tr2VariableStore.h"

#include <tuple>

// The parts of the layout only the pool uses
namespace Tr2PainterLayout
{
// Most words the buffer may hold: the structured buffer element limit on D3D11
constexpr uint64_t MAX_BUFFER_WORDS = uint64_t( 1 ) << 27;
// Most thread groups a dispatch has along an axis
constexpr uint32_t MAX_DISPATCH_GROUPS = 65535;

// Two entries to a word
constexpr uint32_t STAIN_PALETTE_WORDS = STAIN_PALETTE_ENTRIES / 2;
// A mask of every palette entry, bit n for entry n
constexpr uint32_t STAIN_ALL_ENTRIES = ( 1u << STAIN_PALETTE_ENTRIES ) - 1;

/**
 * @brief A palette entry: a stain type in bits 0-7 (0 = none), and in bits 8-15 the step of the stain clock it expires
 * at, modulo STAIN_CLOCK_STEPS.
 */
inline uint16_t PackPaletteEntry( uint32_t type, uint32_t expiryStep )
{
	return uint16_t( type | expiryStep << 8 );
}
inline uint32_t PaletteEntryType( uint32_t entry )
{
	return entry & 0xff;
}
inline uint32_t PaletteEntryStep( uint32_t entry )
{
	return entry >> 8;
}
static_assert( STAIN_CLOCK_STEPS == 1u << 8, "A palette entry holds a step of the stain clock in 8 bits" );

// A brick's stain
struct StainSlot
{
	// Entries two to a word, the lower first. Entry 0 is never used, as index 0 means no stain. The CPU uploads it.
	uint32_t palette[STAIN_PALETTE_WORDS];
	// Word y + 8z holds the x-row of 8 texels, texel x in bits 4x to 4x + 3: its index in bits 4x and 4x + 1, its
	// distance in bits 4x + 2 and 4x + 3. The Splat pass writes them. Only the Splat pass and the sampler read the
	// distances (Painter.fxh has the encoding): with them the stain's edge falls between texels, not on the grid.
	uint32_t rows[BRICK_TEXELS * BRICK_TEXELS];
};
constexpr uint32_t STAIN_SLOT_WORDS = WordsOf<StainSlot>();
// A unit holds a node or a brick's stain slot
constexpr uint32_t UNIT_WORDS = STAIN_SLOT_WORDS;
static_assert( NODE_ENTRIES <= UNIT_WORDS, "A node fits a unit" );
static_assert( offsetof( StainSlot, palette ) == 0 && offsetof( StainSlot, rows ) == 2 * sizeof( uint32_t ) && UNIT_WORDS == 66, "StainSlot must match the PAINTER_STAIN_ offsets and PAINTER_UNIT_WORDS in Painter.fxh" );

// The pool's header, at the start of PainterData
struct PoolHeader
{
	// First word of the unit region, which holds the nodes and the stain slots
	uint32_t unitBase;
	// Now on the stain clock: steps since the clock's origin, modulo STAIN_CLOCK_STEPS
	float stainClock;
	// Steps a stain fades out over before it expires; 0 for no fade
	float stainFadeSteps;
};
constexpr uint32_t POOL_HEADER_WORDS = WordsOf<PoolHeader>();
static_assert( POOL_HEADER_WORDS == 3, "PoolHeader must be 3 words, like PainterPoolHeader in Painter.fxh" );

// A segment list is a count, then an entry per segment: its index in SplatSegments, with the palette entry it leaves in
// the texels it reaches in the top STAIN_INDEX_BITS bits. So a frame holds fewer than 2^LIST_ENTRY_SHIFT segments.
constexpr uint32_t LIST_ENTRY_SHIFT = 32 - STAIN_INDEX_BITS;
constexpr uint32_t LIST_SEGMENT_MASK = ( 1u << LIST_ENTRY_SHIFT ) - 1;
}

using namespace Tr2PainterLayout;

// Per frame
CCP_STATS_DECLARE( painterUpdateTime, "Trinity/Painter/UpdateTime", true, CST_TIME, "Per-frame CPU time of the painter pool's update: strokes into bricks, uploads and the Splat dispatch" );
CCP_STATS_DECLARE( painterSegments, "Trinity/Painter/Segments", true, CST_COUNTER_LOW, "Stroke segments going into bricks per frame, new or painted again" );
CCP_STATS_DECLARE( painterSplatBricks, "Trinity/Painter/SplatBricks", true, CST_COUNTER_LOW, "Bricks the Splat pass painted per frame" );
CCP_STATS_DECLARE( painterBytesUploaded, "Trinity/Painter/BytesUploaded", true, CST_COUNTER_HIGH, "Bytes sent to the GPU per frame: buffer updates and the Splat input" );
CCP_STATS_DECLARE( painterDroppedPainterBricks, "Trinity/Painter/DroppedPainterBricks", true, CST_COUNTER_LOW, "Stain bricks taken per frame from painters smaller on screen than one that needed room" );
CCP_STATS_DECLARE( painterPaletteMerges, "Trinity/Painter/PaletteMerges", true, CST_COUNTER_LOW, "Stains per frame that shared the entry of their type in a brick whose palette was full" );
CCP_STATS_DECLARE( painterPaletteEvictions, "Trinity/Painter/PaletteEvictions", true, CST_COUNTER_LOW, "Stains lost per frame from bricks whose palette was full" );
// What the pool holds, at the end of each update
CCP_STATS_DECLARE( painterPainters, "Trinity/Painter/Painters", false, CST_COUNTER_LOW, "Tr2Painters" );
CCP_STATS_DECLARE( painterStainBricks, "Trinity/Painter/StainBricks", false, CST_COUNTER_LOW, "Stain bricks in use" );
CCP_STATS_DECLARE( painterNodes, "Trinity/Painter/Nodes", false, CST_COUNTER_LOW, "Tree nodes in use" );
CCP_STATS_DECLARE( painterTableWords, "Trinity/Painter/TableWords", false, CST_COUNTER_HIGH, "Table words in use: painters' headers, top-level tables and mesh entries" );
CCP_STATS_DECLARE( painterStrokes, "Trinity/Painter/Strokes", false, CST_COUNTER_LOW, "Strokes kept, their stain not yet expired" );
CCP_STATS_DECLARE( painterStrokesWaiting, "Trinity/Painter/StrokesWaiting", false, CST_COUNTER_LOW, "Strokes not yet painted into bricks" );
CCP_STATS_DECLARE( painterStrokesWaitingForRoom, "Trinity/Painter/StrokesWaitingForRoom", false, CST_COUNTER_LOW, "Strokes of painters that found no slot or nodes for a stroke this frame" );
CCP_STATS_DECLARE( painterImpacts, "Trinity/Painter/Impacts", false, CST_COUNTER_LOW, "Impacts drawn" );
CCP_STATS_DECLARE( painterBufferBytes, "Trinity/Painter/BufferBytes", false, CST_MEMORY, "Size of the paint buffer (0 while it doesn't exist)" );

namespace
{
const char* const EFFECT_PATH = "res:/graphics/effect/managed/space/system/painter.fx";

// Most strokes painted into the bricks a frame, so painting a painter's strokes again when it is shown is spread over
// frames rather than stalling one
constexpr uint32_t STROKES_PER_FRAME = 4096;

// Never destroyed, like the global variable store; the device releases its buffers
RootNoLock<Tr2PainterPool>* g_pool = nullptr;
}

// --------------------------------------------------------------------------------------
// Construction

Tr2PainterPool::Tr2PainterPool( IRoot* )
{
	m_gpuBuffer.CreateInstance();
	m_jobsInput.gpuBuffer.CreateInstance();
	m_listsInput.gpuBuffer.CreateInstance();
	m_segmentsInput.gpuBuffer.CreateInstance();
	// Consumers declare PainterData with AutoRegister, so they find it in the global store
	GlobalStore().RegisterVariable( "PainterData", static_cast<ITr2GpuBuffer*>( m_gpuBuffer ) );
	m_effect.CreateInstance();
	m_effect->StartUpdate();
	m_effect->SetEffectPathName( EFFECT_PATH );
	m_effect->SetParameter( BlueSharedString( "PainterData" ), static_cast<ITr2GpuBuffer*>( m_gpuBuffer ) );
	m_effect->SetParameter( BlueSharedString( "SplatJobs" ), static_cast<ITr2GpuBuffer*>( m_jobsInput.gpuBuffer ) );
	m_effect->SetParameter( BlueSharedString( "SplatLists" ), static_cast<ITr2GpuBuffer*>( m_listsInput.gpuBuffer ) );
	m_effect->SetParameter( BlueSharedString( "SplatSegments" ), static_cast<ITr2GpuBuffer*>( m_segmentsInput.gpuBuffer ) );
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

void Tr2PainterPool::LogImpactRegionFull()
{
	if( !m_impactRegionFullLogged )
	{
		CCP_LOGWARN( "Tr2Painter: the painter pool's impact region is full, so painters draw fewer impacts than they have; raise impactWords with SetCapacities" );
		m_impactRegionFullLogged = true;
	}
}

// --------------------------------------------------------------------------------------
// Capacities and stain times

void Tr2PainterPool::ResetAll()
{
	m_unitBase = POOL_HEADER_WORDS;
	m_tableBase = m_unitBase + m_unitCapacity * UNIT_WORDS;
	m_impactBase = m_tableBase + m_tableCapacity;
	// SetCapacities keeps this within MAX_BUFFER_WORDS
	m_bufferWords = m_impactBase + m_impactWords;

	m_slots.assign( m_unitCapacity, Slot() );
	m_nodes.assign( m_unitCapacity, Node() );
	m_freeUnits.resize( m_unitCapacity );
	for( uint32_t i = 0; i < m_unitCapacity; ++i )
	{
		// Popped from the back, so unit 0 goes first
		m_freeUnits[i] = m_unitCapacity - 1 - i;
	}
	m_slotsUsed = 0;
	m_nodesUsed = 0;
	std::fill_n( m_expiryHeads, STAIN_CLOCK_STEPS, NO_SLOT );
	m_dirtyPalettes.clear();
	m_nodeEntries.clear();
	m_freeEntryBlocks.clear();
	m_dirtyNodes.clear();
	m_freeTable.clear();
	m_freeTable.emplace( m_tableBase, m_tableCapacity );
	m_retiredTable.clear();
	m_tableUsed = 0;
	m_segments.clear();
	m_hits.clear();
}

bool Tr2PainterPool::SetCapacities( uint32_t units, uint32_t tableWords, uint32_t impactWords )
{
	if( units == 0 )
	{
		CCP_LOGERR( "Tr2PainterPool::SetCapacities: unit capacity must be at least 1" );
		return false;
	}
	uint64_t words = POOL_HEADER_WORDS + uint64_t( units ) * UNIT_WORDS + uint64_t( tableWords ) + uint64_t( impactWords );
	if( words > MAX_BUFFER_WORDS )
	{
		CCP_LOGERR( "Tr2PainterPool::SetCapacities: capacities need more than 2^27 words of buffer; lower them" );
		return false;
	}
	if( m_freeUnits.size() != m_unitCapacity || m_tableUsed != 0 )
	{
		CCP_LOGERR( "Tr2PainterPool::SetCapacities: capacities can only change while no painter holds a table; clear the painters first" );
		return false;
	}
	m_unitCapacity = units;
	m_tableCapacity = tableWords;
	m_impactWords = impactWords;
	m_impactRegionFullLogged = false;
	ResetAll();
	// Recreated at the new size on the next update
	DropBuffers();
	return true;
}

bool Tr2PainterPool::SetStainTimes( float maxStainTime, float fadeTime )
{
	if( !( maxStainTime > 0.0f ) || !std::isfinite( maxStainTime ) || !( fadeTime >= 0.0f ) || !std::isfinite( fadeTime ) )
	{
		CCP_LOGERR( "Tr2PainterPool::SetStainTimes: maxStainTime must be above 0, and fadeTime 0 or above" );
		return false;
	}
	// The bricks hold expiries on the clock, which a new step would move
	if( maxStainTime != m_maxStainTime && m_freeUnits.size() != m_unitCapacity )
	{
		CCP_LOGERR( "Tr2PainterPool::SetStainTimes: maxStainTime can only change while no painter holds bricks; clear the painters first" );
		return false;
	}
	if( maxStainTime != m_maxStainTime )
	{
		// Strokes hold the steps they expire at: they keep their expiries on the new clock
		std::vector<double> expiries;
		for( auto painter : m_painters )
		{
			for( const auto& stroke : painter->m_strokes )
			{
				expiries.push_back( GetPaintTime() + StepsLeft( stroke.expiryStep, STROKE_CLOCK_STEPS ) * m_stainStep );
			}
		}
		m_stainStep = double( maxStainTime ) / MAX_STAIN_STEPS;
		size_t next = 0;
		for( auto painter : m_painters )
		{
			for( auto& stroke : painter->m_strokes )
			{
				stroke.expiryStep = ToStrokeStep( expiries[next++] );
			}
		}
	}
	m_maxStainTime = maxStainTime;
	m_stainFadeTime = fadeTime;
	return true;
}

float Tr2PainterPool::GetMaxStainTime() const
{
	return m_maxStainTime;
}

float Tr2PainterPool::GetStainFadeTime() const
{
	return m_stainFadeTime;
}

bool Tr2PainterPool::SetTexelPixels( float texelPixels )
{
	if( !( texelPixels > 0.0f ) || !std::isfinite( texelPixels ) )
	{
		CCP_LOGERR( "Tr2PainterPool::SetTexelPixels: texelPixels must be above 0 and finite" );
		return false;
	}
	// Painters take it at the next update
	m_texelPixels = texelPixels;
	return true;
}

float Tr2PainterPool::GetTexelPixels() const
{
	return m_texelPixels;
}

float Tr2PainterPool::GetFadeOutPixels() const
{
	return m_fadeOutPixels;
}

void Tr2PainterPool::RankPainters()
{
	// Shown or hidden alike, as the fade-out counts hidden painters a view sees; painting and dropping skip hidden ones
	std::stable_sort( m_painters.begin(), m_painters.end(), []( const Tr2Painter* a, const Tr2Painter* b ) { return a->m_reportedPixelDiameter > b->m_reportedPixelDiameter; } );
}

void Tr2PainterPool::UpdateFadeOut()
{
	// The painters with paint whose owners a view sees, biggest on screen first: each takes the finest level that fits in
	// what the ones before it leave of 3/4 of the pool. The first one that doesn't fit at any level fades out, and every
	// one no bigger than it.
	m_fadeOutPixels = 0.0f;
	uint64_t room = uint64_t( m_unitCapacity ) * 3 / 4;
	for( auto painter : m_painters )
	{
		bool counts = m_fadeOutPixels == 0.0f && painter->m_reportedPixelDiameter > 0.0f && painter->HasPaint();
		uint64_t units = painter->ChooseLevel( counts ? room : std::numeric_limits<uint64_t>::max() );
		if( counts && units > room )
		{
			m_fadeOutPixels = painter->m_reportedPixelDiameter;
		}
		else if( counts )
		{
			room -= units;
		}
	}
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

uint64_t Tr2PainterPool::CountStrokesWaitingForRoom() const
{
	uint64_t strokes = 0;
	for( auto painter : m_painters )
	{
		strokes += painter->m_shortOfRoom ? painter->GetStrokesWaiting() : 0;
	}
	return strokes;
}

uint64_t Tr2PainterPool::GetBufferBytes() const
{
	return m_buffer.IsValid() ? uint64_t( m_bufferWords ) * sizeof( uint32_t ) : 0;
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
	m_tableUsed -= words;
	// Objects updated before this frame's RunFrame keep the offsets they took then, and draw with them: the range reads
	// as no paint from this frame's uploads on, and is only taken again once every object has taken its new offsets
	std::vector<uint32_t> zeros( words, 0u );
	Upload( offset, words, zeros.data() );
	m_retiredTable.push_back( { offset, words, m_framesTotal } );
}

void Tr2PainterPool::ReleaseRetiredTables()
{
	// Freed during RunFrame N, or between N and N + 1 while objects update: free again from RunFrame N + 2, when the
	// objects' updates have taken offsets uploaded in N + 1
	auto kept = std::remove_if( m_retiredTable.begin(), m_retiredTable.end(), [this]( const RetiredTable& retired ) {
		if( retired.frame + 2 > m_framesTotal )
		{
			return false;
		}
		ReturnTable( retired.offset, retired.words );
		return true;
	} );
	m_retiredTable.erase( kept, m_retiredTable.end() );
}

void Tr2PainterPool::ReturnTable( uint32_t offset, uint32_t words )
{
	m_tableFullLogged = false;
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

bool Tr2PainterPool::HasFreeUnits( uint32_t count ) const
{
	return m_freeUnits.size() >= count;
}

uint32_t Tr2PainterPool::AllocateNode()
{
	auto node = m_freeUnits.back();
	m_freeUnits.pop_back();
	++m_nodesUsed;
	m_nodes[node].used = 0;
	// A block of entries freed earlier, which are all 0, or a new one
	if( !m_freeEntryBlocks.empty() )
	{
		m_nodes[node].entries = m_freeEntryBlocks.back();
		m_freeEntryBlocks.pop_back();
	}
	else
	{
		m_nodes[node].entries = uint32_t( m_nodeEntries.size() / NODE_ENTRIES );
		m_nodeEntries.resize( m_nodeEntries.size() + NODE_ENTRIES, 0u );
	}
	// Uploaded before the GPU reaches it through the entry above
	m_dirtyNodes.insert( node );
	return node;
}

void Tr2PainterPool::FreeNode( uint32_t node )
{
	// The entry above it goes, so the GPU doesn't read the unit as a node again; its block is cleared for the next node
	auto& n = m_nodes[node];
	std::fill_n( m_nodeEntries.begin() + size_t( n.entries ) * NODE_ENTRIES, NODE_ENTRIES, 0u );
	m_freeEntryBlocks.push_back( n.entries );
	n.entries = NO_SLOT;
	n.used = 0;
	++n.generation;
	--m_nodesUsed;
	m_freeUnits.push_back( node );
}

bool Tr2PainterPool::IsNodeEmpty( uint32_t node ) const
{
	return m_nodes[node].used == 0;
}

uint32_t Tr2PainterPool::GetEntry( uint32_t node, uint32_t index ) const
{
	// A segment's page may have been freed since, and its unit taken for a slot
	auto block = m_nodes[node].entries;
	if( block == NO_SLOT )
	{
		return NO_SLOT;
	}
	auto entry = m_nodeEntries[size_t( block ) * NODE_ENTRIES + index];
	return entry != 0 ? entry - 1 : NO_SLOT;
}

void Tr2PainterPool::SetEntry( uint32_t node, uint32_t index, uint32_t value )
{
	auto& entry = m_nodeEntries[size_t( m_nodes[node].entries ) * NODE_ENTRIES + index];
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

uint32_t Tr2PainterPool::CountBricks( const Tr2Painter* painter ) const
{
	uint32_t count = 0;
	for( const auto& slot : m_slots )
	{
		count += slot.painter == painter ? 1 : 0;
	}
	return count;
}

// --------------------------------------------------------------------------------------
// Slots

uint32_t Tr2PainterPool::TakeSlot( uint32_t expiryStep )
{
	auto slot = m_freeUnits.back();
	m_freeUnits.pop_back();
	++m_slotsUsed;
	m_slots[slot] = Slot();
	// Its texels hold whatever the unit last held: Splat empties them all
	m_slots[slot].clear = STAIN_ALL_ENTRIES;
	LinkSlot( slot, expiryStep & ( STAIN_CLOCK_STEPS - 1 ) );
	return slot;
}

void Tr2PainterPool::LinkSlot( uint32_t slot, uint32_t expiryStep )
{
	auto& s = m_slots[slot];
	s.expiryStep = expiryStep;
	s.previous = NO_SLOT;
	s.next = m_expiryHeads[expiryStep];
	if( s.next != NO_SLOT )
	{
		m_slots[s.next].previous = slot;
	}
	m_expiryHeads[expiryStep] = slot;
}

void Tr2PainterPool::UnlinkSlot( uint32_t slot )
{
	auto& s = m_slots[slot];
	if( s.previous != NO_SLOT )
	{
		m_slots[s.previous].next = s.next;
	}
	else
	{
		m_expiryHeads[s.expiryStep] = s.next;
	}
	if( s.next != NO_SLOT )
	{
		m_slots[s.next].previous = s.previous;
	}
	s.previous = NO_SLOT;
	s.next = NO_SLOT;
}

void Tr2PainterPool::PlaceSlot( uint32_t slot, Tr2Painter* painter, const uint32_t brick[3], uint32_t page, uint32_t local )
{
	auto& s = m_slots[slot];
	s.page = page;
	s.local = local;
	s.painter = painter;
	std::copy_n( brick, 3, s.brick );
	SetEntry( page, local, slot );
}

void Tr2PainterPool::ReleaseSlot( uint32_t slot )
{
	UnlinkSlot( slot );
	// Its palette too: the next brick's first paint makes the palette dirty, and nothing reads the slot until then
	m_slots[slot] = Slot();
	--m_slotsUsed;
	m_freeUnits.push_back( slot );
}

void Tr2PainterPool::DropSlot( uint32_t slot )
{
	auto painter = m_slots[slot].painter;
	uint32_t brick[3];
	std::copy_n( m_slots[slot].brick, 3, brick );
	ReleaseSlot( slot );
	painter->DropBrick( brick );
}

bool Tr2PainterPool::Reserve( const Tr2Painter* painter, uint32_t count )
{
	while( !HasFreeUnits( count ) )
	{
		TRINITY_STATS_ZONE( "Tr2PainterPool::Reserve drop" );
		// The painters, not the nodes: a drop frees all of a painter's bricks, so this runs about once per painter dropped.
		// Lowest ranked first, by a margin of size, so painters about as big on screen don't take each other's bricks in turn.
		Tr2Painter* least = nullptr;
		for( auto it = m_painters.rbegin(); it != m_painters.rend() && !least; ++it )
		{
			if( *it != painter && ( *it )->HoldsBricks() && painter->m_reportedPixelDiameter > 1.5f * ( *it )->m_reportedPixelDiameter )
			{
				least = *it;
			}
		}
		if( !least )
		{
			return false;
		}
		auto used = m_slotsUsed;
		// Its strokes wait for room to go into new bricks
		least->DropBricks();
		CCP_STATS_ADD( painterDroppedPainterBricks, used - m_slotsUsed );
	}
	return true;
}

uint32_t Tr2PainterPool::ToStrokeStep( double expiry ) const
{
	return uint32_t( int64_t( std::ceil( ToStainSteps( expiry ) ) ) & ( STROKE_CLOCK_STEPS - 1 ) );
}

double Tr2PainterPool::StepsLeft( uint32_t step, uint32_t period ) const
{
	double clock = ToStainSteps( GetPaintTime() );
	double left = double( step ) - ( clock - double( period ) * std::floor( clock / double( period ) ) );
	if( left <= -0.5 * double( period ) )
	{
		left += double( period );
	}
	else if( left > 0.5 * double( period ) )
	{
		left -= double( period );
	}
	return left;
}

void Tr2PainterPool::PaintBrick( uint32_t page, uint32_t local, uint32_t type, uint32_t expiryStep, uint32_t segment )
{
	auto slot = GetEntry( page, local );
	uint32_t step = expiryStep & ( STAIN_CLOCK_STEPS - 1 );
	uint32_t stales = 0;
	auto entry = AssignPaletteEntry( slot, type, step, stales );
	if( StepsLeft( step, STAIN_CLOCK_STEPS ) > StepsLeft( m_slots[slot].expiryStep, STAIN_CLOCK_STEPS ) )
	{
		UnlinkSlot( slot );
		LinkSlot( slot, step );
	}
	m_hits.push_back( { page, local, m_nodes[page].generation, segment, entry, stales } );
}

uint32_t Tr2PainterPool::AssignPaletteEntry( uint32_t slotIndex, uint32_t type, uint32_t expiryStep, uint32_t& stales )
{
	auto& slot = m_slots[slotIndex];
	// Segments queued for the brick before the slot's first paint were for a slot it held before
	stales = slot.assigned == 0 ? STAIN_ALL_ENTRIES : 0;
	bool changed = false;
	// Expired entries are emptied first, at the step the GPU stops drawing them: their texels show no stain, and the
	// entry can be reused. A brick lives at most MAX_STAIN_STEPS after it was last painted, so until then an expired entry
	// still reads as expired; but painting keeps the brick alive, and an entry that expired long before would come round
	// on the 256-step clock as one still to come.
	double stepsLeft[STAIN_PALETTE_ENTRIES] = {};
	for( uint32_t entry = 1; entry < STAIN_PALETTE_ENTRIES; ++entry )
	{
		stepsLeft[entry] = StepsLeft( PaletteEntryStep( slot.entries[entry] ), STAIN_CLOCK_STEPS );
		if( slot.entries[entry] != 0 && stepsLeft[entry] <= 0.0 )
		{
			slot.entries[entry] = 0;
			changed = true;
		}
	}
	// The step it expires at is rounded up, so a stain shows for all of its time, even one shorter than a step
	uint32_t packed = PackPaletteEntry( type, expiryStep );
	double newStepsLeft = StepsLeft( expiryStep, STAIN_CLOCK_STEPS );
	// Candidates, 0 for none: the entry already holding this exact stain, the first empty entry, the entry of this type
	// that expires last, and the entry that expires soonest
	uint32_t sameStain = 0;
	uint32_t firstEmpty = 0;
	uint32_t latestOfType = 0;
	uint32_t soonestToExpire = 0;
	for( uint32_t entry = 1; entry < STAIN_PALETTE_ENTRIES; ++entry )
	{
		uint32_t current = slot.entries[entry];
		if( current == 0 )
		{
			if( firstEmpty == 0 )
			{
				firstEmpty = entry;
			}
			continue;
		}
		if( current == packed )
		{
			sameStain = entry;
		}
		if( PaletteEntryType( current ) == type && ( latestOfType == 0 || stepsLeft[entry] > stepsLeft[latestOfType] ) )
		{
			latestOfType = entry;
		}
		if( soonestToExpire == 0 || stepsLeft[entry] < stepsLeft[soonestToExpire] )
		{
			soonestToExpire = entry;
		}
	}
	uint32_t entry = 0;
	if( sameStain != 0 )
	{
		entry = sameStain;
	}
	else if( firstEmpty != 0 )
	{
		entry = firstEmpty;
		if( ( slot.assigned & ( 1u << entry ) ) != 0 )
		{
			// Texels still point at it, with a stain that has expired
			slot.clear |= 1u << entry;
			stales |= 1u << entry;
		}
		slot.assigned |= 1u << entry;
		slot.entries[entry] = uint16_t( packed );
		changed = true;
	}
	else if( latestOfType != 0 )
	{
		// Every entry holds a live stain, so the segment shares the entry of its type that expires last. That entry
		// takes the later expiry of the two: when it is the new one, the entry's older texels last a little longer, and
		// otherwise the new texels do.
		CCP_STATS_INC( painterPaletteMerges );
		entry = latestOfType;
		if( newStepsLeft > stepsLeft[entry] )
		{
			slot.entries[entry] = uint16_t( packed );
			changed = true;
		}
	}
	else
	{
		// Every entry holds a live stain of another type: the one that expires soonest loses its texels' stain now
		CCP_STATS_INC( painterPaletteEvictions );
		entry = soonestToExpire;
		slot.clear |= 1u << entry;
		stales |= 1u << entry;
		slot.entries[entry] = uint16_t( packed );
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
	TRINITY_STATS_ZONE( __FUNCTION__ );
	// A brick whose latest stain has expired shows nothing: give its slot back. A stain expiring at step s has expired
	// once the clock reaches s, so the slots listed under the steps since the last retired one go, all of them after a
	// whole turn of the clock. Time going back (only tests do, as rebases move the clock's origin) starts from now.
	auto current = int64_t( std::floor( ToStainSteps( now ) ) );
	if( !m_hasRetired || current < m_retiredStep )
	{
		m_retiredStep = current;
		m_hasRetired = true;
	}
	auto steps = std::min( current - m_retiredStep, int64_t( STAIN_CLOCK_STEPS ) );
	for( int64_t step = current - steps + 1; step <= current; ++step )
	{
		auto& head = m_expiryHeads[uint32_t( step ) & ( STAIN_CLOCK_STEPS - 1 )];
		while( head != NO_SLOT )
		{
			DropSlot( head );
		}
	}
	m_retiredStep = current;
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
	CCP_STATS_INC( painterSegments );
	return uint32_t( m_segments.size() - 1 );
}

void Tr2PainterPool::PaintStrokes()
{
	TRINITY_STATS_ZONE( __FUNCTION__ );
	// Hidden painters' strokes wait until they are shown. Biggest on screen first: once one finds no room, the strokes of
	// the painters after it wait too, so they don't take the free units it waits for.
	uint32_t budget = STROKES_PER_FRAME;
	bool shortOfRoom = false;
	for( auto painter : m_painters )
	{
		if( !painter->IsShown() )
		{
			continue;
		}
		if( shortOfRoom )
		{
			painter->WaitForRoom();
			continue;
		}
		budget -= painter->PaintStrokes( budget );
		shortOfRoom = painter->m_shortOfRoom;
	}
}

void Tr2PainterPool::UploadImpacts( double now )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );
	std::vector<uint32_t> words;
	for( auto painter : m_painters )
	{
		m_impactsDrawn += painter->PackImpacts( now, m_impactBase, m_impactWords, words );
	}
	if( !words.empty() )
	{
		Upload( m_impactBase, uint32_t( words.size() ), words.data() );
	}
}

void Tr2PainterPool::Splat( Tr2RenderContext& renderContext )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );
	std::vector<SplatJob> jobs;
	std::vector<uint32_t> lists;
	BuildSplatJobs( jobs, lists );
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
	// A list entry holds its segment's index below the palette entry's bits
	if( m_segments.size() > LIST_SEGMENT_MASK )
	{
		if( !m_inputTooLargeLogged )
		{
			CCP_LOGWARN( "Tr2Painter: a frame has 2^%u segments or more; this frame's paint is lost, and the painters paint their strokes again", LIST_ENTRY_SHIFT );
			m_inputTooLargeLogged = true;
		}
		m_segments.clear();
		// The palettes changed for the lost paint, so texels may point at entries that now hold other stains
		m_bufferLost = true;
		return;
	}
	bool uploaded = UploadInput( m_jobsInput, "Tr2PainterPool jobs", uint32_t( sizeof( SplatJob ) ), uint32_t( jobs.size() ), jobs.data(), renderContext ) &&
		UploadInput( m_listsInput, "Tr2PainterPool lists", uint32_t( sizeof( uint32_t ) ), uint32_t( lists.size() ), lists.data(), renderContext ) &&
		UploadInput( m_segmentsInput, "Tr2PainterPool segments", uint32_t( sizeof( SplatSegment ) ), uint32_t( m_segments.size() ), m_segments.data(), renderContext );
	m_segments.clear();
	if( !uploaded )
	{
		// The palettes changed for the lost paint, as when there are too many segments
		m_bufferLost = true;
		return;
	}
	Tr2Renderer::RunComputeShader( m_effect, BlueSharedString( "Splat" ), groupsX, groupsY, 1, renderContext );
	CCP_STATS_ADD( painterSplatBricks, jobCount );
}

void Tr2PainterPool::BuildSplatJobs( std::vector<SplatJob>& jobs, std::vector<uint32_t>& lists )
{
	// One job per brick, listing the segments that reach it in the order they were painted, each with the palette entry
	// it leaves, as Painter.fx's Splat reads them
	std::sort( m_hits.begin(), m_hits.end(), []( const Hit& a, const Hit& b ) {
		return std::tie( a.page, a.local, a.segment ) < std::tie( b.page, b.local, b.segment );
	} );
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
		uint32_t staleEntries = 0;
		for( size_t i = end; i > first; --i )
		{
			const auto& hit = m_hits[i - 1];
			if( hit.generation != page.generation )
			{
				continue;
			}
			if( ( staleEntries & ( 1u << hit.entry ) ) == 0 )
			{
				lists.push_back( hit.segment | hit.entry << LIST_ENTRY_SHIFT );
			}
			staleEntries |= hit.stales;
		}
		std::reverse( lists.begin() + listStart + 1, lists.end() );
		lists[listStart] = uint32_t( lists.size() ) - listStart - 1;
		if( lists[listStart] == 0 )
		{
			lists.resize( listStart );
			continue;
		}
		const auto& s = m_slots[slot];
		SplatJob job = {};
		job.origin = s.painter->GetBrickOrigin( s.brick );
		job.texelSize = s.painter->GetTexel();
		job.stainStart = m_unitBase + slot * UNIT_WORDS;
		job.clearEntries = m_slots[slot].clear;
		job.listStart = listStart;
		m_slots[slot].clear = 0;
		jobs.push_back( job );
	}
}

bool Tr2PainterPool::UploadInput( Input& input, const char* name, uint32_t stride, uint32_t count, const void* data, Tr2RenderContext& renderContext )
{
	if( !input.buffer.IsValid() || input.buffer.GetSize() < uint64_t( count ) * stride )
	{
		// A power of two, so painting a little more each frame doesn't recreate it each time
		uint32_t capacity = 1024;
		while( capacity < count )
		{
			capacity *= 2;
		}
		input.buffer = Tr2BufferAL();
		if( FAILED( input.buffer.Create( stride, capacity, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE_OFTEN, nullptr, renderContext.GetPrimaryRenderContext() ) ) )
		{
			CCP_LOGERR( "Tr2Painter: failed to create the %u-element buffer %s; this frame's paint is lost, and the painters paint their strokes again", capacity, name );
			return false;
		}
		input.buffer.SetName( name );
		input.gpuBuffer->SetGpuBuffer( input.buffer );
	}
	if( FAILED( input.buffer.UpdateBuffer( 0, count * stride, data, renderContext ) ) )
	{
		CCP_LOGERR( "Tr2Painter: failed to upload %s; this frame's paint is lost, and the painters paint their strokes again", name );
		return false;
	}
	CCP_STATS_ADD( painterBytesUploaded, uint64_t( count ) * stride );
	return true;
}

// --------------------------------------------------------------------------------------
// Per frame

void Tr2PainterPool::UpdateForFrame( uint64_t frameNumber, double now, const std::vector<ITr2Paintable*>& paintables, Tr2RenderContext& renderContext )
{
	for( auto paintable : paintables )
	{
		paintable->UpdatePainter();
	}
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
	ON_BLOCK_EXIT( [&] { EndFrame(); } );
	TRINITY_STATS_SCOPED_TIME( painterUpdateTime );
	m_now = now;
	m_hasTime = true;
	++m_framesTotal;
	m_impactsDrawn = 0;
	// Before the painters take tables
	ReleaseRetiredTables();
	RetireExpiredStain( now );
	// The views since the last update, which the ranking and the fade-out follow
	for( auto painter : m_painters )
	{
		painter->TakeViews();
	}
	// Before the painters' BeginFrame, which moves to the levels chosen here: the fade-out counts the paint and the units
	// wanted as the last frame left them
	RankPainters();
	UpdateFadeOut();
	for( auto painter : m_painters )
	{
		painter->BeginFrame( now );
	}

	PrepareResources();
	bool canSplat = m_buffer.IsValid() && m_effect->GetShaderStateInterface();
	if( m_bufferLost && canSplat )
	{
		// The bricks' texels are lost, or don't match their palettes: paint the strokes into bricks again
		m_bufferLost = false;
		for( auto painter : m_painters )
		{
			painter->DropBricks();
		}
	}
	PaintStrokes();
	if( !canSplat )
	{
		// Nothing reaches the GPU this frame: drop what was queued for it, and paint the strokes into bricks again once
		// Splat can run
		m_segments.clear();
		m_hits.clear();
		for( auto slot : m_dirtyPalettes )
		{
			m_slots[slot].dirty = false;
		}
		m_dirtyPalettes.clear();
		m_bufferLost = true;
		return;
	}
	UploadPoolHeader( now );
	// Before the tables, which hold where each painter's impacts are
	UploadImpacts( now );
	for( auto painter : m_painters )
	{
		painter->UploadTable( m_uploadAll );
	}
	m_uploadAll = false;
	UploadDirtyNodes();
	// Splat writes only the texels after a slot's palette, so the palettes go with the other uploads, before it
	UploadDirtyPalettes();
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

void Tr2PainterPool::UploadPoolHeader( double now )
{
	double clock = ToStainSteps( now );
	clock -= STAIN_CLOCK_STEPS * std::floor( clock / STAIN_CLOCK_STEPS );
	PoolHeader header = {};
	header.unitBase = m_unitBase;
	header.stainClock = float( clock );
	header.stainFadeSteps = float( m_stainFadeTime / m_stainStep );
	Upload( 0, POOL_HEADER_WORDS, &header );
}

void Tr2PainterPool::UploadDirtyNodes()
{
	for( auto node : m_dirtyNodes )
	{
		// A node freed since is no longer reached, and its unit may hold a slot now
		auto block = m_nodes[node].entries;
		if( block != NO_SLOT )
		{
			Upload( m_unitBase + node * UNIT_WORDS, NODE_ENTRIES, &m_nodeEntries[size_t( block ) * NODE_ENTRIES] );
		}
	}
	m_dirtyNodes.clear();
}

void Tr2PainterPool::UploadDirtyPalettes()
{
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
			Upload( m_unitBase + slot * UNIT_WORDS, STAIN_PALETTE_WORDS, palette );
			s.dirty = false;
		}
	}
	m_dirtyPalettes.clear();
}

void Tr2PainterPool::EndFrame()
{
	TRINITY_STATS_ZONE( __FUNCTION__ );
	uint64_t strokes;
	uint64_t strokesWaiting;
	CountStrokes( strokes, strokesWaiting );
	CCP_STATS_SET( painterPainters, m_painters.size() );
	CCP_STATS_SET( painterStainBricks, m_slotsUsed );
	CCP_STATS_SET( painterNodes, m_nodesUsed );
	CCP_STATS_SET( painterTableWords, m_tableUsed );
	CCP_STATS_SET( painterStrokes, strokes );
	CCP_STATS_SET( painterStrokesWaiting, strokesWaiting );
	CCP_STATS_SET( painterStrokesWaitingForRoom, CountStrokesWaitingForRoom() );
	CCP_STATS_SET( painterImpacts, m_impactsDrawn );
	CCP_STATS_SET( painterBufferBytes, GetBufferBytes() );
}

// --------------------------------------------------------------------------------------
// Buffers

void Tr2PainterPool::DropBuffers()
{
	m_buffer = Tr2BufferAL();
	m_gpuBuffer->SetGpuBuffer( m_buffer );
	for( auto input : { &m_jobsInput, &m_listsInput, &m_segmentsInput } )
	{
		input->buffer = Tr2BufferAL();
		input->gpuBuffer->SetGpuBuffer( input->buffer );
	}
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
		// FlushUploads sets the source: m_pendingWords may move as it grows
		m_pendingRegions.push_back( { dstOffset, nullptr, size } );
	}
	return true;
}

void Tr2PainterPool::FlushUploads( Tr2RenderContext& renderContext )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );
	if( m_pendingRegions.empty() )
	{
		return;
	}
	// The regions' words are back to back, in order
	const uint32_t* source = m_pendingWords.data();
	for( auto& region : m_pendingRegions )
	{
		region.source = source;
		source += region.size / sizeof( uint32_t );
	}
	// One batched update a frame, so per-update costs (staging and barriers on DX12) are paid once
	auto bytes = uint32_t( m_pendingWords.size() * sizeof( uint32_t ) );
	bool failed = FAILED( m_buffer.UpdateBufferRegions( m_pendingRegions.data(), uint32_t( m_pendingRegions.size() ), renderContext ) );
	m_pendingWords.clear();
	m_pendingRegions.clear();
	if( failed )
	{
		// What the buffer holds is unknown
		CCP_LOGERR( "Tr2Painter: paint buffer upload failed; treating the buffer as lost" );
		ReleaseResources( TriStorage( 0 ) );
		return;
	}
	CCP_STATS_ADD( painterBytesUploaded, bytes );
}
