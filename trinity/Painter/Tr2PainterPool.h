// Copyright © 2026 CCP ehf.

#pragma once

#include "Tr2DeviceResource.h"
#include "Tr2RuntimeGpuBuffer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>

BLUE_DECLARE( Tr2Effect );
BLUE_DECLARE( Tr2VariableStore );
class EveChildPainter;
class Tr2Brush;
BLUE_CLASS_IMPL( Tr2PainterPool );

/**
 * @brief Layout of the PainterData buffer, which Painter.fxh (consumers) and Painter.fx (the Splat pass)
 * repeat as PAINTER_ constants. Bricks hold 8^3 texels and share faces with their neighbours. A painter finds them
 * through a tree: its top-level table, then `depth` levels of nodes of 4^3 entries (NODE_SIDE^3, 256 B). An entry is
 * the node a level below + 1, or in a page (a node of level 0) its brick's stain slot + 1; 0 for none.
 */
namespace Tr2PainterLayout
{
// Texels per brick axis
constexpr uint32_t BRICK_TEXELS = 8;
// Texel intervals per brick axis: neighbouring bricks share faces, so brick b covers texels BRICK_SPAN b to
// BRICK_SPAN b + BRICK_SPAN
constexpr uint32_t BRICK_SPAN = BRICK_TEXELS - 1;
constexpr uint32_t NO_SLOT = 0xffffffff;
// Most words the buffer may hold: the structured buffer element limit on D3D11
constexpr uint64_t MAX_BUFFER_WORDS = uint64_t( 1 ) << 27;

// The pool header
enum PoolHeaderWord : uint32_t
{
	HEADER_NODE_BASE,
	HEADER_STAIN_BASE,
	// Now on the stain clock: steps since the clock's origin, modulo STAIN_CLOCK_STEPS (float)
	HEADER_STAIN_CLOCK,
	// Steps a stain fades out over before it expires (float); 0 for no fade
	HEADER_STAIN_FADE_STEPS,
	HEADER_WORDS,
};
// A painter's header: origin in object units (3 floats), 1 / texel size (float), top-level table dimensions (3 uints),
// the tree's depth, then where its impacts start and how many there are. The top-level table follows it: node + 1 per
// entry, 0 for none.
constexpr uint32_t PAINTER_DEPTH = 7;
constexpr uint32_t PAINTER_IMPACT_START = 8;
constexpr uint32_t PAINTER_HEADER_WORDS = 10;
// A node covers 4 nodes of the level below along each axis, a page 4 bricks. Small nodes keep scattered marks cheap: a
// page of 4^3 bricks is 256 B, against 544 B a brick. The deepest tree, for EveChildPainter's most texels (2^20 along
// each axis) under its largest top-level table (2^15 entries), has 7 levels.
constexpr uint32_t NODE_SIDE_BITS = 2;
constexpr uint32_t NODE_SIDE = 1u << NODE_SIDE_BITS;
constexpr uint32_t NODE_ENTRIES = NODE_SIDE * NODE_SIDE * NODE_SIDE;
// So a node + 1 fits a top-level entry, with room to spare
constexpr uint32_t MAX_NODES = ( 1u << 20 ) - 1;
// A stain slot is a palette, then a palette index per texel, then a distance per texel to its stain's edge:
// - Words 0-7 are the palette: 16 entries of 16 bits, two to a word (the lower first). An entry is a type in bits 0-7
//   (0 = none), and in bits 8-15 the step of the stain clock it expires at, modulo STAIN_CLOCK_STEPS. Entry 0 is never
//   used, because index 0 means no stain.
// - Words 8-71 are the texels' indices, 4 bits each: word 8 + y + 8z holds the x-row of 8 texels, x in bits 4x to 4x + 3.
// - Words 72-135 are the texels' distances, 4 bits each and laid out as the indices. Only the Splat pass and the sampler
//   read them (Painter.fxh has the encoding): with them the stain's edge falls between texels, not on the grid.
constexpr uint32_t STAIN_INDEX_BITS = 4;
constexpr uint32_t STAIN_PALETTE_ENTRIES = 1u << STAIN_INDEX_BITS;
constexpr uint32_t STAIN_PALETTE_WORDS = STAIN_PALETTE_ENTRIES / 2;
// A mask of every palette entry, bit n for entry n
constexpr uint32_t STAIN_ALL_ENTRIES = ( 1u << STAIN_PALETTE_ENTRIES ) - 1;
// A word of indices per x-row of the brick, and a word of distances
constexpr uint32_t STAIN_INDEX_WORDS = BRICK_TEXELS * BRICK_TEXELS;
constexpr uint32_t STAIN_DISTANCE_WORDS = STAIN_INDEX_WORDS;
constexpr uint32_t STAIN_SLOT_WORDS = STAIN_PALETTE_WORDS + STAIN_INDEX_WORDS + STAIN_DISTANCE_WORDS;
static_assert( BRICK_TEXELS * STAIN_INDEX_BITS == 32, "An x-row of texel indices fills a word" );
constexpr uint32_t STAIN_CLOCK_STEPS = 256;
// The most steps a stain lasts: under half the clock, so the step a palette entry expired at can't come round as one
// still to come before its brick is painted again (which empties expired entries) or freed. A few steps are spare for
// rounding.
constexpr uint32_t MAX_STAIN_STEPS = 120;
// An impact in the frame's list, in its painter's object units: p0 (3 floats), radius, p1 (3 floats), falloff, type
// (0 = colour), age as a fraction of its time (float), colour as RGBA16F (two words)
constexpr uint32_t IMPACT_WORDS = 12;
// The Splat pass's input (the PainterInput buffer): jobs of JOB_WORDS, one per brick, then each job's list of
// segments (a count, then a word per segment), then the segments, SEGMENT_WORDS each: p0 (3 floats), radius, p1 (3
// floats)
constexpr uint32_t JOB_WORDS = 7;
constexpr uint32_t SEGMENT_WORDS = 7;
// A word of a segment list is where the segment starts in the input, with the palette entry it leaves in the texels it
// reaches in the top STAIN_INDEX_BITS bits. So the input must stay under 2^LIST_ENTRY_SHIFT words.
constexpr uint32_t LIST_ENTRY_SHIFT = 32 - STAIN_INDEX_BITS;
constexpr uint32_t LIST_OFFSET_MASK = ( 1u << LIST_ENTRY_SHIFT ) - 1;
// Most thread groups a dispatch has along an axis
constexpr uint32_t MAX_DISPATCH_GROUPS = 65535;

constexpr uint32_t DEFAULT_STAIN_BRICKS = 16384;
// 4 MB of nodes
constexpr uint32_t DEFAULT_NODES = 16384;
constexpr uint32_t DEFAULT_TABLE_WORDS = 1u << 20;
constexpr uint32_t DEFAULT_IMPACTS = 4096;
constexpr float DEFAULT_MAX_STAIN_TIME = 600.0f;
constexpr float DEFAULT_STAIN_FADE_TIME = 30.0f;
constexpr float DEFAULT_TEXEL_PIXELS = 1.0f;

inline uint32_t FloatBits( float v )
{
	uint32_t bits;
	memcpy( &bits, &v, sizeof( bits ) );
	return bits;
}

/**
 * @brief The whole indices from ceil( lo - tolerance ) to floor( hi + tolerance ), clamped to [0, last]: the points of
 * a grid of whole positions within [lo, hi], with points the tolerance outside it counting as in.
 * @return False when there are none.
 */
inline bool IndexRange( float lo, float hi, float tolerance, uint32_t last, uint32_t range[2] )
{
	float first = std::max( std::ceil( lo - tolerance ), 0.0f );
	float final = std::min( std::floor( hi + tolerance ), float( last ) );
	if( !( first <= final ) )
	{
		return false;
	}
	range[0] = uint32_t( first );
	range[1] = uint32_t( final );
	return true;
}
}

/**
 * @brief The process-wide store behind every EveChildPainter. One structured buffer, the PainterData shader variable,
 * holds the nodes of the painters' trees, the stain brick slots, every painter's header and top-level table, and the
 * frame's impacts.
 *
 * PaintSegment takes segments in world space and gives them to every painter they reach. Painters keep what was painted
 * on the CPU: the strokes (each segment's stain, until it expires) and the impacts
 * (until they end). Every frame the pool uploads the impacts of the painters that are shown, which shaders draw
 * exactly, and paints shown painters' new strokes into the bricks: the CPU gives each brick a slot, and a compute pass
 * (Painter.fx, Splat) writes the texels. So the bricks are a cache of the strokes. A hidden painter's strokes wait
 * until it is shown, and when no slot is free the pool takes the bricks of the painter hidden longest, which paints its
 * strokes again once shown. Only when no hidden painter holds bricks is a brick evicted, the one whose stain expires
 * soonest.
 *
 * Stain is stored on a clock of 256 steps of maxStainTime / MAX_STAIN_STEPS each. A brick's slot holds a palette of up
 * to 15 stains, each a type and the step it expires at, which the CPU keeps and uploads; and a 4-bit index into it per
 * texel, which the Splat pass writes. A brick's slot is freed once all its stain has expired.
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
	 * @brief Returns the process-wide pool if a painter has created it, otherwise null.
	 */
	static Tr2PainterPool* GetIfCreated();
	/**
	 * @brief Converts blue sim time to the seconds the pool's clock runs in.
	 */
	static double SimTimeToSeconds( Be::Time simTime );

	/**
	 * @brief Runs the frame's work, once per frame number however many scenes call it: forgets expired paint, paints
	 * shown painters' strokes, uploads what changed, and runs the Splat pass. Until Painter.fx has loaded, painted
	 * strokes stay queued for Splat.
	 * @param now Current time in seconds; new paint is stamped with it.
	 */
	void UpdateForFrame( uint64_t frameNumber, double now, Tr2RenderContext& renderContext );
	/**
	 * @brief UpdateForFrame without a scene, for tests and tools.
	 */
	void Update( double now );

	/**
	 * @brief Paints one segment, in world space, on every painter it reaches, stamped with the current time minus its
	 * age. Each painter keeps the segment's impact and its stain's stroke in its owner's object space, as of the owner's
	 * last update (world space for a painter without an owner); the strokes go into the bricks at the next update.
	 * Painters whose bounds aren't valid are skipped.
	 * @param p1 End of the segment; equal to p0 for a single impact.
	 * @param age Seconds since the segment was painted; negative counts as 0.
	 * @param painted Set to how many painters kept an impact or a stroke.
	 */
	BlueStdResult PaintSegment( const Vector3& p0, const Vector3& p1, Tr2Brush* brush, double age, uint32_t& painted );

	/**
	 * @brief Sets the capacities of the stain brick slots, the nodes, the table region (in words, shared by every
	 * painter's header and top-level table) and the frame's impacts. Fails while any painter holds a table.
	 */
	BlueStdResult SetCapacities( uint32_t stainBricks, uint32_t nodes, uint32_t tableWords, uint32_t impacts );
	/**
	 * @brief Sets the longest a stain lasts, which sets the stain clock's step (maxStainTime / MAX_STAIN_STEPS), and how
	 * long stains take to fade out before they expire. maxStainTime can only change while no painter holds bricks.
	 */
	BlueStdResult SetStainTimes( float maxStainTime, float fadeTime );
	float GetMaxStainTime() const;
	float GetStainFadeTime() const;
	/**
	 * @brief Sets how many pixels a stain texel may span where a painter's owner is nearest the camera: each painter
	 * takes the coarsest level whose texel spans no more. Larger values take fewer bricks, smaller ones show sharper
	 * stain. Must be above 0 and finite.
	 */
	BlueStdResult SetTexelPixels( float texelPixels );
	float GetTexelPixels() const;

	/**
	 * @brief Returns used and capacity counts, eviction and drop counts, and running totals of segments, jobs (bricks
	 * the Splat pass painted), bytes uploaded, palette merges and evictions, frames and CPU time in microseconds. Most
	 * are also blue statistics under Trinity/Painter/, per frame.
	 */
	std::map<std::string, uint64_t> GetStats() const;

	/**
	 * @brief Returns the time paint applied now is stamped with: the time of the last update, or blue's sim time before
	 * the first one.
	 */
	double GetPaintTime() const;

	// ISimTimeRebaseNotify
	void OnSimClockRebase( Be::Time oldTime, Be::Time newTime ) override;

	// Tr2DeviceResource
	void ReleaseResources( TriStorage s ) override;

private:
	friend class EveChildPainter;

	// A stain brick slot: the brick holding it, by page and its entry there (page NO_SLOT while free or not yet placed),
	// when the latest stain painted into it expires, and its palette
	struct Slot
	{
		uint32_t page = Tr2PainterLayout::NO_SLOT;
		uint32_t local = 0;
		double expiry = 0.0;
		// Each palette entry as the GPU reads it (0 for none; entry 0 is never used), and when it expires exactly
		uint16_t entries[Tr2PainterLayout::STAIN_PALETTE_ENTRIES] = {};
		double entryExpiry[Tr2PainterLayout::STAIN_PALETTE_ENTRIES] = {};
		// Entries assigned since the slot was taken, a bit each: texels may point at those
		uint32_t assigned = 0;
		// Entries whose texels Splat empties before this frame's segments. All of them once the slot is taken, as its
		// texels hold whatever the last brick left.
		uint32_t clear = 0;
		// The palette changed since it was uploaded
		bool dirty = false;
	};

	// A node of a painter's tree
	struct Node
	{
		// The painter it belongs to; null while free
		EveChildPainter* painter = nullptr;
		// The node above (NO_SLOT for the painter's top-level table), and its entry there
		uint32_t parent = Tr2PainterLayout::NO_SLOT;
		uint32_t index = 0;
		// 0 for a page
		uint32_t level = 0;
		// The first brick it covers along each axis
		uint32_t brick[3] = { 0, 0, 0 };
		// Entries that aren't 0
		uint32_t used = 0;
		// Counts the times the node was freed, so a segment's bricks recorded before then are skipped
		uint32_t generation = 0;
	};

	// A brick a segment of this frame reaches
	struct Hit
	{
		uint32_t page;
		uint32_t local;
		uint32_t generation;
		uint32_t segment;
		// The palette entry the segment leaves in the brick's texels
		uint32_t entry;
		// Entries this segment reassigned, as a mask (every entry when it is the first since the slot was taken):
		// earlier segments for the brick that point at them are stale
		uint32_t stales;
	};

	// For EveChildPainter

	void RegisterPainter( EveChildPainter* painter );
	void UnregisterPainter( EveChildPainter* painter );

	/**
	 * @brief Allocates a range of the table region; NO_SLOT when it has no room.
	 */
	uint32_t AllocateTable( uint32_t words );
	void FreeTable( uint32_t offset, uint32_t words );

	bool HasFreeNodes( uint32_t count ) const;
	/**
	 * @brief Takes a free node and puts it in an entry of the node above, or of the painter's top-level table when
	 * parent is NO_SLOT (the painter puts it there). Check HasFreeNodes first.
	 * @param brick A brick the node covers.
	 */
	uint32_t AllocateNode( EveChildPainter* painter, uint32_t parent, uint32_t index, uint32_t level, const uint32_t brick[3] );
	/**
	 * @brief Frees a node, the nodes below it and their bricks' slots, without telling the node above (the painter, the
	 * caller, takes it out of its top-level table).
	 */
	void FreeTree( uint32_t node );
	/**
	 * @brief An entry of a node: the node below, or in a page the brick's slot; NO_SLOT for none.
	 */
	uint32_t GetEntry( uint32_t node, uint32_t index ) const;
	uint32_t CountBricks( const EveChildPainter* painter ) const;

	/**
	 * @brief Queues a stroke for this frame's Splat, in its painter's object units.
	 * @return Its index, for PaintBrick.
	 */
	uint32_t AddSegment( const Vector3& p0, const Vector3& p1, float radius );
	/**
	 * @brief Takes a free slot for a brick that has none, placed with PlaceSlot or given back with ReturnSlot. When none
	 * is free, takes the bricks of the painter hidden longest, or else evicts the brick whose stain expires soonest:
	 * either may free any node, so a painter takes the slot before finding the brick's page.
	 */
	uint32_t TakeSlot( double expiry );
	void PlaceSlot( uint32_t slot, uint32_t page, uint32_t local );
	/**
	 * @brief Gives back a slot from TakeSlot, counting its brick as dropped: no node was free for its page.
	 */
	void ReturnSlot( uint32_t slot );
	/**
	 * @brief Queues the segment for a brick that has a slot, with the entry of the slot's palette its stain takes. The
	 * slot lasts until the segment's stain expires, if later.
	 * @param type The stain's type, 1 to 255.
	 */
	void PaintBrick( uint32_t page, uint32_t local, uint32_t type, double expiry, uint32_t segment );

	/**
	 * @brief Queues words for the buffer, sent together once a frame.
	 * @return False while the buffer doesn't exist.
	 */
	bool Upload( uint32_t offset, uint32_t count, const void* data );
	/**
	 * @brief Adds the time since a CcpGetTimestamp to the paint time GetStats reports, and to its blue statistic.
	 */
	void CountPaintTime( uint64_t startTimestamp );

	// Implementation

	void RunFrame( double now, Tr2RenderContext& renderContext );
	/**
	 * @brief Counts the update's time, and sets the blue statistics of what the pool holds.
	 */
	void EndFrame( uint64_t updateNanoseconds );
	void CountUpload( uint64_t bytes );
	void CountStrokes( uint64_t& strokes, uint64_t& strokesWaiting ) const;
	uint64_t GetBufferBytes() const;
	/**
	 * @brief Lays out the buffer for the capacities, and frees every node, slot and table range.
	 */
	void ResetAll();

	/**
	 * @brief A time on the stain clock, in steps since its origin.
	 */
	double ToStainSteps( double time ) const;
	/**
	 * @brief Sets an entry of a node to a node below or a slot, or to none with NO_SLOT.
	 */
	void SetEntry( uint32_t node, uint32_t index, uint32_t value );
	/**
	 * @brief Clears an entry of a node. A node left with none is freed and cleared from the node above, up to the
	 * painter's top-level table (EveChildPainter::OnTopFreed).
	 */
	void ClearEntry( uint32_t node, uint32_t index );
	void FreeNode( uint32_t node );
	/**
	 * @brief Picks the entry of a slot's palette a stain takes, changing the palette as needed.
	 * @param stales Set to the entries whose earlier segments the change makes stale (see Hit).
	 */
	uint32_t AssignPaletteEntry( uint32_t slotIndex, uint32_t type, double expiry, uint32_t& stales );
	void SetSlotExpiry( uint32_t slot, double expiry );
	/**
	 * @brief Frees a slot, leaving its brick's page entry to the caller.
	 */
	void ReleaseSlot( uint32_t slot );
	/**
	 * @brief Frees a slot and clears its brick's page entry, freeing the nodes that leaves empty.
	 */
	void DropSlot( uint32_t slot );
	/**
	 * @brief Takes all the bricks of the painter that has been hidden longest, if a hidden painter holds any.
	 */
	bool DropHiddenPainter();
	void RetireExpiredStain( double now );
	/**
	 * @brief Paints shown painters' strokes that aren't in the bricks yet, up to a budget a frame.
	 */
	void PaintStrokes();
	/**
	 * @brief Uploads the impacts of every shown painter, and where each painter's start.
	 */
	void UploadImpacts( double now );

	bool OnPrepareResources() override;
	void DropBuffers();
	void FlushUploads( Tr2RenderContext& renderContext );
	/**
	 * @brief Runs the Splat pass on the frame's segments: one thread group per brick they reach.
	 */
	void Splat( Tr2RenderContext& renderContext );

	std::vector<EveChildPainter*> m_painters;

	double m_now = -std::numeric_limits<double>::infinity();
	bool m_hasTime = false;
	uint64_t m_lastFrame = 0;
	bool m_hasFrame = false;

	uint32_t m_stainCapacity = Tr2PainterLayout::DEFAULT_STAIN_BRICKS;
	uint32_t m_nodeCapacity = Tr2PainterLayout::DEFAULT_NODES;
	uint32_t m_tableCapacity = Tr2PainterLayout::DEFAULT_TABLE_WORDS;
	uint32_t m_impactCapacity = Tr2PainterLayout::DEFAULT_IMPACTS;
	uint32_t m_nodeBase = 0;
	uint32_t m_stainBase = 0;
	uint32_t m_tableBase = 0;
	uint32_t m_impactBase = 0;
	uint32_t m_bufferWords = 0;

	float m_maxStainTime = Tr2PainterLayout::DEFAULT_MAX_STAIN_TIME;
	float m_stainFadeTime = Tr2PainterLayout::DEFAULT_STAIN_FADE_TIME;
	// Seconds per step of the stain clock, and the time it counts from (which moves with sim clock rebases)
	double m_stainStep = Tr2PainterLayout::DEFAULT_MAX_STAIN_TIME / Tr2PainterLayout::MAX_STAIN_STEPS;
	double m_stainClockOrigin = 0.0;
	float m_texelPixels = Tr2PainterLayout::DEFAULT_TEXEL_PIXELS;

	std::vector<Slot> m_slots;
	// Used slots by expiry, the soonest first
	std::set<std::pair<double, uint32_t>> m_slotOrder;
	std::vector<uint32_t> m_freeSlots;
	// Slots whose palette became dirty since the last upload. A slot listed here may be clean again (freed since, or
	// listed twice), so its dirty flag decides.
	std::vector<uint32_t> m_dirtyPalettes;

	std::vector<Node> m_nodes;
	// The nodes' entries, as the GPU has them once the dirty nodes are uploaded
	std::vector<uint32_t> m_nodeEntries;
	std::vector<uint32_t> m_freeNodes;
	std::set<uint32_t> m_dirtyNodes;

	// Free ranges of the table region: first word -> words
	std::map<uint32_t, uint32_t> m_freeTable;
	uint32_t m_tableUsed = 0;
	// A table didn't fit; logged once until a range is freed
	bool m_tableFullLogged = false;

	// This frame's segments (SEGMENT_WORDS each) and the bricks they reach
	std::vector<uint32_t> m_segments;
	std::vector<Hit> m_hits;

	Tr2BufferAL m_buffer;
	// PainterData: holds m_buffer while it exists
	Tr2RuntimeGpuBufferPtr m_gpuBuffer;
	// PainterInput: the Splat pass's input, grown as needed
	Tr2BufferAL m_input;
	Tr2RuntimeGpuBufferPtr m_gpuInput;
	// The buffer is new: upload every table
	bool m_uploadAll = false;
	// The bricks in the buffer are lost, as the device dropped it, or a Splat that the palettes were changed for
	// failed: the painters paint their strokes into bricks again
	bool m_bufferLost = false;
	// A frame's Splat input was too large; logged once
	bool m_inputTooLargeLogged = false;
	Tr2EffectPtr m_effect;
	Tr2VariableStorePtr m_variables;

	// Uploads queued since the last flush: the words back to back, and where each run goes (byte offsets)
	std::vector<uint32_t> m_pendingWords;
	std::vector<Tr2BufferRegionAL> m_pendingRegions;

	uint64_t m_evicted = 0;
	uint64_t m_droppedHiddenPainters = 0;
	uint64_t m_droppedBricks = 0;
	uint64_t m_paletteMerges = 0;
	uint64_t m_paletteEvictions = 0;
	uint32_t m_impactsDrawn = 0;
	uint64_t m_segmentsTotal = 0;
	uint64_t m_jobsTotal = 0;
	uint64_t m_bytesUploaded = 0;
	uint64_t m_framesTotal = 0;
	uint64_t m_paintNanoseconds = 0;
	uint64_t m_updateNanoseconds = 0;
};

TYPEDEF_BLUECLASS( Tr2PainterPool );
