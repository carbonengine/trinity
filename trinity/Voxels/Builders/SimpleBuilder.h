// Copyright © 2026 CCP ehf.

#pragma once

#include "BaseMeshBuilder.h"

namespace voxelUtils
{

class SimpleBuilder : public BaseMeshBuilder
{
public:
	SimpleBuilder( InputSettings inputSettings, OutputSettings outputSettings );

protected:
	GeneratedMesh CreateBuffers( cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel ) override;
};

}