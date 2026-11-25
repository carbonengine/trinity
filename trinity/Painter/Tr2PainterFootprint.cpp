// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterFootprint.h"

using namespace Tr2PainterLayout;

// Spatial maths is in float, as the inputs are and as shaders sample. Per texel, times are float ticks since the
// painter's epoch, which float holds to the tick.

namespace
{
float Saturate( float v )
{
	return std::min( std::max( v, 0.0f ), 1.0f );
}

/**
 * @brief Packs a death time in ticks since the epoch, rounded up to a whole tick so that a texel alive now still is
 * after quantizing, with a brush table entry.
 */
uint32_t ToAliveState( float deathTicks, uint32_t brush )
{
	float ticks = std::ceil( deathTicks );
	uint32_t clamped = ticks < 1.0f ? 1u : ( ticks >= float( ALIVE_MAX_TICKS ) ? ALIVE_MAX_TICKS : uint32_t( ticks ) );
	return PackAliveState( clamped, brush );
}
}

bool Tr2PainterFootprint::Measure( const Vector3& brickOrigin, float texel, Tr2PainterBrickPaint& paint ) const
{
	// The brick's texels inside the box
	uint32_t range[3][2];
	for( int c = 0; c < 3; ++c )
	{
		if( !IndexRange( ( lo[c] - brickOrigin[c] ) / texel, ( hi[c] - brickOrigin[c] ) / texel, 0.0f, BRICK_SPAN, range[c] ) )
		{
			return false;
		}
	}
	for( uint32_t layer = 0; layer < LAYER_COUNT; ++layer )
	{
		paint.texels[layer].fill( 0 );
		paint.any[layer] = false;
	}
	paint.maxState = 0;

	for( uint32_t k = range[2][0]; k <= range[2][1]; ++k )
	{
		for( uint32_t j = range[1][0]; j <= range[1][1]; ++j )
		{
			for( uint32_t i = range[0][0]; i <= range[0][1]; ++i )
			{
				Vector3 position = brickOrigin + Vector3( float( i ), float( j ), float( k ) ) * texel;
				float distance2 = segment.Distance2( position );
				if( distance2 >= reach2 )
				{
					continue;
				}
				float distance = std::sqrt( distance2 );
				uint32_t index = TexelIndex( i, j, k );
				if( paints[STAIN] && distance < stainRadius )
				{
					float proximity = 1.0f - distance / stainRadius;
					uint32_t packed = 0;
					for( int32_t c = 0; c < 4; ++c )
					{
						packed |= StainUnorm8( stainValue[c] * proximity ) << ( 8 * c );
					}
					if( packed != 0 )
					{
						paint.texels[STAIN][index] = packed;
						paint.any[STAIN] = true;
					}
				}
				if( paints[ALIVE] && distance < aliveRadius )
				{
					float weight = std::pow( 1.0f - distance / aliveRadius, aliveFalloff );
					float deathTicks = birthTicks + aliveTicks * Saturate( weight );
					if( weight > 0.0f && deathTicks > nowTicks )
					{
						uint32_t state = ToAliveState( deathTicks, brushEntry );
						paint.texels[ALIVE][index] = state;
						paint.maxState = std::max( paint.maxState, state );
						paint.any[ALIVE] = true;
					}
				}
			}
		}
	}
	return paint.any[STAIN] || paint.any[ALIVE];
}
