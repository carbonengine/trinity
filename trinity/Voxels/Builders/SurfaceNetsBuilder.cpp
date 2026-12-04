// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "SurfaceNetsBuilder.h"

namespace voxelUtils
{

SurfaceNetsBuilder::SurfaceNetsBuilder( InputSettings inputSettings, OutputSettings outputSettings, uint32_t subdivision, uint32_t tessellation, uint32_t relaxIterations, const Tr2SurfaceCutParams& cutParams ) :
	DualGridBuilder( std::move( inputSettings ), outputSettings, subdivision, tessellation, relaxIterations, cutParams )
{
}

SurfaceNetsBuilder::GeneratedMesh SurfaceNetsBuilder::CreateBuffers( cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );

	return CreateBuffersImpl( GetDualVertex, false, allocator, buffers, cancel );
}

Vector3 SurfaceNetsBuilder::GetDualVertex( const voxelUtils::SparseGrid& grid, const Tr2SignedDistanceField&, const Int3& block, int32_t scale )
{
	const voxelUtils::SparseGrid::BlockCells cells = grid.GetBlock( block );
	Vector3 sum = { 0.0, 0.0, 0.0 };
	int32_t count = 0;
	for( const BlockEdge& edge : s_blockEdges )
	{
		const Int3& lo = edge.lo;
		const Int3& hi = edge.hi;
		const int32_t ia = edge.loCorner;
		const int32_t ib = edge.hiCorner;
		if( cells.occupancy[ia] == cells.occupancy[ib] )
		{
			continue;
		}
		const bool loSolid = cells.occupancy[ia] != 0;
		const Int3& solidOffset = loSolid ? lo : hi;
		const Int3& emptyOffset = loSolid ? hi : lo;
		const float da = cells.field[loSolid ? ia : ib];
		const float db = cells.field[loSolid ? ib : ia];
		float t = 0.5;
		// NaN is a cell without a field value, so split the edge
		if( !std::isnan( da ) && !std::isnan( db ) && da != db )
		{
			t = std::min( std::max( da / ( da - db ), s_tMin ), float( 1.0 - s_tMin ) );
		}
		for( int j = 0; j < 3; ++j )
		{
			sum[j] += solidOffset[j] + t * ( emptyOffset[j] - solidOffset[j] );
		}
		++count;
	}
	Vector3 result;
	for( int j = 0; j < 3; ++j )
	{
		const float position = block[j] + sum[j] / count;
		result[j] = std::min( std::max( position, block[j] + s_roamMargin ), block[j] + 1 - s_roamMargin ) / scale;
	}
	return result;
}

}