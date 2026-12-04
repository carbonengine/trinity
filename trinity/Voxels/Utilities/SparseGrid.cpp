// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "SparseGrid.h"

using namespace voxelUtils;

namespace
{
/**
 * @brief Calls f( x, y, z ) for every brick, ring bricks included (-1..dims per axis), in GetBrickIndex order.
 */
template <typename F>
void ForEachBrick( const SparseGrid::Int3& dims, F&& f )
{
	for( int32_t z = -1; z <= dims[2]; ++z )
	{
		for( int32_t y = -1; y <= dims[1]; ++y )
		{
			for( int32_t x = -1; x <= dims[0]; ++x )
			{
				f( x, y, z );
			}
		}
	}
}

/**
 * @brief The offset of a cube corner from the cube's minimum corner, for corner bits x = 1, y = 2, z = 4.
 */
constexpr SparseGrid::Int3 GetCornerOffset( int32_t corner )
{
	return { corner & 1, ( corner >> 1 ) & 1, corner >> 2 };
}
}

SparseGrid::SparseGrid( const Tr2SignedDistanceField& field, int32_t scale_, bool withGradients, const std::atomic<bool>& cancel ) :
	m_brickDims( { int32_t( field.GetDimensions().width ), int32_t( field.GetDimensions().height ), int32_t( field.GetDimensions().depth ) } ),
	m_scale( scale_ ),
	m_latticeDims( { m_brickDims[0] * scale_, m_brickDims[1] * scale_, m_brickDims[2] * scale_ } ),
	m_brickStrides( { 1, size_t( m_brickDims[0] + 2 ), size_t( m_brickDims[0] + 2 ) * size_t( m_brickDims[1] + 2 ) } ),
	m_cellStrides( { 1, size_t( scale_ ), size_t( scale_ ) * size_t( scale_ ) } ),
	m_cellsPerBrick( m_cellStrides[2] * size_t( scale_ ) ),
	m_brickSlots( m_brickStrides[2] * size_t( m_brickDims[2] + 2 ), s_noSlot ),
	m_brickSolid( m_brickSlots.size(), 0 )
{
	// The band: bricks with mixed corner samples, dilated by one brick, which is where the crossing partners of their cells live
	std::vector<uint8_t> band = ClassifyBricks( field );
	DilateBand( band );
	AssignSlots( band );

	// Gradients are only interpolated within bricks; at scale 1 cells are samples and read the field's gradients directly
	withGradients = withGradients && m_scale > 1;
	std::vector<uint8_t> gradientCached;
	if( withGradients )
	{
		m_sampleStrides = { 1, size_t( m_brickDims[0] + 1 ), size_t( m_brickDims[0] + 1 ) * size_t( m_brickDims[1] + 1 ) };
		m_sampleGradients.resize( m_sampleStrides[2] * size_t( m_brickDims[2] + 1 ) );
		gradientCached.resize( m_sampleGradients.size(), 0 );
	}

	std::vector<float> weights( m_scale );
	for( int32_t i = 0; i < m_scale; ++i )
	{
		weights[i] = GetLerpWeight( i );
	}

	// Only bricks 0..m_brickDims-1 hold lattice cells; slots of ring bricks keep their empty cells
	for( int32_t bz = 0; bz < m_brickDims[2]; ++bz )
	{
		if( cancel )
		{
			return;
		}
		for( int32_t by = 0; by < m_brickDims[1]; ++by )
		{
			const auto [first, last] = GetBandRow( by, bz );
			for( auto bandBrick = first; bandBrick != last; ++bandBrick )
			{
				if( bandBrick->x < 0 || bandBrick->x >= m_brickDims[0] )
				{
					continue;
				}
				const Int3 brick = { bandBrick->x, by, bz };
				FillSlot( field, brick, bandBrick->slot, weights );
				if( withGradients )
				{
					// Cells interpolate the corner gradients on demand (GetGradient), as few are crossing ends
					CacheCornerGradients( field, brick, gradientCached );
				}
			}
		}
	}
}

std::vector<uint8_t> SparseGrid::ClassifyBricks( const Tr2SignedDistanceField& field )
{
	// Sample occupancy over -1..m_brickDims + 1 per axis, the corners of every brick including the ring
	const std::array<size_t, 3> strides = { 1, size_t( m_brickDims[0] + 3 ), size_t( m_brickDims[0] + 3 ) * size_t( m_brickDims[1] + 3 ) };
	std::vector<uint8_t> sampleSolid( strides[2] * size_t( m_brickDims[2] + 3 ) );
	size_t i = 0;
	for( int32_t z = -1; z <= m_brickDims[2] + 1; ++z )
	{
		for( int32_t y = -1; y <= m_brickDims[1] + 1; ++y )
		{
			for( int32_t x = -1; x <= m_brickDims[0] + 1; ++x, ++i )
			{
				sampleSolid[i] = field.GetValue( x, y, z ) <= 0.0 ? 1 : 0;
			}
		}
	}

	// A brick is solid when all its corner samples are, and mixed when some are
	std::vector<uint8_t> mixed( m_brickSlots.size(), 0 );
	ForEachBrick( m_brickDims, [&]( int32_t x, int32_t y, int32_t z ) {
		const size_t minCorner = size_t( x + 1 ) + strides[1] * size_t( y + 1 ) + strides[2] * size_t( z + 1 );
		int32_t solidCorners = 0;
		for( int32_t corner = 0; corner < 8; ++corner )
		{
			const Int3 offset = GetCornerOffset( corner );
			solidCorners += sampleSolid[minCorner + size_t( offset[0] ) + strides[1] * size_t( offset[1] ) + strides[2] * size_t( offset[2] )];
		}
		const size_t brick = GetBrickIndex( x, y, z );
		m_brickSolid[brick] = solidCorners == 8 ? 1 : 0;
		mixed[brick] = solidCorners > 0 && solidCorners < 8 ? 1 : 0;
	} );
	return mixed;
}

void SparseGrid::DilateBand( std::vector<uint8_t>& band ) const
{
	// Separable: dilating along each axis in turn reaches the diagonal neighbours too
	for( int axis = 0; axis < 3; ++axis )
	{
		const std::vector<uint8_t> before = band;
		const size_t stride = m_brickStrides[axis];
		ForEachBrick( m_brickDims, [&]( int32_t x, int32_t y, int32_t z ) {
			const int32_t coord = axis == 0 ? x : axis == 1 ? y :
															  z;
			const size_t i = GetBrickIndex( x, y, z );
			if( ( coord > -1 && before[i - stride] ) || ( coord < m_brickDims[axis] && before[i + stride] ) )
			{
				band[i] = 1;
			}
		} );
	}
}

void SparseGrid::AssignSlots( const std::vector<uint8_t>& band )
{
	m_bandRowOffsets.reserve( size_t( m_brickDims[1] + 2 ) * size_t( m_brickDims[2] + 2 ) + 1 );
	ForEachBrick( m_brickDims, [&]( int32_t x, int32_t y, int32_t z ) {
		if( x == -1 )
		{
			m_bandRowOffsets.push_back( uint32_t( m_bandBricks.size() ) );
		}
		const size_t brick = GetBrickIndex( x, y, z );
		if( band[brick] )
		{
			m_brickSlots[brick] = uint32_t( m_bandBricks.size() );
			m_bandBricks.push_back( { x, m_brickSlots[brick] } );
		}
	} );
	m_bandRowOffsets.push_back( uint32_t( m_bandBricks.size() ) );

	const size_t cellCount = m_bandBricks.size() * m_cellsPerBrick;
	m_slotUniform.assign( m_bandBricks.size(), 1 );
	m_cellOccupancy.assign( cellCount, 0 );
	m_cellField.assign( cellCount, std::numeric_limits<float>::quiet_NaN() );
}

void SparseGrid::FillSlot( const Tr2SignedDistanceField& field, const Int3& brick, uint32_t slot, const std::vector<float>& weights )
{
	const auto [bx, by, bz] = brick;
	const float s000 = field.GetValue( bx, by, bz );
	const float s100 = field.GetValue( bx + 1, by, bz );
	const float s010 = field.GetValue( bx, by + 1, bz );
	const float s110 = field.GetValue( bx + 1, by + 1, bz );
	const float s001 = field.GetValue( bx, by, bz + 1 );
	const float s101 = field.GetValue( bx + 1, by, bz + 1 );
	const float s011 = field.GetValue( bx, by + 1, bz + 1 );
	const float s111 = field.GetValue( bx + 1, by + 1, bz + 1 );

	// Lerped hierarchically (z edges, then y faces, then x rows) so a brick costs 4k + 2k^2 + k^3 lerps. GetGradient
	// interpolates the gradients in the same order
	size_t index = size_t( slot ) * m_cellsPerBrick;
	uint8_t anySolid = 0;
	uint8_t allSolid = 1;
	for( int32_t lz = 0; lz < m_scale; ++lz )
	{
		const float tz = weights[lz];
		const float e00 = s000 + ( s001 - s000 ) * tz;
		const float e10 = s100 + ( s101 - s100 ) * tz;
		const float e01 = s010 + ( s011 - s010 ) * tz;
		const float e11 = s110 + ( s111 - s110 ) * tz;
		for( int32_t ly = 0; ly < m_scale; ++ly )
		{
			const float ty = weights[ly];
			const float f0 = e00 + ( e01 - e00 ) * ty;
			const float f1 = e10 + ( e11 - e10 ) * ty;
			for( int32_t lx = 0; lx < m_scale; ++lx, ++index )
			{
				const float value = f0 + ( f1 - f0 ) * weights[lx];
				const uint8_t solid = value <= 0.0 ? 1 : 0;
				m_cellField[index] = value;
				m_cellOccupancy[index] = solid;
				anySolid |= solid;
				allSolid &= solid;
			}
		}
	}
	m_slotUniform[slot] = anySolid == allSolid ? 1 : 0;
}

void SparseGrid::CacheCornerGradients( const Tr2SignedDistanceField& field, const Int3& brick, std::vector<uint8_t>& cached )
{
	for( int32_t corner = 0; corner < 8; ++corner )
	{
		const Int3 offset = GetCornerOffset( corner );
		const Int3 sample = { brick[0] + offset[0], brick[1] + offset[1], brick[2] + offset[2] };
		const size_t index = size_t( sample[0] ) + m_sampleStrides[1] * size_t( sample[1] ) + m_sampleStrides[2] * size_t( sample[2] );
		if( !cached[index] )
		{
			cached[index] = 1;
			m_sampleGradients[index] = field.GetGradient( sample[0], sample[1], sample[2] );
		}
	}
}

int32_t SparseGrid::GetBrickCoord( int32_t cellCoord ) const
{
	// Shifted to non-negative so integer division floors
	return ( cellCoord + m_scale ) / m_scale - 1;
}

size_t SparseGrid::GetBrickIndex( int32_t x, int32_t y, int32_t z ) const
{
	return size_t( x + 1 ) + m_brickStrides[1] * size_t( y + 1 ) + m_brickStrides[2] * size_t( z + 1 );
}

void SparseGrid::Locate( const Int3& cell, size_t& brickIndex, size_t& cellIndex ) const
{
	brickIndex = 0;
	cellIndex = 0;
	for( int axis = 0; axis < 3; ++axis )
	{
		const int32_t b = GetBrickCoord( cell[axis] );
		brickIndex += size_t( b + 1 ) * m_brickStrides[axis];
		cellIndex += size_t( cell[axis] - b * m_scale ) * m_cellStrides[axis];
	}
}

bool SparseGrid::GetUniformOccupancy( size_t brickIndex, uint8_t& occupancy ) const
{
	const uint32_t slot = m_brickSlots[brickIndex];
	if( slot == s_noSlot )
	{
		occupancy = m_brickSolid[brickIndex];
		return true;
	}
	if( !m_slotUniform[slot] )
	{
		return false;
	}
	occupancy = m_cellOccupancy[size_t( slot ) * m_cellsPerBrick];
	return true;
}

SparseGrid::BlockAxes SparseGrid::GetBlockAxes( const Int3& block ) const
{
	BlockAxes axes;
	for( int axis = 0; axis < 3; ++axis )
	{
		const int32_t b = GetBrickCoord( block[axis] );
		const int32_t l = block[axis] - b * m_scale;
		axes.brick[axis][0] = b;
		axes.local[axis][0] = l;
		// The high cell crosses into the next brick when the low cell is the brick's last
		const bool crosses = l + 1 == m_scale;
		axes.brick[axis][1] = crosses ? b + 1 : b;
		axes.local[axis][1] = crosses ? 0 : l + 1;
	}
	return axes;
}

SparseGrid::BlockCells SparseGrid::GetBlock( const Int3& block ) const
{
	return GetBlock( GetBlockAxes( block ) );
}

SparseGrid::BlockCells SparseGrid::GetBlock( const BlockAxes& axes ) const
{
	// Per axis, the brick index and cell index contributions of the block's low and high cells
	std::array<std::array<size_t, 2>, 3> brickOffsets;
	std::array<std::array<size_t, 2>, 3> cellOffsets;
	for( int axis = 0; axis < 3; ++axis )
	{
		for( int side = 0; side < 2; ++side )
		{
			brickOffsets[axis][side] = size_t( axes.brick[axis][side] + 1 ) * m_brickStrides[axis];
			cellOffsets[axis][side] = size_t( axes.local[axis][side] ) * m_cellStrides[axis];
		}
	}
	BlockCells cells;
	for( int32_t corner = 0; corner < 8; ++corner )
	{
		const int32_t cx = corner & 1;
		const int32_t cy = ( corner >> 1 ) & 1;
		const int32_t cz = corner >> 2;
		const size_t brick = brickOffsets[0][cx] + brickOffsets[1][cy] + brickOffsets[2][cz];
		const uint32_t slot = m_brickSlots[brick];
		if( slot == s_noSlot )
		{
			cells.occupancy[corner] = m_brickSolid[brick];
			cells.field[corner] = std::numeric_limits<float>::quiet_NaN();
		}
		else
		{
			const size_t index = size_t( slot ) * m_cellsPerBrick + cellOffsets[0][cx] + cellOffsets[1][cy] + cellOffsets[2][cz];
			cells.occupancy[corner] = m_cellOccupancy[index];
			cells.field[corner] = m_cellField[index];
		}
	}
	return cells;
}

bool SparseGrid::GetGradient( const BlockAxes& axes, int32_t corner, Vector3& gradient ) const
{
	if( m_sampleGradients.empty() )
	{
		return false;
	}
	Int3 brick;
	Int3 local;
	for( int axis = 0; axis < 3; ++axis )
	{
		const int32_t bit = ( corner >> axis ) & 1;
		brick[axis] = axes.brick[axis][bit];
		if( brick[axis] < 0 || brick[axis] >= m_brickDims[axis] )
		{
			return false;
		}
		local[axis] = axes.local[axis][bit];
	}
	if( m_brickSlots[GetBrickIndex( brick[0], brick[1], brick[2] )] == s_noSlot )
	{
		return false;
	}
	// The brick's low corner sample; its other corners are one sample stride away per axis
	const Vector3* g = &m_sampleGradients[size_t( brick[0] ) + m_sampleStrides[1] * size_t( brick[1] ) + m_sampleStrides[2] * size_t( brick[2] )];
	const size_t sy = m_sampleStrides[1];
	const size_t sz = m_sampleStrides[2];
	const float tz = GetLerpWeight( local[2] );
	const Vector3 e00 = g[0] + ( g[sz] - g[0] ) * tz;
	const Vector3 e10 = g[1] + ( g[sz + 1] - g[1] ) * tz;
	const Vector3 e01 = g[sy] + ( g[sy + sz] - g[sy] ) * tz;
	const Vector3 e11 = g[sy + 1] + ( g[sy + sz + 1] - g[sy + 1] ) * tz;
	const float ty = GetLerpWeight( local[1] );
	const Vector3 f0 = e00 + ( e01 - e00 ) * ty;
	const Vector3 f1 = e10 + ( e11 - e10 ) * ty;
	gradient = f0 + ( f1 - f0 ) * GetLerpWeight( local[0] );
	return true;
}

std::pair<const SparseGrid::BandBrick*, const SparseGrid::BandBrick*> SparseGrid::GetBandRow( int32_t y, int32_t z ) const
{
	const size_t row = size_t( y + 1 ) + size_t( m_brickDims[1] + 2 ) * size_t( z + 1 );
	return { m_bandBricks.data() + m_bandRowOffsets[row], m_bandBricks.data() + m_bandRowOffsets[row + 1] };
}
