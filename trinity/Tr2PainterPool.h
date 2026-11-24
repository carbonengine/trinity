// Copyright © 2026 CCP ehf.

#pragma once

#include "Tr2DeviceResource.h"
#include "Tr2PainterBrush.h"
#include "Tr2RuntimeGpuBuffer.h"

#include <chrono>

class Tr2Painter;
BLUE_CLASS_IMPL( Tr2PainterPool );

/**
 * @brief Brick, table and buffer layout shared by Tr2Painter, Tr2PainterPool and the consumer shader include
 * (Painter.fxh), which must agree on it.
 *
 * All paint lives in one StructuredBuffer<uint>, the PainterData shader variable, in words (uints):
 * - Words 0-5, the pool header: where the page, stain, alive, table, brush curve and coarse regions start.
 * - Page region: pages of 8^3 entries. An entry holds stain slot + 1 in bits 0-15 and alive slot + 1 in bits 16-31.
 * - Stain region: bricks of 8^3 texels, one RGBA8 word per texel (r in the low byte).
 * - Alive region: bricks of 8^3 texels, one word per texel holding the alive state: death time in ticks since the
 *   painter's epoch (bits 8-31) and brush id (bits 0-7), 0 = nothing alive. Shaders turn it into colour. The brush id
 *   is an entry in the pool's brush table.
 * - Table region: one range per painter, found at the painter's buffer index:
 *   - A painter header: origin in object units (3 floats), 1 / texel size in object units (float), top-level table
 *     dimensions (3 uints), and the painter's clock: the current time in ticks since its epoch (float).
 *   - The top-level table, one entry per 8^3 bricks: page index + 1 in bits 0-19 (0 = nothing painted there), and
 *     coarse block + 1 in bits 20-31 (0 = none).
 * - Brush curve region: MAX_BRUSHES entries of BRUSH_CURVE_WORDS, one per entry of the pool's brush table: its
 *   curve samples per tick (float, (CURVE_SAMPLES - 1) / alive ticks, 0 = no glow) and CURVE_SAMPLES RGBA16F colours,
 *   two words each, evenly spaced from birth (sample 0) to death.
 * - Coarse region: blocks of COARSE_BLOCK_WORDS, one per page of a painter that keeps coarse stain: the stain at the
 *   page's brick corners, (PAGE_BRICKS + 1)^3 RGBA8 words. Neighbouring pages share their faces' corners. Shaders
 *   fall back to it where a brick has no stain slot.
 * Texels within a brick, entries within a page and corners within a coarse block are ordered x fastest, then y, then
 * z.
 */
namespace Tr2PainterLayout
{
// Texels per brick axis
constexpr uint32_t BRICK_TEXELS = 8;
// Texel intervals per brick axis: neighbouring bricks share faces
constexpr uint32_t BRICK_SPAN = BRICK_TEXELS - 1;
constexpr uint32_t BRICK_TEXEL_COUNT = BRICK_TEXELS * BRICK_TEXELS * BRICK_TEXELS;
// Bricks per page axis, i.e. per top-level table entry
constexpr uint32_t PAGE_BRICKS = 8;
constexpr uint32_t PAGE_ENTRY_COUNT = PAGE_BRICKS * PAGE_BRICKS * PAGE_BRICKS;
// Slot + 1 is stored in 16 bits of a page entry
constexpr uint32_t MAX_SLOTS = 0xffff;
// A top-level table entry holds page index + 1 in its low TOP_PAGE_BITS bits and coarse block + 1 above them
constexpr uint32_t TOP_PAGE_BITS = 20;
constexpr uint32_t TOP_PAGE_MASK = ( 1u << TOP_PAGE_BITS ) - 1;
constexpr uint32_t MAX_PAGES = TOP_PAGE_MASK;
constexpr uint32_t MAX_COARSE_BLOCKS = ( 1u << ( 32 - TOP_PAGE_BITS ) ) - 1;
// Brick corners per coarse block axis
constexpr uint32_t COARSE_CORNERS = PAGE_BRICKS + 1;
constexpr uint32_t MAX_BRUSHES = 256;
// Alive state: death time in ticks since the painter epoch (bits 8-31), brush id (bits 0-7)
constexpr double ALIVE_TICKS_PER_SECOND = 240.0;
constexpr uint32_t ALIVE_MAX_TICKS = ( 1u << 24 ) - 1;
constexpr uint32_t NO_SLOT = 0xffffffff;

// Words per block in the buffer
constexpr uint32_t POOL_HEADER_WORDS = 6;
constexpr uint32_t PAGE_WORDS = PAGE_ENTRY_COUNT;
constexpr uint32_t STAIN_BRICK_WORDS = BRICK_TEXEL_COUNT;
constexpr uint32_t ALIVE_BRICK_WORDS = BRICK_TEXEL_COUNT;
constexpr uint32_t PAINTER_HEADER_WORDS = 8;
// Header word holding the painter's clock
constexpr uint32_t PAINTER_CLOCK_WORD = 7;
// Colours per brush curve; shaders pick the nearest
constexpr uint32_t CURVE_SAMPLES = 256;
// Words per brush entry in the brush curve region: samples per tick, then two words per sample
constexpr uint32_t BRUSH_CURVE_WORDS = 1 + 2 * CURVE_SAMPLES;
constexpr uint32_t BRUSH_CURVE_REGION_WORDS = MAX_BRUSHES * BRUSH_CURVE_WORDS;
constexpr uint32_t COARSE_BLOCK_WORDS = COARSE_CORNERS * COARSE_CORNERS * COARSE_CORNERS;
// Most words the buffer may hold: the structured buffer element limit on D3D11
constexpr uint64_t MAX_BUFFER_WORDS = uint64_t( 1 ) << 27;

constexpr uint32_t DEFAULT_STAIN_BRICKS = 8192;
constexpr uint32_t DEFAULT_ALIVE_BRICKS = 1024;
constexpr uint32_t DEFAULT_PAGES = 1024;
constexpr uint32_t DEFAULT_TABLE_WORDS = 1u << 20;
constexpr uint32_t DEFAULT_COARSE_BLOCKS = 0;

inline uint32_t FloatBits( float v )
{
	uint32_t bits;
	memcpy( &bits, &v, sizeof( bits ) );
	return bits;
}
}
/**
 * @brief Measures elapsed CPU time for the painter's timing stats.
 */
class Tr2PainterStopwatch
{
public:
	Tr2PainterStopwatch() :
		m_start( std::chrono::steady_clock::now() )
	{
	}

	uint64_t GetNanoseconds() const
	{
		return uint64_t( std::chrono::duration_cast<std::chrono::nanoseconds>( std::chrono::steady_clock::now() - m_start ).count() );
	}

private:
	std::chrono::steady_clock::time_point m_start;
};

/**
 * @brief The process-wide store behind every Tr2Painter: one structured buffer holding every painter's tables, the
 * page pool, the stain and alive brick slots, the brush table's alive curves and the coarse stain blocks, and the
 * per-frame work (retiring
 * alive bricks that died, refreshing the curves of brushes that still glow, and uploading what changed). The buffer is
 * the PainterData shader variable in the global variable store; shaders find a painter's part of it through the index
 * the painter's owner puts in its per-object data (see Tr2Painter::GetBufferIndex). Get it with
 * trinity.GetPainterPool().
 */
class Tr2PainterPool : public IRoot,
					   public Tr2DeviceResource,
					   public ISimTimeRebaseNotify
{
public:
	EXPOSE_TO_BLUE();

	Tr2PainterPool( IRoot* lockobj = nullptr );
	~Tr2PainterPool();

	/**
	 * @brief Returns the process-wide pool, creating it on first use.
	 */
	static Tr2PainterPool& Get();

	/**
	 * @brief Returns the process-wide pool if a painter has created it, otherwise null. For per-frame drivers, so
	 * that scenes without painters don't create it.
	 */
	static Tr2PainterPool* GetIfCreated();

	/**
	 * @brief Converts blue sim time to the seconds the pool's clock runs in.
	 */
	static double SimTimeToSeconds( Be::Time simTime );

	/**
	 * @brief Retires alive bricks that died by the given time, sets the painters' clocks to it, and uploads changed
	 * bricks, pages and tables. Call once per frame. Does no work and creates no buffer while no painter is registered.
	 * Space scenes call it with sim time (SimTimeToSeconds); other callers should use the same clock.
	 * @param now Current time in seconds.
	 */
	void Update( double now );

	/**
	 * @brief Calls Update for the first call with a given frame number and ignores the rest, so every scene can
	 * drive the pool and it still updates once per frame.
	 */
	void UpdateForFrame( uint64_t frameNumber, double now );

	/**
	 * @brief Sets the capacities of the stain and alive brick slots, the page pool, the table region (in words,
	 * shared by every painter's header and top-level table), and the coarse blocks (one per page of a painter that
	 * keeps coarse stain; 0 = none). Fails while any painter holds paint. Painters get new table ranges on the next
	 * Update.
	 */
	BlueStdResult SetCapacities( uint32_t stainBricks, uint32_t aliveBricks, uint32_t pages, uint32_t tableWords, uint32_t coarseBlocks );

	/**
	 * @brief Returns used and capacity counts per pool, upload and eviction counters, and CPU timings: the last
	 * frame's (paint calls since the Update before it, and that Update's own work), peaks since ResetPeaks, and
	 * running totals to average over a stretch of frames.
	 */
	std::map<std::string, uint64_t> GetStats() const;

	/**
	 * @brief Resets the peak paint and update times GetStats reports.
	 */
	void ResetPeaks();

	/**
	 * @brief Returns whether Update has been called, i.e. whether GetTime is meaningful.
	 */
	bool HasTime() const;

	/**
	 * @brief Returns the time of the last Update; -infinity before the first one.
	 */
	double GetTime() const;

	/**
	 * @brief Returns the time paint applied now is stamped with: the time of the last Update, or blue's sim time
	 * before the first one.
	 */
	double GetPaintTime() const;

	// ISimTimeRebaseNotify
	void OnSimClockRebase( Be::Time oldTime, Be::Time newTime ) override;

	/**
	 * @brief Returns the buffer behind the PainterData shader variable.
	 */
	ITr2GpuBuffer* GetBuffer() const;

	/**
	 * @brief Reads the buffer back from the GPU, for debugging: the words shaders read, once queued uploads are sent
	 * (it sends them first). Stalls until the GPU catches up. Main thread only.
	 * @return Whether the buffer exists and was read into `words`.
	 */
	bool DebugReadBuffer( std::vector<uint32_t>& words );

	// Tr2DeviceResource
	void ReleaseResources( TriStorage s ) override;

	// Interface for Tr2Painter

	void RegisterPainter( Tr2Painter* painter );
	void UnregisterPainter( Tr2Painter* painter );

	/**
	 * @brief Returns the brush's entry in the brush table, taking a free entry when it has none, and keeps the entry
	 * (and a reference to the brush) until paint painted with it can no longer glow. Shaders find the brush's alive
	 * curve through the entry, which alive texels hold as their brush id. Paint that leaves no glow needs no entry.
	 * @param brush The brush; not null.
	 * @param death Latest time paint painted with the brush now can glow until.
	 * @return The entry, or NO_SLOT when every entry holds a brush whose paint still glows.
	 */
	uint32_t AcquireBrush( Tr2PainterBrush* brush, double death );
	/**
	 * @brief Returns the brush a brush table entry holds; null for a free entry.
	 */
	const Tr2PainterBrush* GetBrush( uint32_t entry ) const;

	/**
	 * @brief Allocates a range of the table region for a painter's header and top-level table.
	 * @return The first word of the range in the buffer, or NO_SLOT when the region has no room.
	 */
	uint32_t AllocateTable( uint32_t words );
	/**
	 * @brief Frees a range AllocateTable returned.
	 */
	void FreeTable( uint32_t offset, uint32_t words );

	/**
	 * @brief Allocates a stain slot for a painter's brick, evicting the least recently painted stain brick when the
	 * slots are full. Returns NO_SLOT only when the capacity is 0.
	 */
	uint32_t AllocateStainSlot( Tr2Painter* painter, uint32_t brickKey );
	void FreeStainSlot( uint32_t slot );
	/**
	 * @brief Marks a stain slot as the most recently painted.
	 */
	void TouchStainSlot( uint32_t slot );

	/**
	 * @brief Allocates an alive slot for a painter's brick, evicting the live brick that dies soonest when the slots
	 * are full. Returns NO_SLOT only when the capacity is 0.
	 */
	uint32_t AllocateAliveSlot( Tr2Painter* painter, uint32_t brickKey );
	void FreeAliveSlot( uint32_t slot );
	/**
	 * @brief Raises the recorded death time of an alive slot to at least the given time. The recorded time is the
	 * latest death in the brick: it orders eviction, and the brick is retired once it has passed.
	 */
	void RaiseAliveSlotDeath( uint32_t slot, double death );
	/**
	 * @brief Returns the recorded death time of an alive slot; -infinity for a slot out of range.
	 */
	double GetAliveSlotDeath( uint32_t slot ) const;

	/**
	 * @brief Allocates a page with all entries 0. Returns NO_SLOT when the page pool is full.
	 */
	uint32_t AllocatePage();
	/**
	 * @brief Sets a page entry and records the page for upload.
	 */
	void SetPageEntry( uint32_t page, uint32_t localIndex, uint32_t entry );
	uint32_t GetPageEntry( uint32_t page, uint32_t localIndex ) const;
	void AddPageRef( uint32_t page );
	/**
	 * @brief Drops a reference and frees the page when none are left. Returns whether the page was freed.
	 */
	bool ReleasePageRef( uint32_t page );

	/**
	 * @brief Allocates a coarse block. Returns NO_SLOT when none is free.
	 */
	uint32_t AllocateCoarseBlock();
	void FreeCoarseBlock( uint32_t block );
	/**
	 * @brief Uploads a coarse block's corners (COARSE_BLOCK_WORDS RGBA8 words).
	 */
	void UploadCoarseBlock( uint32_t block, const uint32_t* corners );

	/**
	 * @brief Counts a brick that could not be painted because the page pool was full.
	 */
	void CountDroppedBrick();
	/**
	 * @brief Counts a segment a painter queued because no owner showed its paint.
	 */
	void CountDeferredSegment();

	/**
	 * @brief Uploads a stain brick (RGBA8) into its slot.
	 */
	void UploadStainBrick( uint32_t slot, const uint32_t* texels );
	/**
	 * @brief Uploads an alive brick's state (one word per texel) into its slot.
	 */
	void UploadAliveBrick( uint32_t slot, const uint32_t* states );
	/**
	 * @brief Queues words for the buffer; Update sends everything queued in one batched update at its end. Counts the
	 * time in this frame's stats.
	 * @param offset First word to write.
	 * @param count Number of words.
	 * @param data The words; copied, so they need not outlive the call.
	 * @return Whether the words were queued; false while the buffer doesn't exist or when they don't fit in it.
	 */
	bool Upload( uint32_t offset, uint32_t count, const void* data );

	/**
	 * @brief Counts a paint call (PaintSegment, ClearRegion, Clear) in the stats of the frame being painted.
	 * @param segments Segments the call painted.
	 */
	void CountPaint( uint64_t nanoseconds, uint32_t segments );
	/**
	 * @brief Counts per-frame alive work in this frame's stats: a painter checking its live bricks for death, or the
	 * pool refreshing the brush curves.
	 */
	void CountResolve( uint64_t nanoseconds, uint32_t bricks );

	/**
	 * @brief Returns whether the buffer exists, i.e. whether uploads go anywhere.
	 */
	bool HasResources() const;

private:
	bool OnPrepareResources() override;

	/**
	 * @brief Lays out the buffer's regions for the current capacities.
	 */
	void ComputeRegions();
	void UploadPoolHeader();
	/**
	 * @brief Drops the buffer and tells the painters, which upload again once it is recreated.
	 */
	void ReleaseBuffer();
	/**
	 * @brief Sends every queued upload to the buffer in one batched update. On failure the buffer's contents are
	 * unknown, so the painters stop sampling and everything is uploaded again on the next Update.
	 */
	void FlushUploads();
	/**
	 * @brief Drops the queued uploads, for when the buffer they were meant for goes away.
	 */
	void DiscardUploads();

	/**
	 * @brief Frees brush table entries whose paint can no longer glow, dropping the pool's reference to their brushes.
	 */
	void ReleaseExpiredBrushes( double now );
	/**
	 * @brief Samples the alive curve of every brush in the brush table and uploads the ones that changed or aren't on
	 * the GPU yet. Curves and intensities can change at any time; they matter only while paint glows.
	 */
	void RefreshBrushCurves();
	/**
	 * @brief Marks every brush table entry's curve for upload, for a new buffer.
	 */
	void MarkBrushCurvesDirty();

	struct SlotOwner
	{
		Tr2Painter* painter = nullptr;
		uint32_t brickKey = 0;
	};

	struct BrushEntry
	{
		// Held while paint painted with it can glow; null for a free entry
		Tr2PainterBrushPtr brush;
		// Latest time paint painted with the brush can glow until
		double death = 0.0;
		// The curve as last sampled: samples per tick, then CURVE_SAMPLES RGBA16F colours
		std::vector<uint32_t> curve;
		// The curve is queued for upload or on the GPU
		bool uploaded = false;
	};

	// Work done in one frame: paint calls since the last Update, then the Update's own work
	struct FrameCounters
	{
		uint64_t paintNanoseconds = 0;
		uint64_t updateNanoseconds = 0;
		uint64_t resolveNanoseconds = 0;
		uint64_t uploadNanoseconds = 0;
		uint64_t segments = 0;
		uint64_t bricksResolved = 0;
		uint64_t bricksUploaded = 0;
		uint64_t bytesUploaded = 0;
	};

	bool HasPaint() const;
	void ResetSlots();
	void UnlinkLru( uint32_t slot );
	void PushLruFront( uint32_t slot );
	void UploadDirtyPages();
	/**
	 * @brief Closes the frame's counters at the end of an Update.
	 */
	void EndFrame( uint64_t updateNanoseconds );

	std::vector<Tr2Painter*> m_painters;

	double m_now;
	bool m_hasTime = false;
	uint64_t m_lastFrame = 0;
	bool m_hasFrame = false;

	// Capacities
	uint32_t m_stainCapacity = Tr2PainterLayout::DEFAULT_STAIN_BRICKS;
	uint32_t m_aliveCapacity = Tr2PainterLayout::DEFAULT_ALIVE_BRICKS;
	uint32_t m_pageCapacity = Tr2PainterLayout::DEFAULT_PAGES;
	uint32_t m_tableCapacity = Tr2PainterLayout::DEFAULT_TABLE_WORDS;
	uint32_t m_coarseCapacity = Tr2PainterLayout::DEFAULT_COARSE_BLOCKS;

	// First word of each region, and the buffer's size, in words
	uint32_t m_pageBase = 0;
	uint32_t m_stainBase = 0;
	uint32_t m_aliveBase = 0;
	uint32_t m_tableBase = 0;
	uint32_t m_curveBase = 0;
	uint32_t m_coarseBase = 0;
	uint32_t m_bufferWords = 0;

	// Free coarse blocks
	std::vector<uint32_t> m_coarseFree;

	// Brush table: alive texels hold an entry as their brush id
	std::vector<BrushEntry> m_brushEntries;
	// Every entry was in use when a brush needed one; logged once until an entry is freed
	bool m_brushesFullLogged = false;

	// Stain slots, with a least-recently-painted list through the used ones
	std::vector<SlotOwner> m_stainOwners;
	std::vector<uint32_t> m_stainFree;
	std::vector<uint32_t> m_lruPrev;
	std::vector<uint32_t> m_lruNext;
	uint32_t m_lruHead = Tr2PainterLayout::NO_SLOT;
	uint32_t m_lruTail = Tr2PainterLayout::NO_SLOT;

	// Alive slots, with the latest death each one holds
	std::vector<SlotOwner> m_aliveOwners;
	std::vector<double> m_aliveDeath;
	std::vector<uint32_t> m_aliveFree;

	// Pages: CPU copy of the entries, reference counts and dirty tracking
	std::vector<uint32_t> m_pageEntries;
	std::vector<uint32_t> m_pageRefs;
	std::vector<uint32_t> m_pageFree;
	std::vector<uint8_t> m_pageDirty;
	std::vector<uint32_t> m_dirtyPages;

	// Free ranges of the table region: first word (relative to the region) -> words
	std::map<uint32_t, uint32_t> m_tableFree;
	uint32_t m_tableUsed = 0;

	Tr2BufferAL m_buffer;
	// What the PainterData variable points at; holds m_buffer while it exists
	Tr2RuntimeGpuBufferPtr m_gpuBuffer;
	bool m_resourcesLost = false;

	// Uploads queued since the last flush: the words back to back, and where each run of them goes. A region's
	// srcOffset and dstOffset are in bytes.
	std::vector<uint32_t> m_pendingWords;
	std::vector<Tr2BufferRegionAL> m_pendingRegions;
	// Whether the last flush failed, so a failing device logs once rather than every frame
	bool m_uploadFailed = false;

	FrameCounters m_frameCounters;
	FrameCounters m_lastFrameCounters;
	// Every frame's counters added up, so callers can average without looking every frame
	FrameCounters m_totalCounters;
	uint64_t m_totalFrames = 0;
	uint64_t m_peakPaintNanoseconds = 0;
	uint64_t m_peakUpdateNanoseconds = 0;

	uint64_t m_droppedBricks = 0;
	uint64_t m_deferredSegmentsTotal = 0;
	uint64_t m_evictedStainBricks = 0;
	uint64_t m_evictedAliveBricks = 0;
};

TYPEDEF_BLUECLASS( Tr2PainterPool );
