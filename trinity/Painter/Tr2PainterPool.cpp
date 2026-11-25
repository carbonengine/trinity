// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterPool.h"
#include "Tr2Painter.h"
#include "Tr2VariableStore.h"

using namespace Tr2PainterLayout;

CCP_STATS_DECLARE( painterPaintTime, "Trinity/Painter/PaintTime", true, CST_TIME, "Per-frame CPU time of Tr2Painter paint calls (PaintSegment, ClearRegion, Clear)" );
CCP_STATS_DECLARE( painterUpdateTime, "Trinity/Painter/UpdateTime", true, CST_TIME, "Per-frame CPU time of the painter pool's update: alive upkeep and uploading" );
CCP_STATS_DECLARE( painterResolveTime, "Trinity/Painter/ResolveTime", true, CST_TIME, "Per-frame CPU time of painter alive upkeep: retiring live bricks that died and refreshing brush curves" );
CCP_STATS_DECLARE( painterUploadTime, "Trinity/Painter/UploadTime", true, CST_TIME, "Per-frame CPU time of painter buffer uploads: queueing them, and the one batched buffer update that sends them" );
CCP_STATS_DECLARE( painterSegments, "Trinity/Painter/Segments", true, CST_COUNTER_LOW, "Segments painted per frame" );
CCP_STATS_DECLARE( painterBricksResolved, "Trinity/Painter/BricksResolved", true, CST_COUNTER_LOW, "Live painter bricks checked for death per frame" );
CCP_STATS_DECLARE( painterBricksUploaded, "Trinity/Painter/BricksUploaded", true, CST_COUNTER_LOW, "Painter bricks (stain and alive) uploaded per frame" );
CCP_STATS_DECLARE( painterBytesUploaded, "Trinity/Painter/BytesUploaded", true, CST_COUNTER_HIGH, "Bytes of painter bricks, pages and tables uploaded per frame" );
CCP_STATS_DECLARE( painterStainBricks, "Trinity/Painter/StainBricks", false, CST_COUNTER_LOW, "Stain bricks in use" );
CCP_STATS_DECLARE( painterAliveBricks, "Trinity/Painter/AliveBricks", false, CST_COUNTER_LOW, "Alive bricks in use" );
CCP_STATS_DECLARE( painterPages, "Trinity/Painter/Pages", false, CST_COUNTER_LOW, "Brick table pages in use" );

namespace
{
uint64_t NanosecondsSince( uint64_t timestamp )
{
	return uint64_t( double( CcpGetTimestamp() - timestamp ) * 1e9 / double( CcpGetTimestampFrequency() ) );
}

uint64_t ToMicroseconds( uint64_t nanoseconds )
{
	return ( nanoseconds + 500 ) / 1000;
}

// A frame counter: its name in GetStats (plus LastFrame or Total), and its blue statistic. Times count nanoseconds,
// and are reported in microseconds.
struct CounterInfo
{
	const char* name;
	bool isTime;
	CcpStaticStatisticsEntry& statistic;
};

// In Tr2PainterPool::Counter order
const CounterInfo COUNTERS[] = {
	{ "paintMicroseconds", true, g_ccpStatistics_painterPaintTime },
	{ "updateMicroseconds", true, g_ccpStatistics_painterUpdateTime },
	{ "resolveMicroseconds", true, g_ccpStatistics_painterResolveTime },
	{ "uploadMicroseconds", true, g_ccpStatistics_painterUploadTime },
	{ "segments", false, g_ccpStatistics_painterSegments },
	{ "bricksResolved", false, g_ccpStatistics_painterBricksResolved },
	{ "bricksUploaded", false, g_ccpStatistics_painterBricksUploaded },
	{ "bytesUploaded", false, g_ccpStatistics_painterBytesUploaded },
};

uint64_t ReportedValue( const CounterInfo& info, uint64_t value )
{
	return info.isTime ? ToMicroseconds( value ) : value;
}

// GetStats names per layer
const char* const LAYER_NAMES[LAYER_COUNT] = { "stain", "alive" };
const char* const EVICTED_NAMES[LAYER_COUNT] = { "evictedStainBricks", "evictedAliveBricks" };

// A brush entry is freed this long after its paint's latest death: alive deaths are rounded up to whole ticks, and
// shaders compare them with a float clock, so a texel can read its entry a little past the death the painter gave
constexpr double BRUSH_RELEASE_MARGIN_SECONDS = 2.0 / ALIVE_TICKS_PER_SECOND;

uint64_t PackHalf4( const Vector4& c )
{
	static_assert( sizeof( Float_16 ) == sizeof( uint16_t ), "Float_16 must be 16 bits" );
	Float_16 halves[4] = { Float_16( c.x ), Float_16( c.y ), Float_16( c.z ), Float_16( c.w ) };
	uint64_t packed;
	memcpy( &packed, halves, sizeof( packed ) );
	return packed;
}

/**
 * @brief Samples a brush's alive curve the way shaders read it: samples per tick, then CURVE_SAMPLES RGBA16F colours
 * from birth to death. Samples per tick stays 0 for a brush that leaves no glow, which shaders read as nothing alive.
 */
void SampleBrushCurve( const Tr2PainterBrush& brush, std::vector<uint32_t>& words )
{
	words.assign( BRUSH_CURVE_WORDS, 0u );
	if( !( brush.m_aliveTime > 0.0f ) )
	{
		return;
	}
	words[0] = FloatBits( float( ( CURVE_SAMPLES - 1 ) / ( double( brush.m_aliveTime ) * ALIVE_TICKS_PER_SECOND ) ) );
	for( uint32_t s = 0; s < CURVE_SAMPLES; ++s )
	{
		auto packed = PackHalf4( brush.EvaluateAliveColor( float( s ) / float( CURVE_SAMPLES - 1 ) ) );
		words[1 + 2 * s] = uint32_t( packed );
		words[2 + 2 * s] = uint32_t( packed >> 32 );
	}
}

// Never destroyed, like the global variable store; the device releases its buffer
RootNoLock<Tr2PainterPool>* g_painterPool = nullptr;
}

// --------------------------------------------------------------------------------------
// Tr2PainterPool

Tr2PainterPool::Tr2PainterPool( IRoot* ) :
	m_now( -std::numeric_limits<double>::infinity() )
{
	static_assert( std::size( COUNTERS ) == COUNTER_COUNT, "Every counter has its name and statistic" );
	m_gpuBuffer.CreateInstance();
	// Shaders declare PainterData with AutoRegister, so they find the buffer in the global store
	GlobalStore().RegisterVariable( "PainterData", static_cast<ITr2GpuBuffer*>( m_gpuBuffer ) );
	m_brushEntries.resize( MAX_BRUSHES );
	ResetSlots();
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
	if( !g_painterPool )
	{
		g_painterPool = new RootNoLock<Tr2PainterPool>();
	}
	return *g_painterPool;
}

Tr2PainterPool* Tr2PainterPool::GetIfCreated()
{
	return g_painterPool;
}

double Tr2PainterPool::SimTimeToSeconds( Be::Time simTime )
{
	// Exact, unlike TimeAsDouble, which rounds to milliseconds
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

double Tr2PainterPool::GetTime() const
{
	return m_now;
}

void Tr2PainterPool::OnSimClockRebase( Be::Time oldTime, Be::Time newTime )
{
	// Move every stored time with the clock, so paint keeps the age it had
	double shift = SimTimeToSeconds( newTime ) - SimTimeToSeconds( oldTime );
	if( m_hasTime )
	{
		m_now += shift;
	}
	m_slots[ALIVE].ShiftDeaths( shift );
	for( auto& entry : m_brushEntries )
	{
		entry.death += shift;
	}
	for( auto painter : m_painters )
	{
		painter->ShiftClock( shift );
	}
}

void Tr2PainterPool::RegisterPainter( Tr2Painter* painter )
{
	m_painters.push_back( painter );
}

void Tr2PainterPool::UnregisterPainter( Tr2Painter* painter )
{
	m_painters.erase( std::remove( m_painters.begin(), m_painters.end(), painter ), m_painters.end() );
}

// --------------------------------------------------------------------------------------
// Per frame

void Tr2PainterPool::UpdateForFrame( uint64_t frameNumber, double now )
{
	if( m_hasFrame && frameNumber == m_lastFrame )
	{
		return;
	}
	m_hasFrame = true;
	m_lastFrame = frameNumber;
	Update( now );
}

void Tr2PainterPool::Update( double now )
{
	TRINITY_STATS_ZONE( "Tr2PainterPool::Update" );
	auto start = CcpGetTimestamp();
	m_now = now;
	m_hasTime = true;
	// Also without painters, so the pool doesn't keep brushes it no longer needs
	ReleaseExpiredBrushes( now );
	if( m_painters.empty() )
	{
		// Nothing to resolve or upload, and no reason to create the buffer yet
		FlushUploads();
		EndFrame( NanosecondsSince( start ) );
		return;
	}

	bool hadResources = HasResources();
	PrepareResources();
	if( HasResources() && ( !hadResources || m_resourcesLost ) )
	{
		// The buffer is new: upload everything from the CPU copy
		m_resourcesLost = false;
		Upload( 0, POOL_HEADER_WORDS, m_regionBase );
		MarkBrushCurvesDirty();
		for( auto painter : m_painters )
		{
			painter->MarkAllDirty();
		}
		for( uint32_t page = 0; page < m_pageRefs.size(); ++page )
		{
			if( m_pageRefs[page] != 0 )
			{
				MarkPageDirty( page );
			}
		}
	}

	// Painters that can paint again paint what they queued. Every painter does this before any of them uploads its
	// frame, as painting can evict other painters' bricks.
	for( auto painter : m_painters )
	{
		painter->BeginFrame();
	}
	RetireDeadAlive( now );
	for( auto painter : m_painters )
	{
		painter->UpdatePaint( now );
	}
	RefreshBrushCurves();
	UploadDirtyPages();
	// Everything the frame uploads goes in one batch, so per-update costs (staging allocation and barriers on DX12, a
	// staging buffer on Metal) are paid once a frame
	FlushUploads();

	EndFrame( NanosecondsSince( start ) );
}

void Tr2PainterPool::RetireDeadAlive( double now )
{
	auto& slots = m_slots[ALIVE];
	auto live = slots.GetUsedCount();
	if( live == 0 )
	{
		return;
	}
	TRINITY_STATS_ZONE( "Tr2PainterPool::RetireDeadAlive" );
	auto start = CcpGetTimestamp();
	// Shaders turn alive state into colour, so a live brick needs no work until its latest death has passed
	Tr2PainterSlotPool::Owner owner;
	while( slots.TakeDead( now, owner ) )
	{
		owner.painter->OnSlotReleased( ALIVE, owner.brickKey );
	}
	Count( COUNTER_RESOLVE_TIME, NanosecondsSince( start ) );
	Count( COUNTER_BRICKS_RESOLVED, live );
}

void Tr2PainterPool::Count( Counter counter, uint64_t value )
{
	const auto& info = COUNTERS[counter];
	if( info.isTime )
	{
		info.statistic.Add( double( value ) * 1e-9 );
	}
	else
	{
		info.statistic.Add( int64_t( value ) );
	}
	m_frameCounters[counter] += value;
}

void Tr2PainterPool::EndFrame( uint64_t updateNanoseconds )
{
	Count( COUNTER_UPDATE_TIME, updateNanoseconds );
	CCP_STATS_SET( painterStainBricks, m_slots[STAIN].GetUsedCount() );
	CCP_STATS_SET( painterAliveBricks, m_slots[ALIVE].GetUsedCount() );
	CCP_STATS_SET( painterPages, m_pageRefs.size() - m_pageFree.size() );

	m_lastFrameCounters = m_frameCounters;
	m_frameCounters = Counters{};
	m_peakPaintNanoseconds = std::max( m_peakPaintNanoseconds, m_lastFrameCounters[COUNTER_PAINT_TIME] );
	m_peakUpdateNanoseconds = std::max( m_peakUpdateNanoseconds, m_lastFrameCounters[COUNTER_UPDATE_TIME] );
	for( uint32_t counter = 0; counter < COUNTER_COUNT; ++counter )
	{
		m_totalCounters[counter] += m_lastFrameCounters[counter];
	}
	++m_totalFrames;
}

void Tr2PainterPool::ResetPeaks()
{
	m_peakPaintNanoseconds = 0;
	m_peakUpdateNanoseconds = 0;
}

Tr2PainterPool::PaintCallScope::PaintCallScope( uint32_t segments ) :
	m_start( CcpGetTimestamp() ),
	m_segments( segments )
{
}

Tr2PainterPool::PaintCallScope::~PaintCallScope()
{
	// The pool doesn't exist before the first paint that gets far enough to register
	if( auto pool = Tr2PainterPool::GetIfCreated() )
	{
		pool->Count( COUNTER_PAINT_TIME, NanosecondsSince( m_start ) );
		pool->Count( COUNTER_SEGMENTS, m_segments );
	}
}

void Tr2PainterPool::PaintCallScope::AddSegments( uint32_t segments )
{
	m_segments += segments;
}

void Tr2PainterPool::CountDroppedBrick()
{
	++m_droppedBricks;
}

void Tr2PainterPool::CountDeferredSegment()
{
	++m_deferredSegmentsTotal;
}

// --------------------------------------------------------------------------------------
// Capacities and stats

void Tr2PainterPool::ComputeRegions()
{
	uint64_t base[POOL_HEADER_WORDS];
	base[POOL_HEADER_PAGE_BASE] = POOL_HEADER_WORDS;
	base[POOL_HEADER_LAYER_BASE + STAIN] = base[POOL_HEADER_PAGE_BASE] + uint64_t( m_pageCapacity ) * PAGE_ENTRY_COUNT;
	base[POOL_HEADER_LAYER_BASE + ALIVE] = base[POOL_HEADER_LAYER_BASE + STAIN] + uint64_t( m_layerCapacity[STAIN] ) * BRICK_TEXEL_COUNT;
	base[POOL_HEADER_TABLE_BASE] = base[POOL_HEADER_LAYER_BASE + ALIVE] + uint64_t( m_layerCapacity[ALIVE] ) * BRICK_TEXEL_COUNT;
	base[POOL_HEADER_CURVE_BASE] = base[POOL_HEADER_TABLE_BASE] + m_tableCapacity;
	base[POOL_HEADER_COARSE_BASE] = base[POOL_HEADER_CURVE_BASE] + BRUSH_CURVE_REGION_WORDS;
	uint64_t bufferWords = base[POOL_HEADER_COARSE_BASE] + uint64_t( m_coarseCapacity ) * COARSE_BLOCK_WORDS;
	// SetCapacities keeps the total within MAX_BUFFER_WORDS, which fits 32 bits
	for( uint32_t word = 0; word < POOL_HEADER_WORDS; ++word )
	{
		m_regionBase[word] = uint32_t( base[word] );
	}
	m_bufferWords = uint32_t( bufferWords );
}

void Tr2PainterPool::ResetSlots()
{
	ComputeRegions();

	for( uint32_t layer = 0; layer < LAYER_COUNT; ++layer )
	{
		m_slots[layer].Reset( m_layerCapacity[layer] );
	}

	m_pageEntries.assign( size_t( m_pageCapacity ) * PAGE_ENTRY_COUNT, 0 );
	m_pageRefs.assign( m_pageCapacity, 0 );
	m_pageFree.resize( m_pageCapacity );
	for( uint32_t i = 0; i < m_pageCapacity; ++i )
	{
		// Popped from the back, so page 0 is used first
		m_pageFree[i] = m_pageCapacity - 1 - i;
	}
	m_pageDirty.assign( m_pageCapacity, 0 );
	m_dirtyPages.clear();

	m_tableFree.clear();
	m_tableFree.emplace( 0u, m_tableCapacity );
	m_tableUsed = 0;

	m_coarseFree.resize( m_coarseCapacity );
	for( uint32_t i = 0; i < m_coarseCapacity; ++i )
	{
		m_coarseFree[i] = m_coarseCapacity - 1 - i;
	}
}

bool Tr2PainterPool::HasPaint() const
{
	return m_slots[STAIN].GetUsedCount() != 0 || m_slots[ALIVE].GetUsedCount() != 0 || m_pageFree.size() != m_pageRefs.size() ||
		   m_coarseFree.size() != m_coarseCapacity;
}

BlueStdResult Tr2PainterPool::SetCapacities( uint32_t stainBricks, uint32_t aliveBricks, uint32_t pages, uint32_t tableWords, uint32_t coarseBlocks )
{
	if( stainBricks == 0 || stainBricks > MAX_SLOTS || aliveBricks == 0 || aliveBricks > MAX_SLOTS )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "Brick capacities must be between 1 and 65535" );
	}
	if( pages == 0 || pages > MAX_PAGES )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "Page capacity must be between 1 and 1048575" );
	}
	if( tableWords < PAINTER_HEADER_WORDS + 1 )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "Table capacity must hold at least one painter header and table entry (9 words)" );
	}
	if( coarseBlocks > MAX_COARSE_BLOCKS )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "Coarse block capacity must be between 0 and 4095" );
	}
	uint64_t words = POOL_HEADER_WORDS + uint64_t( pages ) * PAGE_ENTRY_COUNT + ( uint64_t( stainBricks ) + aliveBricks ) * BRICK_TEXEL_COUNT +
					 tableWords + BRUSH_CURVE_REGION_WORDS + uint64_t( coarseBlocks ) * COARSE_BLOCK_WORDS;
	if( words > MAX_BUFFER_WORDS )
	{
		return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "Capacities need more than 2^27 words of buffer; lower them" );
	}
	if( HasPaint() )
	{
		return BlueStdResult( BLUE_STD_RESULT_RUNTIME_ERROR, "Capacities can only change while no painter holds paint; clear the painters first" );
	}
	m_layerCapacity[STAIN] = stainBricks;
	m_layerCapacity[ALIVE] = aliveBricks;
	m_pageCapacity = pages;
	m_tableCapacity = tableWords;
	m_coarseCapacity = coarseBlocks;
	ResetSlots();

	// The table ranges went with the old layout; painters allocate new ones on the next Update
	for( auto painter : m_painters )
	{
		painter->OnTablesReset();
	}
	// Recreated at the new size on the next Update
	ReleaseBuffer();
	return BlueStdResult();
}

std::map<std::string, uint64_t> Tr2PainterPool::GetStats() const
{
	std::map<std::string, uint64_t> stats;
	for( uint32_t layer = 0; layer < LAYER_COUNT; ++layer )
	{
		stats[std::string( LAYER_NAMES[layer] ) + "BricksCapacity"] = m_slots[layer].GetCapacity();
		stats[std::string( LAYER_NAMES[layer] ) + "BricksUsed"] = m_slots[layer].GetUsedCount();
		stats[EVICTED_NAMES[layer]] = m_evictedBricks[layer];
	}
	stats["pagesCapacity"] = m_pageRefs.size();
	stats["pagesUsed"] = m_pageRefs.size() - m_pageFree.size();
	stats["tableWordsCapacity"] = m_tableCapacity;
	stats["tableWordsUsed"] = m_tableUsed;
	stats["coarseBlocksCapacity"] = m_coarseCapacity;
	stats["coarseBlocksUsed"] = m_coarseCapacity - m_coarseFree.size();
	stats["brushesCapacity"] = m_brushEntries.size();
	stats["brushesUsed"] = std::count_if( m_brushEntries.begin(), m_brushEntries.end(), []( const BrushEntry& entry ) { return bool( entry.brush ); } );
	stats["bufferBytes"] = HasResources() ? uint64_t( m_bufferWords ) * sizeof( uint32_t ) : 0;
	stats["painters"] = m_painters.size();
	stats["droppedBricks"] = m_droppedBricks;
	uint64_t deferred = 0;
	for( auto painter : m_painters )
	{
		deferred += painter->GetDeferredSegmentCount();
	}
	stats["deferredSegments"] = deferred;
	stats["deferredSegmentsTotal"] = m_deferredSegmentsTotal;

	// The last frame (paint calls since the Update before it, and that Update's own work), and every frame's
	for( uint32_t counter = 0; counter < COUNTER_COUNT; ++counter )
	{
		const auto& info = COUNTERS[counter];
		stats[std::string( info.name ) + "LastFrame"] = ReportedValue( info, m_lastFrameCounters[counter] );
		stats[std::string( info.name ) + "Total"] = ReportedValue( info, m_totalCounters[counter] );
	}
	stats["framesTotal"] = m_totalFrames;
	stats["peakPaintMicroseconds"] = ToMicroseconds( m_peakPaintNanoseconds );
	stats["peakUpdateMicroseconds"] = ToMicroseconds( m_peakUpdateNanoseconds );
	return stats;
}

// --------------------------------------------------------------------------------------
// Buffer

ITr2GpuBuffer* Tr2PainterPool::GetBuffer() const
{
	return m_gpuBuffer;
}

bool Tr2PainterPool::DebugReadBuffer( std::vector<uint32_t>& words )
{
	words.clear();
	if( !m_buffer.IsValid() )
	{
		return false;
	}
	FlushUploads();
	USE_MAIN_THREAD_RENDER_CONTEXT();
	const uint32_t* data = nullptr;
	if( FAILED( m_buffer.MapForReading( data, renderContext ) ) )
	{
		return false;
	}
	words.assign( data, data + m_buffer.GetSize() / sizeof( uint32_t ) );
	m_buffer.UnmapForReading( renderContext );
	return true;
}

bool Tr2PainterPool::HasResources() const
{
	return m_buffer.IsValid();
}

void Tr2PainterPool::ReleaseBuffer()
{
	DiscardUploads();
	m_buffer = Tr2BufferAL();
	m_gpuBuffer->SetGpuBuffer( m_buffer );
	for( auto painter : m_painters )
	{
		painter->OnBufferReleased();
	}
}

void Tr2PainterPool::ReleaseResources( TriStorage )
{
	ReleaseBuffer();
	m_resourcesLost = true;
}

bool Tr2PainterPool::OnPrepareResources()
{
	if( m_buffer.IsValid() )
	{
		return true;
	}
	Tr2BufferAL buffer;
	{
		USE_MAIN_THREAD_RENDER_CONTEXT();
		// READ only lets DebugReadBuffer map it; no platform creates the buffer differently for it
		if( FAILED( buffer.Create( uint32_t( sizeof( uint32_t ) ), m_bufferWords, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE | Tr2CpuUsage::READ, nullptr, renderContext ) ) )
		{
			CCP_LOGERR( "Tr2Painter: failed to create the %u-word paint buffer", m_bufferWords );
			return true;
		}
	}
	buffer.SetName( "Tr2PainterPool" );
	m_buffer = buffer;
	m_gpuBuffer->SetGpuBuffer( m_buffer );
	return true;
}

// --------------------------------------------------------------------------------------
// Brush table

uint32_t Tr2PainterPool::AcquireBrush( Tr2PainterBrush* brush, double death )
{
	auto free = NO_SLOT;
	for( uint32_t index = 0; index < m_brushEntries.size(); ++index )
	{
		auto& entry = m_brushEntries[index];
		if( entry.brush == brush )
		{
			entry.death = std::max( entry.death, death );
			return index;
		}
		if( !entry.brush && free == NO_SLOT )
		{
			free = index;
		}
	}
	if( free == NO_SLOT )
	{
		if( !m_brushesFullLogged )
		{
			CCP_LOGERR( "Tr2Painter: all %u brush entries hold brushes whose paint still glows; painting stain only, without glow, until one stops", MAX_BRUSHES );
			m_brushesFullLogged = true;
		}
		return NO_SLOT;
	}
	auto& entry = m_brushEntries[free];
	entry.brush = brush;
	entry.death = death;
	entry.curve.clear();
	entry.uploaded = false;
	return free;
}

const Tr2PainterBrush* Tr2PainterPool::GetBrush( uint32_t entry ) const
{
	return entry < m_brushEntries.size() ? m_brushEntries[entry].brush.p : nullptr;
}

void Tr2PainterPool::ReleaseExpiredBrushes( double now )
{
	for( auto& entry : m_brushEntries )
	{
		if( entry.brush && entry.death + BRUSH_RELEASE_MARGIN_SECONDS <= now )
		{
			// No texel holding the entry glows any more, so another brush can take it
			entry = BrushEntry();
			m_brushesFullLogged = false;
		}
	}
}

void Tr2PainterPool::RefreshBrushCurves()
{
	auto start = CcpGetTimestamp();
	bool any = false;
	std::vector<uint32_t> words;
	for( uint32_t index = 0; index < m_brushEntries.size(); ++index )
	{
		auto& entry = m_brushEntries[index];
		if( !entry.brush )
		{
			continue;
		}
		any = true;
		SampleBrushCurve( *entry.brush, words );
		if( words != entry.curve )
		{
			entry.curve.swap( words );
			entry.uploaded = false;
		}
		if( !entry.uploaded )
		{
			entry.uploaded = Upload( m_regionBase[POOL_HEADER_CURVE_BASE] + index * BRUSH_CURVE_WORDS, BRUSH_CURVE_WORDS, entry.curve.data() );
		}
	}
	if( any )
	{
		Count( COUNTER_RESOLVE_TIME, NanosecondsSince( start ) );
	}
}

void Tr2PainterPool::MarkBrushCurvesDirty()
{
	for( auto& entry : m_brushEntries )
	{
		entry.uploaded = false;
	}
}

// --------------------------------------------------------------------------------------
// Table region

uint32_t Tr2PainterPool::AllocateTable( uint32_t words )
{
	// First fit
	for( auto it = m_tableFree.begin(); it != m_tableFree.end(); ++it )
	{
		if( it->second < words )
		{
			continue;
		}
		auto offset = it->first;
		auto remaining = it->second - words;
		m_tableFree.erase( it );
		if( remaining != 0 )
		{
			m_tableFree.emplace( offset + words, remaining );
		}
		m_tableUsed += words;
		return m_regionBase[POOL_HEADER_TABLE_BASE] + offset;
	}
	return NO_SLOT;
}

void Tr2PainterPool::FreeTable( uint32_t offset, uint32_t words )
{
	auto tableBase = m_regionBase[POOL_HEADER_TABLE_BASE];
	if( offset < tableBase || words == 0 )
	{
		return;
	}
	offset -= tableBase;
	m_tableUsed -= std::min( words, m_tableUsed );

	// Merge with the free ranges on either side
	auto next = m_tableFree.lower_bound( offset );
	if( next != m_tableFree.end() && offset + words == next->first )
	{
		words += next->second;
		next = m_tableFree.erase( next );
	}
	if( next != m_tableFree.begin() )
	{
		auto previous = std::prev( next );
		if( previous->first + previous->second == offset )
		{
			previous->second += words;
			return;
		}
	}
	m_tableFree.emplace( offset, words );
}

// --------------------------------------------------------------------------------------
// Brick slots

uint32_t Tr2PainterPool::AllocateSlot( Layer layer, Tr2Painter* painter, uint32_t brickKey )
{
	Tr2PainterSlotPool::Owner evicted;
	auto slot = m_slots[layer].Allocate( { painter, brickKey }, evicted );
	if( evicted.painter )
	{
		++m_evictedBricks[layer];
		evicted.painter->OnSlotReleased( layer, evicted.brickKey );
	}
	return slot;
}

void Tr2PainterPool::FreeSlot( Layer layer, uint32_t slot )
{
	m_slots[layer].Free( slot );
}

void Tr2PainterPool::OnSlotPainted( Layer layer, uint32_t slot, double death )
{
	m_slots[layer].Painted( slot, death );
}

void Tr2PainterPool::UploadBrick( Layer layer, uint32_t slot, const uint32_t* texels )
{
	Upload( m_regionBase[POOL_HEADER_LAYER_BASE + layer] + slot * BRICK_TEXEL_COUNT, BRICK_TEXEL_COUNT, texels );
	Count( COUNTER_BRICKS_UPLOADED, 1 );
}

// --------------------------------------------------------------------------------------
// Pages

uint32_t Tr2PainterPool::AllocatePage()
{
	if( m_pageFree.empty() )
	{
		return NO_SLOT;
	}
	auto page = m_pageFree.back();
	m_pageFree.pop_back();
	std::fill_n( m_pageEntries.begin() + size_t( page ) * PAGE_ENTRY_COUNT, PAGE_ENTRY_COUNT, 0u );
	m_pageRefs[page] = 0;
	MarkPageDirty( page );
	return page;
}

void Tr2PainterPool::MarkPageDirty( uint32_t page )
{
	if( !m_pageDirty[page] )
	{
		m_pageDirty[page] = 1;
		m_dirtyPages.push_back( page );
	}
}

void Tr2PainterPool::SetPageEntry( uint32_t page, uint32_t localIndex, uint32_t entry )
{
	auto& stored = m_pageEntries[size_t( page ) * PAGE_ENTRY_COUNT + localIndex];
	if( stored != entry )
	{
		stored = entry;
		MarkPageDirty( page );
	}
}

uint32_t Tr2PainterPool::GetPageEntry( uint32_t page, uint32_t localIndex ) const
{
	return m_pageEntries[size_t( page ) * PAGE_ENTRY_COUNT + localIndex];
}

void Tr2PainterPool::AddPageRef( uint32_t page )
{
	++m_pageRefs[page];
}

bool Tr2PainterPool::ReleasePageRef( uint32_t page )
{
	if( m_pageRefs[page] == 0 )
	{
		return false;
	}
	if( --m_pageRefs[page] != 0 )
	{
		return false;
	}
	m_pageFree.push_back( page );
	return true;
}

void Tr2PainterPool::UploadDirtyPages()
{
	for( auto page : m_dirtyPages )
	{
		m_pageDirty[page] = 0;
		Upload( m_regionBase[POOL_HEADER_PAGE_BASE] + page * PAGE_ENTRY_COUNT, PAGE_ENTRY_COUNT, &m_pageEntries[size_t( page ) * PAGE_ENTRY_COUNT] );
	}
	m_dirtyPages.clear();
}

// --------------------------------------------------------------------------------------
// Coarse blocks

uint32_t Tr2PainterPool::AllocateCoarseBlock()
{
	if( m_coarseFree.empty() )
	{
		return NO_SLOT;
	}
	auto block = m_coarseFree.back();
	m_coarseFree.pop_back();
	return block;
}

void Tr2PainterPool::FreeCoarseBlock( uint32_t block )
{
	if( block < m_coarseCapacity )
	{
		m_coarseFree.push_back( block );
	}
}

void Tr2PainterPool::UploadCoarseBlock( uint32_t block, const uint32_t* corners )
{
	Upload( m_regionBase[POOL_HEADER_COARSE_BASE] + block * COARSE_BLOCK_WORDS, COARSE_BLOCK_WORDS, corners );
}

// --------------------------------------------------------------------------------------
// Uploads

bool Tr2PainterPool::Upload( uint32_t offset, uint32_t count, const void* data )
{
	if( !m_buffer.IsValid() || uint64_t( offset ) + count > m_bufferWords )
	{
		return false;
	}
	if( count == 0 )
	{
		return true;
	}
	// More queued than the buffer holds means words were queued more than once; sending them now keeps the staging
	// memory, and the byte offsets, within the buffer's size. The flush counts its own time.
	if( m_pendingWords.size() + count > m_bufferWords )
	{
		FlushUploads();
	}
	auto start = CcpGetTimestamp();
	auto words = static_cast<const uint32_t*>( data );
	auto srcOffset = uint32_t( m_pendingWords.size() * sizeof( uint32_t ) );
	auto dstOffset = offset * uint32_t( sizeof( uint32_t ) );
	auto size = count * uint32_t( sizeof( uint32_t ) );
	m_pendingWords.insert( m_pendingWords.end(), words, words + count );
	// The words are queued back to back, so a write that continues the last one in the buffer extends its region
	if( !m_pendingRegions.empty() && m_pendingRegions.back().dstOffset + m_pendingRegions.back().size == dstOffset )
	{
		m_pendingRegions.back().size += size;
	}
	else
	{
		m_pendingRegions.push_back( { dstOffset, srcOffset, size } );
	}
	Count( COUNTER_UPLOAD_TIME, NanosecondsSince( start ) );
	return true;
}

void Tr2PainterPool::FlushUploads()
{
	if( m_pendingRegions.empty() )
	{
		return;
	}
	TRINITY_STATS_ZONE( "Tr2PainterPool::FlushUploads" );
	auto start = CcpGetTimestamp();
	auto bytes = uint32_t( m_pendingWords.size() * sizeof( uint32_t ) );
	bool uploaded = false;
	if( m_buffer.IsValid() )
	{
		USE_MAIN_THREAD_RENDER_CONTEXT();
		uploaded = SUCCEEDED( m_buffer.UpdateBufferRegions( m_pendingRegions.data(), uint32_t( m_pendingRegions.size() ), m_pendingWords.data(), bytes, renderContext ) );
	}
	DiscardUploads();

	if( uploaded )
	{
		m_uploadFailed = false;
	}
	else
	{
		if( !m_uploadFailed )
		{
			CCP_LOGERR( "Tr2Painter: buffer upload failed; uploading all paint again on the next frame" );
			m_uploadFailed = true;
		}
		bytes = 0;
		// What the buffer holds is unknown: painters stop sampling until the next Update uploads everything again
		if( m_buffer.IsValid() )
		{
			m_resourcesLost = true;
			for( auto painter : m_painters )
			{
				painter->OnBufferReleased();
			}
		}
	}
	Count( COUNTER_UPLOAD_TIME, NanosecondsSince( start ) );
	Count( COUNTER_BYTES_UPLOADED, bytes );
}

void Tr2PainterPool::DiscardUploads()
{
	m_pendingRegions.clear();
	// Frames reuse the staging memory, but a burst (a big paint, a full re-upload) shouldn't keep it for good
	constexpr size_t MAX_KEPT_STAGING_WORDS = size_t( 1 ) << 22;
	if( m_pendingWords.capacity() > MAX_KEPT_STAGING_WORDS )
	{
		std::vector<uint32_t>().swap( m_pendingWords );
	}
	else
	{
		m_pendingWords.clear();
	}
}
