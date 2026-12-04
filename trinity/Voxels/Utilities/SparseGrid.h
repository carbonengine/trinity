// Copyright © 2026 CCP ehf.

#pragma once

#include "Tr2SignedDistanceField.h"

namespace voxelUtils
{

/**
 * @brief Occupancy and field values of a signed distance field subdivided scale-fold, stored sparsely.
 *
 * Terminology:
 * - Sample: a value of the source SDF at an integer grid point.
 * - Lattice: the source grid subdivided scale-fold. A lattice cell's value is the trilinear interpolation of the samples
 *   at cell / scale. Cells are addressed -1..m_latticeDims per axis: the lattice plus a one cell ring of empty cells.
 * - Brick: the scale^3 lattice cells that subdivide one source grid cell, i.e. lie between samples b..b + 1 per axis.
 *   Brick b holds cells b * scale..b * scale + scale - 1. Bricks are addressed -1..m_brickDims per axis; bricks -1 and
 *   m_brickDims are ring bricks that hold only ring cells.
 * - Band brick: a brick whose samples have mixed signs, or a Chebyshev-1 neighbour of one. A sign change between two
 *   lattice cells only happens in or next to a band brick, so only band bricks store per-cell data. All other bricks are
 *   uniformly solid or empty and have no field values.
 * - Slot: the index of a band brick's per-cell data in the dense cell arrays (m_cellOccupancy, m_cellField). Cell data of
 *   slot s starts at s * m_cellsPerBrick.
 * - Local offset: a cell's coordinate within its brick, 0..scale-1 per axis.
 * - Block: 2x2x2 cells, addressed by their minimum cell (-1..m_latticeDims-1 per axis). Dual vertices live in blocks.
 */
struct SparseGrid
{
	using Int3 = std::array<int32_t, 3>;

	/**
	 * @brief The 2x2x2 cells of a block, indexed by corner bits x = 1, y = 2, z = 4.
	 */
	struct BlockCells
	{
		std::array<uint8_t, 8> occupancy;
		std::array<float, 8> field; // NaN where the cell has no field value
	};

	/**
	 * @brief A band brick within a row of bricks (bricks sharing y and z).
	 */
	struct BandBrick
	{
		int32_t x; // brick x coordinate
		uint32_t slot;
	};

	/**
	 * @brief Per axis, the brick coordinate and local offset of a block's low ([0]) and high ([1]) cells. The two cells can lie
	 * in neighbouring bricks.
	 */
	struct BlockAxes
	{
		std::array<std::array<int32_t, 2>, 3> brick;
		std::array<std::array<int32_t, 2>, 3> local;
	};

	/// @brief Slot of a brick that is not in the band.
	static constexpr uint32_t s_noSlot = std::numeric_limits<uint32_t>::max();

	/**
	 * @brief Builds the grid over the field subdivided scale-fold.
	 * @param field The signed distance field to subdivide.
	 * @param scale Lattice cells per brick and axis.
	 * @param withGradients Also cache the field gradients at the samples on the corners of band bricks, for GetGradient.
	 * Ignored at scale 1.
	 * @param cancel Cancellation flag; when set, construction stops early and leaves the grid incomplete.
	 */
	SparseGrid( const Tr2SignedDistanceField& field, int32_t scale, bool withGradients, const std::atomic<bool>& cancel );

	/**
	 * @brief The brick coordinate holding a lattice cell coordinate along one axis (floor division by scale), valid from -scale up.
	 */
	int32_t GetBrickCoord( int32_t cellCoord ) const;

	/**
	 * @brief Index of a brick (-1..m_brickDims per axis) into the per-brick arrays.
	 */
	size_t GetBrickIndex( int32_t x, int32_t y, int32_t z ) const;

	/**
	 * @brief Finds the brick index of a cell (-1..m_latticeDims per axis) and the cell's index within the brick's cell data.
	 */
	void Locate( const Int3& cell, size_t& brickIndex, size_t& cellIndex ) const;

	/**
	 * @brief Whether every cell of a brick has the same occupancy, and which.
	 * @param brickIndex The brick, as returned by GetBrickIndex.
	 * @param occupancy Receives the shared occupancy when the brick is uniform.
	 */
	bool GetUniformOccupancy( size_t brickIndex, uint8_t& occupancy ) const;

	/**
	 * @brief Splits a block, addressed by its minimum cell, into its BlockAxes.
	 */
	BlockAxes GetBlockAxes( const Int3& block ) const;

	/**
	 * @brief Gathers the cells of a block, addressed by its minimum cell.
	 */
	BlockCells GetBlock( const Int3& block ) const;

	/**
	 * @brief Gathers the cells of a block from its BlockAxes.
	 */
	BlockCells GetBlock( const BlockAxes& axes ) const;

	/**
	 * @brief The gradient at a block corner (indexed as in BlockCells): the trilinear interpolation of the cached sample
	 * gradients of the corner's brick, lerped in the same order as the field values.
	 * @return False when no gradients were cached, or the corner's brick is a ring brick or not in the band.
	 */
	bool GetGradient( const BlockAxes& axes, int32_t corner, Vector3& gradient ) const;

	/**
	 * @brief The band bricks of the row of bricks at y, z (-1..m_brickDims), in ascending x.
	 */
	std::pair<const BandBrick*, const BandBrick*> GetBandRow( int32_t y, int32_t z ) const;

	/**
	 * @brief The interpolation weight of a local offset toward the brick's high samples. Field values and sample gradients both
	 * use it, so they interpolate with bit-identical weights.
	 */
	float GetLerpWeight( int32_t local ) const
	{
		return float( local ) / float( m_scale );
	}

	// Dimensions

	const Int3 m_brickDims; // bricks per axis, excluding ring bricks; equals the source grid's cells per axis
	const int32_t m_scale; // lattice cells per brick and axis
	const Int3 m_latticeDims; // lattice cells per axis, excluding ring cells; m_brickDims * m_scale
	const std::array<size_t, 3> m_brickStrides; // per-axis strides of GetBrickIndex
	const std::array<size_t, 3> m_cellStrides; // per-axis strides of a local offset within a brick's cell data
	const size_t m_cellsPerBrick; // scale^3

	// Per brick, indexed by GetBrickIndex

	std::vector<uint32_t> m_brickSlots; // the brick's slot, or s_noSlot when it is not in the band
	std::vector<uint8_t> m_brickSolid; // occupancy of all the brick's cells; only meaningful for bricks without a slot

	// Band bricks

	std::vector<uint32_t> m_bandRowOffsets; // per row of bricks, its first entry in m_bandBricks; one extra entry at the end
	std::vector<BandBrick> m_bandBricks; // the band bricks row by row; an entry's position here is its slot

	// Per slot, and per cell of a slot (indexed slot * m_cellsPerBrick + local offset). Band ring bricks keep empty cells
	// with no field values

	std::vector<uint8_t> m_slotUniform; // 1 when all the slot's cells have the same occupancy
	std::vector<uint8_t> m_cellOccupancy; // 1 for solid cells
	std::vector<float> m_cellField; // NaN where the cell has no field value

	// Cached sample gradients

	std::array<size_t, 3> m_sampleStrides = {}; // per-axis strides of m_sampleGradients
	std::vector<Vector3> m_sampleGradients; // per sample 0..m_brickDims, its field gradient where it is a corner of a non-ring band brick; empty unless requested

private:
	/**
	 * @brief Sets m_brickSolid for every brick from its corner samples.
	 * @return Per brick (indexed by GetBrickIndex), 1 when its corner samples have mixed signs.
	 */
	std::vector<uint8_t> ClassifyBricks( const Tr2SignedDistanceField& field );

	/**
	 * @brief Grows a per-brick mask by one brick in every direction, diagonals included (Chebyshev-1 dilation).
	 */
	void DilateBand( std::vector<uint8_t>& band ) const;

	/**
	 * @brief Gives every brick in the band a slot, numbered row by row, and allocates the slots' cell data as empty cells
	 * with no field value.
	 */
	void AssignSlots( const std::vector<uint8_t>& band );

	/**
	 * @brief Fills a slot's cells with the trilinear interpolation of its brick's corner samples.
	 * @param brick The brick coordinate, 0..m_brickDims-1 per axis.
	 * @param weights GetLerpWeight per local offset.
	 */
	void FillSlot( const Tr2SignedDistanceField& field, const Int3& brick, uint32_t slot, const std::vector<float>& weights );

	/**
	 * @brief Caches the field gradients of a brick's corner samples, skipping samples already cached.
	 * @param brick The brick coordinate, 0..m_brickDims-1 per axis.
	 * @param cached Per sample, 1 once its gradient is in m_sampleGradients.
	 */
	void CacheCornerGradients( const Tr2SignedDistanceField& field, const Int3& brick, std::vector<uint8_t>& cached );
};

}