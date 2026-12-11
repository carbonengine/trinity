// Copyright © 2026 CCP ehf.

#pragma once

#include "Tr2DeviceResource.h"
#include "Tr2RuntimeGpuBuffer.h"
#include "include/TriMath.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <set>

BLUE_DECLARE( Tr2Effect );
BLUE_DECLARE( Tr2VariableStore );
class Tr2Painter;
BLUE_CLASS_IMPL( Tr2PainterPool );

/**
 * @brief Layout of the painter's buffers, which Painter.fxh (consumers) and Painter.fx (the Splat pass) repeat: the
 * records as structs of the same fields, which loaders read in order, and the rest as PAINTER_ constants.
 *
 * PainterData holds the pool's header (PoolHeader), then the units, the table region and the frame's impacts
 * (DrawnImpact). A unit of UNIT_WORDS is a node or a brick's stain slot (StainSlot), from one allocator. The table region
 * holds a table per painter: its header (PainterHeader), then its top-level table. Bricks hold 8^3 texels and share
 * faces with their neighbours. A painter finds them through a tree: its top-level table, then `depth` levels of nodes of
 * 4^3 entries (NODE_SIDE^3). An entry is the node's unit a level below + 1, or in a page (a node of level 0) its brick's
 * slot's unit + 1; 0 for none.
 *
 * The Splat pass's input is three buffers: SplatJobs, a job per brick (SplatJob); SplatLists, each job's segment list;
 * and SplatSegments (SplatSegment).
 */
namespace Tr2PainterLayout
{
// Words a struct of the layout takes
template<typename T>
constexpr uint32_t WordsOf()
{
	return uint32_t( sizeof( T ) / sizeof( uint32_t ) );
}

// --------------------------------------------------------------------------------------
// Limits

// No node, slot or table
constexpr uint32_t NO_SLOT = 0xffffffff;
// Most words the buffer may hold: the structured buffer element limit on D3D11
constexpr uint64_t MAX_BUFFER_WORDS = uint64_t( 1 ) << 27;
// Most thread groups a dispatch has along an axis
constexpr uint32_t MAX_DISPATCH_GROUPS = 65535;

// --------------------------------------------------------------------------------------
// Bricks and nodes

// Texels per brick axis
constexpr uint32_t BRICK_TEXELS = 8;
// Texel intervals per brick axis: neighbouring bricks share faces, so brick b covers texels BRICK_SPAN b to
// BRICK_SPAN b + BRICK_SPAN
constexpr uint32_t BRICK_SPAN = BRICK_TEXELS - 1;
// A node covers 4 nodes of the level below along each axis, a page 4 bricks. Small nodes keep scattered marks cheap: a
// page of 4^3 bricks takes a unit, as a brick does. The deepest tree, for Tr2Painter's most texels (2^20 along each
// axis) under its largest top-level table (2^9 entries), has 8 levels.
constexpr uint32_t NODE_SIDE_BITS = 2;
constexpr uint32_t NODE_SIDE = 1u << NODE_SIDE_BITS;
constexpr uint32_t NODE_ENTRIES = NODE_SIDE * NODE_SIDE * NODE_SIDE;

// --------------------------------------------------------------------------------------
// Stain

// Stain expires on a clock of STAIN_CLOCK_STEPS steps, which wraps. A step is maxStainTime / MAX_STAIN_STEPS.
constexpr uint32_t STAIN_CLOCK_STEPS = 256;
// The most steps a stain lasts: under half the clock, so the step a palette entry expired at can't come round as one
// still to come before its brick is painted again (which empties expired entries) or freed. A few steps are spare for
// rounding.
constexpr uint32_t MAX_STAIN_STEPS = 120;

// Strokes keep the step they expire at on a longer clock of STROKE_CLOCK_STEPS, which also wraps: its step modulo
// STAIN_CLOCK_STEPS is the stain clock's
constexpr uint32_t STROKE_CLOCK_STEPS = 1u << 24;

// A texel takes 4 bits of its x-row's word: an index into its slot's palette (0 for no stain) in the lower 2, and a
// distance to its stain's edge in the upper 2
constexpr uint32_t STAIN_INDEX_BITS = 2;
constexpr uint32_t STAIN_TEXEL_BITS = 4;
constexpr uint32_t STAIN_PALETTE_ENTRIES = 1u << STAIN_INDEX_BITS;
// Two entries to a word
constexpr uint32_t STAIN_PALETTE_WORDS = STAIN_PALETTE_ENTRIES / 2;
// A mask of every palette entry, bit n for entry n
constexpr uint32_t STAIN_ALL_ENTRIES = ( 1u << STAIN_PALETTE_ENTRIES ) - 1;
static_assert( BRICK_TEXELS * STAIN_TEXEL_BITS == 32, "An x-row of texels fills a word" );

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

// --------------------------------------------------------------------------------------
// Records
//
// Uploaded as they are, so every field is 32 bits (uint32_t or float). To add a field, put it anywhere in the struct:
// the fields after it move along, and the word counts and offsets follow. Then put it in the same place in the
// struct's copy in Painter.fxh or Painter.fx and in that copy's loader, and raise the word count the static_asserts
// below check.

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

// A painter's header, at the start of its table. The top-level table follows it: node + 1 per entry, 0 for none.
struct PainterHeader
{
	// The grid's origin, in object units
	Vector3 origin;
	// 1 / texel size: texels per object unit
	float texelsPerUnit;
	// The top-level table's dimensions
	uint32_t topDimensions[3];
	// Levels of nodes below the top-level table, the pages included
	uint32_t depth;
	// Where the painter's impacts start in the buffer, and how many there are; their cell grid follows them
	uint32_t impactStart;
	uint32_t impactCount;
};
constexpr uint32_t PAINTER_HEADER_WORDS = WordsOf<PainterHeader>();
// The fields Tr2Painter uploads on their own, as words from the header's start
constexpr uint32_t PAINTER_IMPACT_START = uint32_t( offsetof( PainterHeader, impactStart ) / sizeof( uint32_t ) );
constexpr uint32_t PAINTER_IMPACT_COUNT = uint32_t( offsetof( PainterHeader, impactCount ) / sizeof( uint32_t ) );

// What a mesh's shaders find at the index in their PerObjectPS.PainterIndex, in the table region: from the mesh's
// space to the painter's grid, and where the painter's header is. The owner's own mesh has the identity; a paintable
// child mesh its transform to the owner when it became paintable, so the paint moves with it.
struct PainterMeshEntry
{
	// The rows of a row-vector transform, translation last: grid = x row0 + y row1 + z row2 + row3
	float toGrid[4][3];
	// Where the painter's header starts; 0 while there is nothing to sample
	uint32_t header;
};
constexpr uint32_t MESH_ENTRY_WORDS = WordsOf<PainterMeshEntry>();

// An impact as the shaders draw it, one of the frame's list, in its painter's object units
struct DrawnImpact
{
	Vector3 p0;
	float radius;
	Vector3 p1;
	// The weight at a distance d is (1 - d / radius)^falloff
	float falloff;
	// Its brush's brushType: 0 for a colour
	uint32_t brushType;
	// As a fraction of its time
	float age;
	// RGBA16F, for a colour
	uint32_t colour[2];
};
constexpr uint32_t IMPACT_WORDS = WordsOf<DrawnImpact>();

// A painter's impacts are followed by a grid of IMPACT_CELLS_SIDE^3 cells over its bounds, so a pixel tests only the
// impacts listed for its cell, and the grid by its index list: an impact's number among the painter's per word, each
// cell's list in the order the impacts are drawn. Cells go x fastest, then y, then z, and a position outside the
// bounds takes the nearest cell.
constexpr uint32_t IMPACT_CELLS_SIDE = 8;
constexpr uint32_t IMPACT_CELLS = IMPACT_CELLS_SIDE * IMPACT_CELLS_SIDE * IMPACT_CELLS_SIDE;
struct ImpactGrid
{
	// Cells per object unit along each axis
	float cellsPerUnit[3];
	// Where each cell's list starts in the index list, then the list's length
	uint32_t listStarts[IMPACT_CELLS + 1];
};
constexpr uint32_t IMPACT_GRID_WORDS = WordsOf<ImpactGrid>();

// A brick for the Splat pass to paint
struct SplatJob
{
	// The object-space position of the brick's first texel, and the texel size
	Vector3 origin;
	float texelSize;
	// Where its stain slot's unit starts in PainterData; NO_SLOT for padding
	uint32_t stainStart;
	// Palette entries whose texels are emptied first, bit n for entry n: all of them when the slot was just taken and
	// holds an old brick's texels
	uint32_t clearEntries;
	// Where its segment list starts in SplatLists
	uint32_t listStart;
};
constexpr uint32_t JOB_WORDS = WordsOf<SplatJob>();

// A segment for the Splat pass, in its painter's object units
struct SplatSegment
{
	Vector3 p0;
	float radius;
	Vector3 p1;
};
constexpr uint32_t SEGMENT_WORDS = WordsOf<SplatSegment>();
// A segment list is a count, then an entry per segment: its index in SplatSegments, with the palette entry it leaves in
// the texels it reaches in the top STAIN_INDEX_BITS bits. So a frame holds fewer than 2^LIST_ENTRY_SHIFT segments.
constexpr uint32_t LIST_ENTRY_SHIFT = 32 - STAIN_INDEX_BITS;
constexpr uint32_t LIST_SEGMENT_MASK = ( 1u << LIST_ENTRY_SHIFT ) - 1;

// --------------------------------------------------------------------------------------
// What the shaders repeat
//
// Painter.fxh and Painter.fx repeat the records' sizes and the stain slot's offsets as numbers: these catch a change
// made on this side only. test_painter.py's HEADER_WORDS and MESH_ENTRY_WORDS are these too.
static_assert( POOL_HEADER_WORDS == 3, "PoolHeader must be 3 words, like PainterPoolHeader in Painter.fxh" );
static_assert( PAINTER_HEADER_WORDS == 10, "PainterHeader must be 10 words, like PainterHeader and PAINTER_HEADER_WORDS in Painter.fxh" );
static_assert( MESH_ENTRY_WORDS == 13, "PainterMeshEntry must be 13 words, like PainterMeshEntry in Painter.fxh" );
static_assert( IMPACT_WORDS == 12, "DrawnImpact must be 12 words, like PainterImpact and PAINTER_IMPACT_WORDS in Painter.fxh" );
static_assert( IMPACT_CELLS_SIDE == 8 && offsetof( ImpactGrid, listStarts ) == 3 * sizeof( uint32_t ) && IMPACT_GRID_WORDS == 516, "ImpactGrid must match PAINTER_IMPACT_CELLS_SIDE and _PainterSampleImpacts in Painter.fxh" );
static_assert( JOB_WORDS == 7, "SplatJob must be 7 words, like SplatJob in Painter.fx" );
static_assert( SEGMENT_WORDS == 7, "SplatSegment must be 7 words, like SplatSegment in Painter.fx" );
static_assert( offsetof( StainSlot, palette ) == 0 && offsetof( StainSlot, rows ) == 2 * sizeof( uint32_t ) && UNIT_WORDS == 66, "StainSlot must match the PAINTER_STAIN_ offsets and PAINTER_UNIT_WORDS in Painter.fxh" );
static_assert( STAIN_INDEX_BITS == 2 && STAIN_TEXEL_BITS == 4, "A texel's bits must match PAINTER_STAIN_INDEX_BITS and PAINTER_STAIN_TEXEL_BITS in Painter.fxh" );

// --------------------------------------------------------------------------------------
// Helpers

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
}

/**
 * @brief The process-wide store behind every Tr2Painter. One structured buffer, the PainterData shader variable,
 * holds the units (each a node of a painter's tree or a stain brick slot, from one allocator), every painter's header
 * and top-level table, and the frame's impacts.
 *
 * Tr2Painter::PaintSegment paints segments in a painter's object space. Painters keep what was painted on the CPU, as
 * segments: the strokes (each segment's stain, until it expires) and the impacts (until they end). Every frame the pool uploads the impacts of the painters that are shown, which shaders draw
 * exactly, and paints shown painters' new strokes into the bricks: the CPU gives each brick a slot, and a compute pass
 * (Painter.fx, Splat) writes the texels. So the bricks are a cache of the strokes. A hidden painter frees its table
 * and bricks, and its strokes wait until it is shown. When a painter needs units for a slot and nodes and too few are
 * free, the pool takes all the bricks of the shown painter furthest away, if at least 1.5 times as far; its strokes
 * wait to go into new bricks. When no painter below it holds bricks, the stroke waits. Owners keep the pool from
 * filling by fading out the paint of the painters smallest on screen (GetFadeOutPixels).
 *
 * Stain is stored on a clock of 256 steps of maxStainTime / MAX_STAIN_STEPS each. A brick's slot holds a palette of up
 * to 3 stains, each a type and the step it expires at, which the CPU keeps and uploads; and a 2-bit index into it and a
 * 2-bit distance per texel, which the Splat pass writes. The CPU empties a palette entry, and frees a brick's slot once
 * all its stain has expired, at the step the GPU stops drawing it.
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
	 * shown painters' strokes, uploads what changed, and runs the Splat pass. Until Painter.fx has loaded, nothing is
	 * queued for Splat, and the strokes go into the bricks again once it has.
	 * @param now Current time in seconds; new paint is stamped with it.
	 */
	void UpdateForFrame( uint64_t frameNumber, double now, Tr2RenderContext& renderContext );
	/**
	 * @brief UpdateForFrame without a scene, for tests and tools.
	 */
	void Update( double now );

	/**
	 * @brief Sets the capacities of the units (66 words each, a stain brick slot or a node), the table region (in words,
	 * shared by every painter's header and top-level table) and the impact region (in words, shared by the frame's
	 * impacts and their cell grids: 12 words an impact, and a grid of 516 words and its index list per painter drawing
	 * any). Fails while any painter holds a table.
	 */
	BlueStdResult SetCapacities( uint32_t units, uint32_t tableWords, uint32_t impactWords );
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
	 * @brief The size on screen, in pixels, at or below which painters' owners fade their paint out fully, so they give up
	 * their room (0 for none): the largest of them that leaves the painters bigger on screen wanting no more than 3/4 of
	 * the units (Tr2Painter::GetUnitsWanted). Worked out at each update from the sizes the owners last reported, and used
	 * by them at their next update, above the scene's low detail threshold.
	 */
	float GetFadeOutPixels() const;

	/**
	 * @brief Returns used and capacity counts, drop counts, painters short of room, and running totals of segments, jobs (bricks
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
	friend class Tr2Painter;

	// The CPU's record of a unit used as a brick's stain slot. It knows its brick two ways: by page and entry in that page
	// (page is NO_SLOT while the slot is free or not yet placed), and by painter and brick position. It also keeps the step
	// its latest stain expires at, and its palette.
	struct Slot
	{
		uint32_t page = Tr2PainterLayout::NO_SLOT;
		uint32_t local = 0;
		Tr2Painter* painter = nullptr;
		uint32_t brick[3] = { 0, 0, 0 };
		// Modulo STAIN_CLOCK_STEPS: the slot is listed under it in m_expiryHeads, with the slots before and after it there
		uint32_t expiryStep = 0;
		uint32_t previous = Tr2PainterLayout::NO_SLOT;
		uint32_t next = Tr2PainterLayout::NO_SLOT;
		// Each palette entry as the GPU reads it, with the step it expires at (0 for none; entry 0 is never used)
		uint16_t entries[Tr2PainterLayout::STAIN_PALETTE_ENTRIES] = {};
		// Entries assigned since the slot was taken, a bit each: texels may point at those
		uint32_t assigned = 0;
		// Entries whose texels Splat empties before this frame's segments. All of them once the slot is taken, as its
		// texels hold whatever the last brick left.
		uint32_t clear = 0;
		// The palette changed since it was uploaded
		bool dirty = false;
	};

	// The CPU's record of a unit used as a node of a painter's tree. Only the painter knows where the node sits in its tree.
	struct Node
	{
		// Entries that aren't 0
		uint32_t used = 0;
		// Counts the times the node was freed, so a segment's bricks recorded before then are skipped
		uint32_t generation = 0;
		// Its block of entries in m_nodeEntries; NO_SLOT while the unit isn't a node
		uint32_t entries = Tr2PainterLayout::NO_SLOT;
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

	// Called by Tr2Painter

	void RegisterPainter( Tr2Painter* painter );
	void UnregisterPainter( Tr2Painter* painter );

	/**
	 * @brief Allocates a range of the table region; NO_SLOT when it has no room.
	 */
	uint32_t AllocateTable( uint32_t words );
	/**
	 * @brief Zeroes a range of the table region, which reads as no paint, and frees it two frames later: objects keep
	 * the offsets they took before a frame's RunFrame until their next update.
	 */
	void FreeTable( uint32_t offset, uint32_t words );

	/**
	 * @brief Whether count units are free, for nodes and slots together.
	 */
	bool HasFreeUnits( uint32_t count ) const;
	/**
	 * @brief Takes a free unit for a node, its entries all 0; the painter puts it in the node above or its top-level
	 * table. Check HasFreeUnits first.
	 */
	uint32_t AllocateNode();
	/**
	 * @brief Frees a node, clearing its entries, without touching the node above or the slots of its bricks.
	 */
	void FreeNode( uint32_t node );
	/**
	 * @brief An entry of a node: the node below, or in a page the brick's slot; NO_SLOT for none, or when the unit isn't
	 * a node.
	 */
	uint32_t GetEntry( uint32_t node, uint32_t index ) const;
	/**
	 * @brief Sets an entry of a node to a node below or a slot, or to none with NO_SLOT.
	 */
	void SetEntry( uint32_t node, uint32_t index, uint32_t value );
	bool IsNodeEmpty( uint32_t node ) const;
	uint32_t CountBricks( const Tr2Painter* painter ) const;

	/**
	 * @brief Queues a stroke for this frame's Splat, in its painter's object units.
	 * @return Its index, for PaintBrick.
	 */
	uint32_t AddSegment( const Vector3& p0, const Vector3& p1, float radius );
	/**
	 * @brief Takes a free unit for the slot of a brick that has none, placed with PlaceSlot or given back with ReturnSlot.
	 * Check HasFreeUnits first.
	 * @param expiryStep The step of the stroke clock its stain expires at (ToStrokeStep).
	 */
	uint32_t TakeSlot( uint32_t expiryStep );
	/**
	 * @brief Makes room for a painter that needs units for a slot and nodes: takes all the bricks of the painter seen
	 * least below it, the one furthest away (the most metres a pixel), if at least 1.5 times as far (CanDrop); hidden
	 * painters hold none. The painter that loses its bricks keeps its strokes, which wait for room.
	 * @return False when no painter seen less than it holds bricks: its stroke waits.
	 */
	bool DropPainterBelow( const Tr2Painter* painter );
	/**
	 * @brief Whether a painter that ran short of room this frame is seen at least as much as this one, so this one finds
	 * no room either.
	 */
	bool IsShortFor( const Tr2Painter* painter ) const;
	/**
	 * @brief A painter's stroke waits for room this frame.
	 */
	void NoteShort( const Tr2Painter* painter );
	/**
	 * @brief The step of the stroke clock a stain expiring then expires at, rounded up, as strokes hold it: modulo
	 * STROKE_CLOCK_STEPS, and modulo STAIN_CLOCK_STEPS the step palette entries hold.
	 */
	uint32_t ToStrokeStep( double expiry ) const;
	/**
	 * @brief Steps until a step of a clock of `period` steps (STAIN_CLOCK_STEPS or STROKE_CLOCK_STEPS), from the paint
	 * time, within half the clock either way: above 0 while a stain expiring at it shows, as Painter.fxh has it.
	 */
	double StepsLeft( uint32_t step, uint32_t period ) const;
	void PlaceSlot( uint32_t slot, Tr2Painter* painter, const uint32_t brick[3], uint32_t page, uint32_t local );
	/**
	 * @brief Frees a slot, leaving its brick's page entry to the caller.
	 */
	void ReleaseSlot( uint32_t slot );
	/**
	 * @brief Gives back a slot from TakeSlot, counting its brick as dropped: no node was free for its page.
	 */
	void ReturnSlot( uint32_t slot );
	/**
	 * @brief Queues the segment for a brick that has a slot, with the entry of the slot's palette its stain takes. The
	 * slot lasts until the segment's stain expires, if later.
	 * @param type The stain's type, 1 to 255.
	 * @param expiryStep The step of the stroke clock its stain expires at (ToStrokeStep).
	 */
	void PaintBrick( uint32_t page, uint32_t local, uint32_t type, uint32_t expiryStep, uint32_t segment );

	/**
	 * @brief Queues words for the buffer, sent together once a frame.
	 * @return False while the buffer doesn't exist.
	 */
	bool Upload( uint32_t offset, uint32_t count, const void* data );
	/**
	 * @brief Adds the time since a CcpGetTimestamp to the paint time GetStats reports, and to its blue statistic.
	 */
	void CountPaintTime( uint64_t startTimestamp );
	/**
	 * @brief A painter drew fewer impacts than it has to draw, as the impact region was full: logged once until
	 * SetCapacities.
	 */
	void LogImpactRegionFull();

	// Implementation

	void RunFrame( double now, Tr2RenderContext& renderContext );
	/**
	 * @brief Counts the update's time, and sets the blue statistics of what the pool holds.
	 */
	void EndFrame( uint64_t updateNanoseconds );
	void CountUpload( uint64_t bytes );
	void CountStrokes( uint64_t& strokes, uint64_t& strokesWaiting ) const;
	/**
	 * @brief The strokes of painters that waited for room this frame.
	 */
	uint64_t CountStrokesWaitingForRoom() const;
	uint64_t GetBufferBytes() const;
	/**
	 * @brief Lays out the buffer for the capacities, and frees every unit and table range.
	 */
	void ResetAll();
	/**
	 * @brief Frees the table ranges FreeTable retired at least two frames ago.
	 */
	void ReleaseRetiredTables();
	// Puts a range back with the free ranges, merged with its neighbours
	void ReturnTable( uint32_t offset, uint32_t words );

	/**
	 * @brief A time on the stain clock, in steps since its origin.
	 */
	double ToStainSteps( double time ) const;
	/**
	 * @brief Picks the entry of a slot's palette a stain takes, changing the palette as needed.
	 * @param expiryStep The step of the stain clock the stain expires at.
	 * @param stales Set to the entries whose earlier segments the change makes stale (see Hit).
	 */
	uint32_t AssignPaletteEntry( uint32_t slotIndex, uint32_t type, uint32_t expiryStep, uint32_t& stales );
	/**
	 * @brief Lists a slot under the step of the stain clock it expires at, or takes it off that list.
	 */
	void LinkSlot( uint32_t slot, uint32_t expiryStep );
	void UnlinkSlot( uint32_t slot );
	/**
	 * @brief Frees a slot and has its painter drop the brick from its tree.
	 */
	void DropSlot( uint32_t slot );
	/**
	 * @brief Whether painter a is seen less than painter b: hidden below shown, hidden longer below hidden, and shown
	 * further away (more metres a pixel) below shown.
	 */
	static bool IsSeenLess( const Tr2Painter* a, const Tr2Painter* b );
	/**
	 * @brief IsSeenLess, but between shown painters only with 1.5 times the metres a pixel: what a painter may take
	 * bricks from.
	 */
	static bool IsClearlySeenLess( const Tr2Painter* a, const Tr2Painter* b );
	/**
	 * @brief Whether a painter's bricks may be taken: it holds some.
	 */
	bool CanDrop( const Tr2Painter* painter ) const;
	void RetireExpiredStain( double now );
	/**
	 * @brief Works out m_fadeOutPixels from the painters' reported sizes and the units they want.
	 */
	void UpdateFadeOut();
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
	 * @brief Queues the pool's header: where the units start, and the stain clock and fade for this frame.
	 */
	void UploadPoolHeader( double now );
	/**
	 * @brief Queues the entries of the nodes that changed since the last upload.
	 */
	void UploadDirtyNodes();
	/**
	 * @brief Queues the palettes of the slots that changed since the last upload.
	 */
	void UploadDirtyPalettes();
	/**
	 * @brief Runs the Splat pass on the frame's segments: one thread group per brick they reach.
	 */
	void Splat( Tr2RenderContext& renderContext );
	/**
	 * @brief Turns the frame's hits into the Splat pass's input: a job per brick with a segment list each, leaving out
	 * bricks that lost their slot and segments whose palette entry no longer holds their stain.
	 */
	void BuildSplatJobs( std::vector<Tr2PainterLayout::SplatJob>& jobs, std::vector<uint32_t>& lists );
	// One of the Splat pass's inputs, grown as needed
	struct Input
	{
		Tr2BufferAL buffer;
		Tr2RuntimeGpuBufferPtr gpuBuffer;
	};
	/**
	 * @brief Uploads one of the Splat pass's inputs, growing its buffer to a power of two when it is too small.
	 * @param stride Bytes per element, as the shader's StructuredBuffer has them.
	 * @return False when the buffer couldn't be made or written.
	 */
	bool UploadInput( Input& input, const char* name, uint32_t stride, uint32_t count, const void* data, Tr2RenderContext& renderContext );

	std::vector<Tr2Painter*> m_painters;

	double m_now = -std::numeric_limits<double>::infinity();
	bool m_hasTime = false;
	uint64_t m_lastFrame = 0;
	bool m_hasFrame = false;

	// The capacities SetCapacities sets, at their defaults: 15.5 MiB of units, 1 MiB of tables and 0.5 MiB of impacts,
	// 16.97 MiB in all
	uint32_t m_unitCapacity = 61440;
	uint32_t m_tableCapacity = 1u << 18;
	uint32_t m_impactWords = 1u << 17;
	uint32_t m_unitBase = 0;
	uint32_t m_tableBase = 0;
	uint32_t m_impactBase = 0;
	uint32_t m_bufferWords = 0;

	// SetStainTimes and SetTexelPixels set these, at their defaults
	float m_maxStainTime = 600.0f;
	float m_stainFadeTime = 30.0f;
	// Seconds per step of the stain clock, and the time it counts from (which moves with sim clock rebases). The step
	// is worked out from m_maxStainTime, so it is declared after it.
	double m_stainStep = double( m_maxStainTime ) / Tr2PainterLayout::MAX_STAIN_STEPS;
	double m_stainClockOrigin = 0.0;
	float m_texelPixels = 1.0f;
	float m_fadeOutPixels = 0.0f;

	// Per unit, for the units that are slots and those that are nodes
	std::vector<Slot> m_slots;
	std::vector<Node> m_nodes;
	std::vector<uint32_t> m_freeUnits;
	uint32_t m_slotsUsed = 0;
	uint32_t m_nodesUsed = 0;
	// Per step of the stain clock, the first used slot expiring at it; NO_SLOT for none
	uint32_t m_expiryHeads[Tr2PainterLayout::STAIN_CLOCK_STEPS];
	// The whole step of the stain clock RetireExpiredStain retired the slots of last, and whether it has
	int64_t m_retiredStep = 0;
	bool m_hasRetired = false;
	// Slots whose palette became dirty since the last upload. A slot listed here may be clean again (freed since, or
	// listed twice), so its dirty flag decides.
	std::vector<uint32_t> m_dirtyPalettes;

	// The nodes' entries, as the GPU has them once the dirty nodes are uploaded: a block of NODE_ENTRIES per node, as
	// many as were ever in use at once, taken again once freed
	std::vector<uint32_t> m_nodeEntries;
	std::vector<uint32_t> m_freeEntryBlocks;
	std::set<uint32_t> m_dirtyNodes;

	// Free ranges of the table region: first word -> words
	std::map<uint32_t, uint32_t> m_freeTable;
	// Freed ranges waiting to be free again (ReleaseRetiredTables), with the frame they were freed in
	struct RetiredTable
	{
		uint32_t offset;
		uint32_t words;
		uint64_t frame;
	};
	std::vector<RetiredTable> m_retiredTable;
	uint32_t m_tableUsed = 0;
	// A table didn't fit; logged once until a range is freed
	bool m_tableFullLogged = false;
	// A painter's impacts didn't fit; logged once until SetCapacities
	bool m_impactRegionFullLogged = false;

	// This frame's segments and the bricks they reach
	std::vector<Tr2PainterLayout::SplatSegment> m_segments;
	std::vector<Hit> m_hits;

	Tr2BufferAL m_buffer;
	// PainterData: holds m_buffer while it exists
	Tr2RuntimeGpuBufferPtr m_gpuBuffer;
	// SplatJobs, SplatLists and SplatSegments
	Input m_jobsInput;
	Input m_listsInput;
	Input m_segmentsInput;
	// The buffer is new: upload every table
	bool m_uploadAll = false;
	// The bricks in the buffer are lost, as the device dropped it, or a Splat that the palettes were changed for
	// failed or couldn't run: the painters paint their strokes into bricks again once Splat can run
	bool m_bufferLost = false;
	// A frame had too many segments for a segment list; logged once
	bool m_inputTooLargeLogged = false;
	Tr2EffectPtr m_effect;
	Tr2VariableStorePtr m_variables;

	// Uploads queued since the last flush: the words back to back, and where each run goes (byte offsets)
	std::vector<uint32_t> m_pendingWords;
	std::vector<Tr2BufferRegionAL> m_pendingRegions;

	// The painter seen most that ran short of room this frame (PaintStrokes); null for none
	const Tr2Painter* m_shortPainter = nullptr;

	uint64_t m_droppedPainters = 0;
	uint64_t m_droppedPainterBricks = 0;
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
