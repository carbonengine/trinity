// Copyright © 2026 CCP ehf.

#pragma once

#include "Tr2DeviceResource.h"
#include "Tr2PainterBrush.h"
#include "Tr2PainterLayout.h"
#include "Tr2PainterSlotPool.h"
#include "Tr2RuntimeGpuBuffer.h"

class Tr2Painter;
BLUE_CLASS_IMPL( Tr2PainterPool );

/**
 * @brief The process-wide store behind every Tr2Painter: one structured buffer holding every painter's tables, the
 * page pool, the stain and alive brick slots, the brush table's alive curves and the coarse stain blocks (laid out as
 * Tr2PainterLayout says), and the per-frame work: retiring alive bricks that died, refreshing the curves of brushes that
 * still glow, and uploading what changed. The buffer is the PainterData shader variable in the global variable store;
 * shaders find a painter's part of it through the index the painter's owner puts in its per-object data (see
 * Tr2Painter::GetBufferIndex). Get it with trinity.GetPainterPool().
 *
 * Painters, and their tables and coarse stain, are the only users of its storage interface.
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

	/**
	 * @brief Returns whether the buffer exists, i.e. whether uploads go anywhere.
	 */
	bool HasResources() const;

	/**
	 * @brief Counts a paint call's CPU time, and the segments it painted, in the stats of the frame being painted when
	 * it goes out of scope. Paint calls are PaintSegment, ClearRegion and Clear, and the pool painting queued segments.
	 */
	class PaintCallScope
	{
	public:
		explicit PaintCallScope( uint32_t segments = 0 );
		~PaintCallScope();

		void AddSegments( uint32_t segments );

	private:
		uint64_t m_start;
		uint32_t m_segments;
	};

private:
	friend class Tr2Painter;
	friend class Tr2PainterTable;
	friend class Tr2PainterCoarseStain;

	// Work counted per frame: paint calls since the last Update, then the Update's own work. Each is also a blue
	// statistic under Trinity/Painter/.
	enum Counter : uint32_t
	{
		COUNTER_PAINT_TIME,
		COUNTER_UPDATE_TIME,
		COUNTER_RESOLVE_TIME,
		COUNTER_UPLOAD_TIME,
		COUNTER_SEGMENTS,
		COUNTER_BRICKS_RESOLVED,
		COUNTER_BRICKS_UPLOADED,
		COUNTER_BYTES_UPLOADED,
		COUNTER_COUNT,
	};
	using Counters = std::array<uint64_t, COUNTER_COUNT>;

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

	// Storage interface for painters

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
	 * @brief Allocates a slot of a layer for a painter's brick. When the layer's slots are full it evicts one, the least
	 * recently painted stain brick or the alive brick that dies soonest, whose painter drops it (OnSlotReleased).
	 * @return The slot; NO_SLOT only when the layer's capacity is 0.
	 */
	uint32_t AllocateSlot( Tr2PainterLayout::Layer layer, Tr2Painter* painter, uint32_t brickKey );
	void FreeSlot( Tr2PainterLayout::Layer layer, uint32_t slot );
	/**
	 * @brief Records that a slot's brick was painted, for its eviction order: stain bricks go least recently painted
	 * first; alive bricks soonest to die first, and are retired once their latest death has passed.
	 * @param death The latest time the brick's paint lives until (alive).
	 */
	void OnSlotPainted( Tr2PainterLayout::Layer layer, uint32_t slot, double death );
	/**
	 * @brief Uploads a layer's brick (one word per texel) into its slot.
	 */
	void UploadBrick( Tr2PainterLayout::Layer layer, uint32_t slot, const uint32_t* texels );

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
	 * @brief Queues words for the buffer; Update sends everything queued in one batched update at its end. Counts the
	 * time in this frame's stats.
	 * @param offset First word to write.
	 * @param count Number of words.
	 * @param data The words; copied, so they need not outlive the call.
	 * @return Whether the words were queued; false while the buffer doesn't exist or when they don't fit in it.
	 */
	bool Upload( uint32_t offset, uint32_t count, const void* data );

	/**
	 * @brief Counts a brick that could not be painted because the page pool was full.
	 */
	void CountDroppedBrick();
	/**
	 * @brief Counts a segment a painter queued because it couldn't paint it yet.
	 */
	void CountDeferredSegment();

	// Implementation

	bool OnPrepareResources() override;

	/**
	 * @brief Lays out the buffer's regions for the current capacities.
	 */
	void ComputeRegions();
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
	 * @brief Frees the alive slots whose latest death has passed, and has their painters drop them.
	 */
	void RetireDeadAlive( double now );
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

	bool HasPaint() const;
	void ResetSlots();
	void MarkPageDirty( uint32_t page );
	void UploadDirtyPages();

	/**
	 * @brief Adds to one of this frame's counters, and to its blue statistic. Times are in nanoseconds.
	 */
	void Count( Counter counter, uint64_t value );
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
	uint32_t m_layerCapacity[Tr2PainterLayout::LAYER_COUNT] = { Tr2PainterLayout::DEFAULT_STAIN_BRICKS, Tr2PainterLayout::DEFAULT_ALIVE_BRICKS };
	uint32_t m_pageCapacity = Tr2PainterLayout::DEFAULT_PAGES;
	uint32_t m_tableCapacity = Tr2PainterLayout::DEFAULT_TABLE_WORDS;
	uint32_t m_coarseCapacity = Tr2PainterLayout::DEFAULT_COARSE_BLOCKS;

	// The pool header: the first word of each region (Tr2PainterLayout::PoolHeaderWord)
	uint32_t m_regionBase[Tr2PainterLayout::POOL_HEADER_WORDS] = {};
	// The buffer's size, in words
	uint32_t m_bufferWords = 0;

	// Brick slots per layer
	Tr2PainterSlotPool m_slots[Tr2PainterLayout::LAYER_COUNT] = {
		Tr2PainterSlotPool( Tr2PainterSlotPool::Eviction::LEAST_RECENTLY_PAINTED ),
		Tr2PainterSlotPool( Tr2PainterSlotPool::Eviction::SOONEST_DEATH ),
	};
	uint64_t m_evictedBricks[Tr2PainterLayout::LAYER_COUNT] = {};

	// Free coarse blocks
	std::vector<uint32_t> m_coarseFree;

	// Brush table: alive texels hold an entry as their brush id
	std::vector<BrushEntry> m_brushEntries;
	// Every entry was in use when a brush needed one; logged once until an entry is freed
	bool m_brushesFullLogged = false;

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

	Counters m_frameCounters{};
	Counters m_lastFrameCounters{};
	// Every frame's counters added up, so callers can average without looking every frame
	Counters m_totalCounters{};
	uint64_t m_totalFrames = 0;
	uint64_t m_peakPaintNanoseconds = 0;
	uint64_t m_peakUpdateNanoseconds = 0;

	uint64_t m_droppedBricks = 0;
	uint64_t m_deferredSegmentsTotal = 0;
};

TYPEDEF_BLUECLASS( Tr2PainterPool );
