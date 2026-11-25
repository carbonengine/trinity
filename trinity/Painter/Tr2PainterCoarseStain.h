// Copyright © 2026 CCP ehf.

#pragma once

#include "Tr2PainterLayout.h"

class Tr2PainterTable;

/**
 * @brief A painter's coarse stain: the stain at every brick corner of its pages, in one of the pool's coarse blocks per
 * page, for shaders to fall back to where a stain brick was evicted, so old stain blurs instead of leaving brick-shaped
 * holes. A block holds its page in the painter's table, so shaders still find the corners once the page's bricks are
 * gone. The painter writes the corners only while its coarseStain is on; everything else here does nothing for a page
 * without a block.
 */
class Tr2PainterCoarseStain
{
public:
	using Texels = Tr2PainterTexels;

	/**
	 * @param grid The painter's grid, and @param table its table; both outlive the coarse stain.
	 */
	Tr2PainterCoarseStain( const Tr2PainterGrid& grid, Tr2PainterTable& table );

	Tr2PainterCoarseStain( const Tr2PainterCoarseStain& ) = delete;
	Tr2PainterCoarseStain& operator=( const Tr2PainterCoarseStain& ) = delete;

	/**
	 * @brief Copies a stain brick's corner texels into its page's block, taking a block from the pool when the page has
	 * none (logged once when the pool has none free).
	 */
	void WriteCorners( uint32_t key, const Texels& stain );
	/**
	 * @brief The pool evicted a brick's stain: the corners are all that's left of it.
	 */
	void MarkEvicted( uint32_t key );
	/**
	 * @brief Fills a brick's new stain from the corners when its stain was evicted, trilinearly between them, so painting
	 * it again starts from what shaders showed. Other new bricks start empty: their corners only hold what neighbours
	 * painted on the faces they share, which the brick's own paint writes too.
	 */
	void FillEvicted( uint32_t key, Texels& stain );
	/**
	 * @brief The stain the corners give at a position in a brick, trilinearly between the brick's corners.
	 * @param local The position in texels from the brick's origin.
	 * @return False when the brick's page has no block.
	 */
	bool Sample( uint32_t key, const float local[3], Vector4& stain ) const;
	/**
	 * @brief Clears the corners in an object-space box (with a tolerance, in bricks), and gives back the blocks left
	 * empty.
	 */
	void ClearBox( const float lo[3], const float hi[3], float tolerance );

	/**
	 * @brief Uploads the blocks that changed.
	 */
	void Upload();
	/**
	 * @brief Uploads every block again.
	 */
	void MarkDirty();
	/**
	 * @brief Gives every block back to the pool.
	 */
	void ReleaseAll();

	uint32_t GetBlockCount() const;
	/**
	 * @brief Bricks whose stain was evicted, so the corners are all that's left of it.
	 */
	const Tr2PainterBrickSet& GetEvicted() const;

private:
	struct Block
	{
		uint32_t block = Tr2PainterLayout::NO_SLOT;
		std::array<uint32_t, Tr2PainterLayout::COARSE_BLOCK_WORDS> corners{};
		bool dirty = true;
	};

	Block* AcquireBlock( uint32_t top );
	void ReleaseBlock( uint32_t top );
	Vector4 SampleBlock( const Block& block, uint32_t key, const float local[3] ) const;

	const Tr2PainterGrid& m_grid;
	Tr2PainterTable& m_table;
	// By top-level entry
	std::unordered_map<uint32_t, Block> m_blocks;
	// Only on pages with a block
	Tr2PainterBrickSet m_evicted;
	// The pool had no free block; logged once until one is taken
	bool m_failed = false;
};
