// Copyright © 2026 CCP ehf.

#pragma once

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstring>
#include <unordered_map>

/**
 * @brief Brick, table and buffer layout shared by Tr2Painter, Tr2PainterPool and the consumer shader include
 * (shaders/include/Carbon/SpaceScene/Painter.fxh), which must agree on it: every constant and bit field here has a
 * PAINTER_ counterpart there.
 *
 * All paint lives in one StructuredBuffer<uint>, the PainterData shader variable, in words (uints):
 * - The pool header (PoolHeaderWord): where the page, stain, alive, table, brush curve and coarse regions start.
 * - Page region: pages of 8^3 entries. An entry holds stain slot + 1 in its low PAGE_ENTRY_SLOT_BITS and alive slot + 1
 *   in the high ones (PackPageEntry).
 * - Stain region: bricks of 8^3 texels, one RGBA8 word per texel (r in the low byte).
 * - Alive region: bricks of 8^3 texels, one word per texel holding the alive state (PackAliveState): death time in
 *   ticks since the painter's epoch above ALIVE_BRUSH_BITS and the brush's entry in the pool's brush table below,
 *   0 = nothing alive. Shaders turn it into colour.
 * - Table region: one range per painter, found at the painter's buffer index:
 *   - A painter header (PainterHeaderWord): origin in object units (3 floats), 1 / texel size in object units (float),
 *     top-level table dimensions (3 uints), and the painter's clock: the current time in ticks since its epoch (float).
 *   - The top-level table, one entry per page of 8^3 bricks (PackTopEntry): page index + 1 in the low TOP_PAGE_BITS
 *     (0 = nothing painted there), and coarse block + 1 above them (0 = none).
 * - Brush curve region: MAX_BRUSHES entries of BRUSH_CURVE_WORDS, one per entry of the pool's brush table: its
 *   curve samples per tick (float, (CURVE_SAMPLES - 1) / alive ticks, 0 = no glow) and CURVE_SAMPLES RGBA16F colours,
 *   two words each, evenly spaced from birth (sample 0) to death.
 * - Coarse region: blocks of COARSE_BLOCK_WORDS, one per page of a painter that keeps coarse stain: the stain at the
 *   page's brick corners, (PAGE_BRICKS + 1)^3 RGBA8 words. Neighbouring pages share their faces' corners. Shaders
 *   fall back to it where a brick has no stain slot.
 * Texels within a brick, entries within a page, corners within a coarse block and pages within a painter's grid are
 * ordered x fastest, then y, then z.
 */
namespace Tr2PainterLayout
{
// Texels per brick axis
constexpr uint32_t BRICK_TEXELS = 8;
// Texel intervals per brick axis: neighbouring bricks share faces, so brick b covers texels BRICK_SPAN b to
// BRICK_SPAN b + BRICK_SPAN
constexpr uint32_t BRICK_SPAN = BRICK_TEXELS - 1;
constexpr uint32_t BRICK_TEXEL_COUNT = BRICK_TEXELS * BRICK_TEXELS * BRICK_TEXELS;
// Bricks per page axis, i.e. per top-level table entry
constexpr uint32_t PAGE_BRICKS = 8;
constexpr uint32_t PAGE_ENTRY_COUNT = PAGE_BRICKS * PAGE_BRICKS * PAGE_BRICKS;
// Brick corners per coarse block axis
constexpr uint32_t COARSE_CORNERS = PAGE_BRICKS + 1;
constexpr uint32_t NO_SLOT = 0xffffffff;

// The two layers of paint. Each has its own brick slots in the pool, region in the buffer and half of a page entry.
enum Layer : uint32_t
{
	// RGBA8 that stays until cleared or evicted
	STAIN,
	// State that glows and expires
	ALIVE,
	LAYER_COUNT,
};

// A page entry holds slot + 1 of each layer in PAGE_ENTRY_SLOT_BITS, stain lowest
constexpr uint32_t PAGE_ENTRY_SLOT_BITS = 16;
constexpr uint32_t PAGE_ENTRY_SLOT_MASK = ( 1u << PAGE_ENTRY_SLOT_BITS ) - 1;
constexpr uint32_t MAX_SLOTS = PAGE_ENTRY_SLOT_MASK;
static_assert( PAGE_ENTRY_SLOT_BITS * LAYER_COUNT == 32, "A page entry is one word" );

// A top-level table entry holds page index + 1 in its low TOP_PAGE_BITS and coarse block + 1 above them
constexpr uint32_t TOP_PAGE_BITS = 20;
constexpr uint32_t TOP_PAGE_MASK = ( 1u << TOP_PAGE_BITS ) - 1;
constexpr uint32_t MAX_PAGES = TOP_PAGE_MASK;
constexpr uint32_t MAX_COARSE_BLOCKS = ( 1u << ( 32 - TOP_PAGE_BITS ) ) - 1;

// Alive state: death time in ticks since the painter's epoch above ALIVE_BRUSH_BITS, brush table entry below
constexpr uint32_t ALIVE_BRUSH_BITS = 8;
constexpr uint32_t ALIVE_BRUSH_MASK = ( 1u << ALIVE_BRUSH_BITS ) - 1;
constexpr uint32_t ALIVE_MAX_TICKS = ( 1u << ( 32 - ALIVE_BRUSH_BITS ) ) - 1;
constexpr double ALIVE_TICKS_PER_SECOND = 240.0;
constexpr uint32_t MAX_BRUSHES = 1u << ALIVE_BRUSH_BITS;

// The pool header: the first word of each region
enum PoolHeaderWord : uint32_t
{
	POOL_HEADER_PAGE_BASE,
	// The stain and alive regions, in Layer order
	POOL_HEADER_LAYER_BASE,
	POOL_HEADER_TABLE_BASE = POOL_HEADER_LAYER_BASE + LAYER_COUNT,
	POOL_HEADER_CURVE_BASE,
	POOL_HEADER_COARSE_BASE,
	POOL_HEADER_WORDS,
};

// A painter's header, at its buffer index
enum PainterHeaderWord : uint32_t
{
	// Origin in object units, 3 floats
	PAINTER_HEADER_ORIGIN,
	// 1 / texel size in object units, float
	PAINTER_HEADER_INVERSE_TEXEL = PAINTER_HEADER_ORIGIN + 3,
	// Top-level table dimensions, 3 uints
	PAINTER_HEADER_TOP_DIMENSIONS,
	// The painter's clock: the current time in ticks since its epoch, float
	PAINTER_HEADER_CLOCK = PAINTER_HEADER_TOP_DIMENSIONS + 3,
	// The top-level table follows the header
	PAINTER_HEADER_WORDS,
};

// Colours per brush curve; shaders pick the nearest
constexpr uint32_t CURVE_SAMPLES = 256;
// Words per brush entry in the brush curve region: samples per tick, then two words per sample
constexpr uint32_t BRUSH_CURVE_WORDS = 1 + 2 * CURVE_SAMPLES;
constexpr uint32_t BRUSH_CURVE_REGION_WORDS = MAX_BRUSHES * BRUSH_CURVE_WORDS;
constexpr uint32_t COARSE_BLOCK_WORDS = COARSE_CORNERS * COARSE_CORNERS * COARSE_CORNERS;
// Most words the buffer may hold: the structured buffer element limit on D3D11
constexpr uint64_t MAX_BUFFER_WORDS = uint64_t( 1 ) << 27;

// Painter.fxh can't include this header, so it repeats these values as PAINTER_ constants: change both together
static_assert( BRICK_TEXELS == 8 && PAGE_BRICKS == 8 && CURVE_SAMPLES == 256, "Painter.fxh: PAINTER_BRICK_TEXELS, PAINTER_PAGE_BRICKS, PAINTER_CURVE_SAMPLES" );
static_assert( PAGE_ENTRY_SLOT_BITS == 16 && TOP_PAGE_BITS == 20 && ALIVE_BRUSH_BITS == 8, "Painter.fxh: PAINTER_PAGE_ENTRY_SLOT_BITS, PAINTER_TOP_PAGE_BITS, PAINTER_ALIVE_BRUSH_BITS" );
static_assert( POOL_HEADER_PAGE_BASE == 0 && POOL_HEADER_LAYER_BASE + STAIN == 1 && POOL_HEADER_LAYER_BASE + ALIVE == 2 && POOL_HEADER_CURVE_BASE == 4 &&
				   POOL_HEADER_COARSE_BASE == 5,
			   "Painter.fxh: PAINTER_POOL_*" );
static_assert( PAINTER_HEADER_ORIGIN == 0 && PAINTER_HEADER_INVERSE_TEXEL == 3 && PAINTER_HEADER_TOP_DIMENSIONS == 4 && PAINTER_HEADER_CLOCK == 7 &&
				   PAINTER_HEADER_WORDS == 8,
			   "Painter.fxh: PAINTER_HEADER_*" );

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

inline uint32_t PackPageEntry( const uint32_t slots[LAYER_COUNT] )
{
	uint32_t entry = 0;
	for( uint32_t layer = 0; layer < LAYER_COUNT; ++layer )
	{
		entry |= ( slots[layer] != NO_SLOT ? slots[layer] + 1 : 0 ) << ( PAGE_ENTRY_SLOT_BITS * layer );
	}
	return entry;
}

/**
 * @brief A layer's slot in a page entry; NO_SLOT for none.
 */
inline uint32_t PageEntrySlot( uint32_t entry, Layer layer )
{
	uint32_t slot = ( entry >> ( PAGE_ENTRY_SLOT_BITS * layer ) ) & PAGE_ENTRY_SLOT_MASK;
	return slot != 0 ? slot - 1 : NO_SLOT;
}

inline uint32_t PackTopEntry( uint32_t page, uint32_t coarseBlock )
{
	return ( page != NO_SLOT ? page + 1 : 0 ) | ( coarseBlock != NO_SLOT ? ( coarseBlock + 1 ) << TOP_PAGE_BITS : 0 );
}

/**
 * @brief The page a top-level table entry points at; NO_SLOT for none.
 */
inline uint32_t TopEntryPage( uint32_t entry )
{
	uint32_t page = entry & TOP_PAGE_MASK;
	return page != 0 ? page - 1 : NO_SLOT;
}

inline uint32_t PackAliveState( uint32_t deathTicks, uint32_t brush )
{
	return ( deathTicks << ALIVE_BRUSH_BITS ) | ( brush & ALIVE_BRUSH_MASK );
}

inline uint32_t AliveStateTicks( uint32_t state )
{
	return state >> ALIVE_BRUSH_BITS;
}

inline uint32_t AliveStateBrush( uint32_t state )
{
	return state & ALIVE_BRUSH_MASK;
}

/**
 * @brief One channel (0 = r) of an RGBA8 stain texel, 0-255.
 */
inline uint32_t StainChannel( uint32_t texel, uint32_t channel )
{
	return ( texel >> ( 8 * channel ) ) & 0xff;
}

/**
 * @brief A stain channel's value as stored: [0, 1] in 255 steps, rounded to the nearest.
 */
inline uint32_t StainUnorm8( float v )
{
	return uint32_t( std::min( std::max( v, 0.0f ), 1.0f ) * 255.0f + 0.5f );
}

inline uint32_t PackStain( const Vector4& rgba )
{
	return StainUnorm8( rgba.x ) | ( StainUnorm8( rgba.y ) << 8 ) | ( StainUnorm8( rgba.z ) << 16 ) | ( StainUnorm8( rgba.w ) << 24 );
}

inline Vector4 UnpackStain( uint32_t texel )
{
	return Vector4(
		float( StainChannel( texel, 0 ) ) / 255.0f,
		float( StainChannel( texel, 1 ) ) / 255.0f,
		float( StainChannel( texel, 2 ) ) / 255.0f,
		float( StainChannel( texel, 3 ) ) / 255.0f );
}

inline uint32_t TexelIndex( uint32_t i, uint32_t j, uint32_t k )
{
	return i + BRICK_TEXELS * ( j + BRICK_TEXELS * k );
}

inline uint32_t CoarseCornerIndex( uint32_t i, uint32_t j, uint32_t k )
{
	return i + COARSE_CORNERS * ( j + COARSE_CORNERS * k );
}

/**
 * @brief Weight of one of a cell's 8 corners (bit 0: x, bit 1: y, bit 2: z) at a position in it, for trilinear
 * filtering.
 * @param fraction The position within the cell, 0 to 1 per axis.
 */
inline float TrilinearWeight( uint32_t corner, const float fraction[3] )
{
	float weight = 1.0f;
	for( uint32_t c = 0; c < 3; ++c )
	{
		weight *= ( ( corner >> c ) & 1 ) ? fraction[c] : 1.0f - fraction[c];
	}
	return weight;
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
 * @brief One layer's texels of a brick, x fastest: RGBA8 stain, or alive state (Tr2PainterLayout::PackAliveState).
 */
using Tr2PainterTexels = std::array<uint32_t, Tr2PainterLayout::BRICK_TEXEL_COUNT>;

/**
 * @brief A bit per brick of one page, by page-local index.
 */
using Tr2PainterPageBits = std::array<uint64_t, Tr2PainterLayout::PAGE_ENTRY_COUNT / 64>;

/**
 * @brief A painter's brick grid: where its bricks lie in object space and how they are addressed. A brick is numbered
 * in the whole grid by its key, its page by its top-level entry ("top"), and within its page by its page-local index;
 * all count x fastest, then y, then z. A plain value, so work on other threads can take a copy.
 */
struct Tr2PainterGrid
{
	bool valid = false;
	// Origin (the painter's boundsMin) in object units
	Vector3 origin = Vector3( 0.0f, 0.0f, 0.0f );
	// Texel size in object units
	float texel = 1.0f;
	// Brick grid dimensions: top-level dimensions times PAGE_BRICKS
	uint32_t bricks[3] = { 0, 0, 0 };
	// Top-level table dimensions
	uint32_t top[3] = { 0, 0, 0 };

	/**
	 * @brief A brick's side in object units.
	 */
	float GetBrickSpan() const
	{
		return texel * Tr2PainterLayout::BRICK_SPAN;
	}

	uint32_t BrickKey( uint32_t bx, uint32_t by, uint32_t bz ) const
	{
		return bx + bricks[0] * ( by + bricks[1] * bz );
	}

	void BrickCoord( uint32_t key, uint32_t b[3] ) const
	{
		b[0] = key % bricks[0];
		b[1] = ( key / bricks[0] ) % bricks[1];
		b[2] = key / ( bricks[0] * bricks[1] );
	}

	uint32_t TopIndex( uint32_t bx, uint32_t by, uint32_t bz ) const
	{
		using Tr2PainterLayout::PAGE_BRICKS;
		return bx / PAGE_BRICKS + top[0] * ( by / PAGE_BRICKS + top[1] * ( bz / PAGE_BRICKS ) );
	}

	uint32_t TopIndex( uint32_t key ) const
	{
		uint32_t b[3];
		BrickCoord( key, b );
		return TopIndex( b[0], b[1], b[2] );
	}

	void TopCoord( uint32_t topIndex, uint32_t t[3] ) const
	{
		t[0] = topIndex % top[0];
		t[1] = ( topIndex / top[0] ) % top[1];
		t[2] = topIndex / ( top[0] * top[1] );
	}

	static uint32_t PageLocalIndex( uint32_t bx, uint32_t by, uint32_t bz )
	{
		using Tr2PainterLayout::PAGE_BRICKS;
		return bx % PAGE_BRICKS + PAGE_BRICKS * ( by % PAGE_BRICKS + PAGE_BRICKS * ( bz % PAGE_BRICKS ) );
	}

	uint32_t PageLocalIndex( uint32_t key ) const
	{
		uint32_t b[3];
		BrickCoord( key, b );
		return PageLocalIndex( b[0], b[1], b[2] );
	}

	/**
	 * @brief The key of the brick at a page-local index of a top-level entry's page.
	 */
	uint32_t PageBrickKey( uint32_t topIndex, uint32_t local ) const
	{
		using Tr2PainterLayout::PAGE_BRICKS;
		uint32_t t[3];
		TopCoord( topIndex, t );
		return BrickKey( t[0] * PAGE_BRICKS + local % PAGE_BRICKS,
						 t[1] * PAGE_BRICKS + ( local / PAGE_BRICKS ) % PAGE_BRICKS,
						 t[2] * PAGE_BRICKS + local / ( PAGE_BRICKS * PAGE_BRICKS ) );
	}
};

/**
 * @brief A set of bricks of a painter's grid: a bit per brick of every page that has any, by top-level entry.
 */
class Tr2PainterBrickSet
{
public:
	using Pages = std::unordered_map<uint32_t, Tr2PainterPageBits>;

	/**
	 * @brief Adds a brick; returns whether it wasn't in the set.
	 */
	bool Insert( uint32_t top, uint32_t local )
	{
		auto& word = m_pages[top][local >> 6];
		bool added = ( word & Bit( local ) ) == 0;
		word |= Bit( local );
		return added;
	}

	/**
	 * @brief Removes a brick, and its page once that holds no other.
	 */
	void Erase( uint32_t top, uint32_t local )
	{
		auto it = m_pages.find( top );
		if( it == m_pages.end() || !( it->second[local >> 6] & Bit( local ) ) )
		{
			return;
		}
		it->second[local >> 6] &= ~Bit( local );
		if( CountBits( it->second ) == 0 )
		{
			m_pages.erase( it );
		}
	}

	bool Contains( uint32_t top, uint32_t local ) const
	{
		auto it = m_pages.find( top );
		return it != m_pages.end() && ( it->second[local >> 6] & Bit( local ) ) != 0;
	}

	void ErasePage( uint32_t top )
	{
		m_pages.erase( top );
	}

	uint32_t Count() const
	{
		uint32_t count = 0;
		for( const auto& [top, bits] : m_pages )
		{
			count += CountBits( bits );
		}
		return count;
	}

	Pages& GetPages()
	{
		return m_pages;
	}

	const Pages& GetPages() const
	{
		return m_pages;
	}

	/**
	 * @brief Calls f( top, local ) for every brick in the set.
	 */
	template <typename F>
	void ForEach( F&& f ) const
	{
		for( const auto& [top, bits] : m_pages )
		{
			for( uint32_t word = 0; word < uint32_t( bits.size() ); ++word )
			{
				if( bits[word] == 0 )
				{
					continue;
				}
				for( uint32_t bit = 0; bit < 64; ++bit )
				{
					if( ( bits[word] >> bit ) & 1 )
					{
						f( top, word * 64 + bit );
					}
				}
			}
		}
	}

private:
	static uint64_t Bit( uint32_t local )
	{
		return uint64_t( 1 ) << ( local & 63 );
	}

	static uint32_t CountBits( const Tr2PainterPageBits& bits )
	{
		uint32_t count = 0;
		for( auto word : bits )
		{
			count += uint32_t( std::bitset<64>( word ).count() );
		}
		return count;
	}

	Pages m_pages;
};
