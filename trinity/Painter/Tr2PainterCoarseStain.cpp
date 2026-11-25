// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterCoarseStain.h"
#include "Tr2PainterPool.h"
#include "Tr2PainterTable.h"

using namespace Tr2PainterLayout;

Tr2PainterCoarseStain::Tr2PainterCoarseStain( const Tr2PainterGrid& grid, Tr2PainterTable& table ) :
	m_grid( grid ),
	m_table( table )
{
}

Tr2PainterCoarseStain::Block* Tr2PainterCoarseStain::AcquireBlock( uint32_t top )
{
	auto it = m_blocks.find( top );
	if( it != m_blocks.end() )
	{
		return &it->second;
	}
	if( m_table.GetPage( top ) == NO_SLOT )
	{
		return nullptr;
	}
	auto block = Tr2PainterPool::Get().AllocateCoarseBlock();
	if( block == NO_SLOT )
	{
		if( !m_failed )
		{
			CCP_LOGERR( "Tr2Painter: coarseStain is on, but the painter pool has no free coarse block, so stain evicted from this painter's pages without one leaves holes. Raise coarseBlocks with SetCapacities" );
			m_failed = true;
		}
		return nullptr;
	}
	m_failed = false;
	// The block holds the page, so shaders still find the corners once the page's bricks are gone
	m_table.AcquirePage( top );
	m_table.SetCoarseBlock( top, block );
	auto& acquired = m_blocks[top];
	acquired.block = block;
	return &acquired;
}

void Tr2PainterCoarseStain::ReleaseBlock( uint32_t top )
{
	auto it = m_blocks.find( top );
	if( it == m_blocks.end() )
	{
		return;
	}
	Tr2PainterPool::Get().FreeCoarseBlock( it->second.block );
	m_blocks.erase( it );
	m_evicted.ErasePage( top );
	m_table.SetCoarseBlock( top, NO_SLOT );
	m_table.ReleasePage( top );
}

void Tr2PainterCoarseStain::ReleaseAll()
{
	std::vector<uint32_t> tops;
	tops.reserve( m_blocks.size() );
	for( const auto& [top, block] : m_blocks )
	{
		tops.push_back( top );
	}
	for( auto top : tops )
	{
		ReleaseBlock( top );
	}
	m_failed = false;
}

void Tr2PainterCoarseStain::WriteCorners( uint32_t key, const Texels& stain )
{
	auto block = AcquireBlock( m_grid.TopIndex( key ) );
	if( !block )
	{
		return;
	}
	uint32_t b[3];
	m_grid.BrickCoord( key, b );
	for( uint32_t corner = 0; corner < 8; ++corner )
	{
		uint32_t dx = corner & 1;
		uint32_t dy = ( corner >> 1 ) & 1;
		uint32_t dz = ( corner >> 2 ) & 1;
		// The brick's corner texels are the corners neighbouring bricks share
		auto value = stain[TexelIndex( dx * BRICK_SPAN, dy * BRICK_SPAN, dz * BRICK_SPAN )];
		auto& stored = block->corners[CoarseCornerIndex( b[0] % PAGE_BRICKS + dx, b[1] % PAGE_BRICKS + dy, b[2] % PAGE_BRICKS + dz )];
		if( stored != value )
		{
			stored = value;
			block->dirty = true;
		}
	}
}

void Tr2PainterCoarseStain::MarkEvicted( uint32_t key )
{
	auto top = m_grid.TopIndex( key );
	if( m_blocks.count( top ) )
	{
		m_evicted.Insert( top, m_grid.PageLocalIndex( key ) );
	}
}

void Tr2PainterCoarseStain::FillEvicted( uint32_t key, Texels& stain )
{
	auto top = m_grid.TopIndex( key );
	auto local = m_grid.PageLocalIndex( key );
	auto it = m_blocks.find( top );
	if( it == m_blocks.end() || !m_evicted.Contains( top, local ) )
	{
		return;
	}
	m_evicted.Erase( top, local );
	for( uint32_t k = 0; k < BRICK_TEXELS; ++k )
	{
		for( uint32_t j = 0; j < BRICK_TEXELS; ++j )
		{
			for( uint32_t i = 0; i < BRICK_TEXELS; ++i )
			{
				float position[3] = { float( i ), float( j ), float( k ) };
				stain[TexelIndex( i, j, k )] = PackStain( SampleBlock( it->second, key, position ) );
			}
		}
	}
}

bool Tr2PainterCoarseStain::Sample( uint32_t key, const float local[3], Vector4& stain ) const
{
	auto it = m_blocks.find( m_grid.TopIndex( key ) );
	if( it == m_blocks.end() )
	{
		return false;
	}
	stain = SampleBlock( it->second, key, local );
	return true;
}

Vector4 Tr2PainterCoarseStain::SampleBlock( const Block& block, uint32_t key, const float local[3] ) const
{
	uint32_t b[3];
	m_grid.BrickCoord( key, b );
	float fraction[3];
	for( int c = 0; c < 3; ++c )
	{
		fraction[c] = std::min( std::max( local[c] / BRICK_SPAN, 0.0f ), 1.0f );
	}
	float sum[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	for( uint32_t corner = 0; corner < 8; ++corner )
	{
		auto value = block.corners[CoarseCornerIndex( b[0] % PAGE_BRICKS + ( corner & 1 ), b[1] % PAGE_BRICKS + ( ( corner >> 1 ) & 1 ), b[2] % PAGE_BRICKS + ( corner >> 2 ) )];
		float weight = TrilinearWeight( corner, fraction );
		for( uint32_t c = 0; c < 4; ++c )
		{
			sum[c] += weight * float( StainChannel( value, c ) ) / 255.0f;
		}
	}
	return Vector4( sum[0], sum[1], sum[2], sum[3] );
}

void Tr2PainterCoarseStain::ClearBox( const float lo[3], const float hi[3], float tolerance )
{
	float span = m_grid.GetBrickSpan();
	std::vector<uint32_t> emptied;
	for( auto& [top, block] : m_blocks )
	{
		uint32_t t[3];
		m_grid.TopCoord( top, t );
		// Corner i of a block's axis is texel BRICK_SPAN ( PAGE_BRICKS t + i ), i.e. its distance in bricks from the
		// page's origin
		uint32_t range[3][2];
		bool inBox = true;
		for( int c = 0; c < 3 && inBox; ++c )
		{
			float pageOrigin = float( PAGE_BRICKS * t[c] );
			inBox = IndexRange( ( lo[c] - m_grid.origin[c] ) / span - pageOrigin, ( hi[c] - m_grid.origin[c] ) / span - pageOrigin, tolerance, COARSE_CORNERS - 1, range[c] );
		}
		if( !inBox )
		{
			continue;
		}
		for( uint32_t k = range[2][0]; k <= range[2][1]; ++k )
		{
			for( uint32_t j = range[1][0]; j <= range[1][1]; ++j )
			{
				for( uint32_t i = range[0][0]; i <= range[0][1]; ++i )
				{
					auto& corner = block.corners[CoarseCornerIndex( i, j, k )];
					if( corner != 0 )
					{
						corner = 0;
						block.dirty = true;
					}
				}
			}
		}
		if( std::all_of( block.corners.begin(), block.corners.end(), []( uint32_t corner ) { return corner == 0; } ) )
		{
			emptied.push_back( top );
		}
	}
	for( auto top : emptied )
	{
		ReleaseBlock( top );
	}
}

void Tr2PainterCoarseStain::Upload()
{
	if( m_blocks.empty() )
	{
		return;
	}
	auto& pool = Tr2PainterPool::Get();
	for( auto& [top, block] : m_blocks )
	{
		if( block.dirty )
		{
			block.dirty = false;
			pool.UploadCoarseBlock( block.block, block.corners.data() );
		}
	}
}

void Tr2PainterCoarseStain::MarkDirty()
{
	for( auto& [top, block] : m_blocks )
	{
		block.dirty = true;
	}
}

uint32_t Tr2PainterCoarseStain::GetBlockCount() const
{
	return uint32_t( m_blocks.size() );
}

const Tr2PainterBrickSet& Tr2PainterCoarseStain::GetEvicted() const
{
	return m_evicted;
}
