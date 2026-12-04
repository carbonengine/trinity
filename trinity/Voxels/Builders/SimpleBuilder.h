// Copyright © 2026 CCP ehf.

#pragma once

#include "BaseMeshBuilder.h"

namespace voxelUtils
{

/**
 * @brief Simple voxel mesh builder that uses boxes for occupied voxels. This builder is the fastest and simplest, 
 * but produces a blocky mesh with no smoothing or curvature. It is mostly for debugging and testing purposes.
 */
class SimpleBuilder : public BaseMeshBuilder
{
public:
	SimpleBuilder( InputSettings inputSettings, OutputSettings outputSettings );

protected:
	GeneratedMesh CreateBuffers( cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel ) override;
};

}