// Copyright © 2026 CCP ehf.

#pragma once

#include "DualGridBuilder.h"

namespace voxelUtils
{

/**
 * @brief Builds mesh buffers using the Dual Contouring dual-vertex algorithm.
 */
class DualContouringBuilder : public DualGridBuilder
{
public:
	DualContouringBuilder( InputSettings inputSettings, OutputSettings outputSettings, uint32_t subdivision, uint32_t tessellation, uint32_t relaxIterations, const Tr2SurfaceCutParams& cutParams );

protected:
	GeneratedMesh CreateBuffers( cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel ) override;

private:
	/**
	 * @brief Computes a dual-contouring vertex for a voxel block by finding sign-change edge crossings, fitting a local QEF with normal-equation/eigendecomposition 
	 * stabilization, and clamping the result inside the block before converting to scaled space.
	 * @param grid The sparse grid containing occupancy, field values and cached sample gradients.
	 * @param field Signed-distance field used to evaluate gradients at crossing endpoints.
	 * @param block Integer block coordinate (minimum cell corner) where the dual vertex is generated.
	 * @param scale Grid-to-output scale factor used to map block-local coordinates to final position.
	 * @return A Vector3 position of the block's dual vertex in scaled coordinates, constrained to remain within the block interior margin.
	 */
	static Vector3 GetDualVertex( const voxelUtils::SparseGrid& grid, const Tr2SignedDistanceField& field, const voxelUtils::DualGridBuilder::Int3& block, int32_t scale );
};

}