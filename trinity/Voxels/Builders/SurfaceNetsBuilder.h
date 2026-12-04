// Copyright © 2026 CCP ehf.

#pragma once

#include "DualGridBuilder.h"
#include "../Utilities/Tr2SurfaceCuts.h"
#include "../Utilities/SparseGrid.h"

namespace voxelUtils
{
/**
 * @brief Builds mesh buffers using the Surface Nets dual-vertex algorithm.
 */
class SurfaceNetsBuilder : public DualGridBuilder
{
public:
	SurfaceNetsBuilder( InputSettings inputSettings, OutputSettings outputSettings, uint32_t subdivision, uint32_t tessellation, uint32_t relaxIterations, const Tr2SurfaceCutParams& cutParams );

protected:
	GeneratedMesh CreateBuffers( cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel ) override;

private:
	static constexpr float s_tMin = 0.10; // bound of the edge crossing interpolant off 0/1

	/**
	 * @brief Calculates the position of a new vertex based on the dual contouring algorithm, which places the vertex at the average of the edge crossings of a block in a signed distance field.
	 * @param grid The sparse grid containing the field and occupancy data.
	 * @param sdf The signed distance field.
	 * @param block The coordinates of the block.
	 * @param scale The scale factor.
	 * @return The position of the new vertex.
	 */
	static Vector3 GetDualVertex( const voxelUtils::SparseGrid& grid, const Tr2SignedDistanceField&, const Int3& block, int32_t scale );
};

}