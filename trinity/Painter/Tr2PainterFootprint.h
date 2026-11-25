// Copyright © 2026 CCP ehf.

#pragma once

#include "Tr2PainterLayout.h"

/**
 * @brief A segment, measured against in object units relative to its start, where float is most precise. Paint
 * depends only on the distance to it, so a hit paints the same whatever direction it came from: a surface the segment
 * lies on gets the footprint a head-on hit would leave.
 */
struct Tr2PainterSegment
{
	// End minus start
	Vector3 direction = Vector3( 0.0f, 0.0f, 0.0f );
	float length2 = 0.0f;

	Tr2PainterSegment() = default;

	explicit Tr2PainterSegment( const Vector3& startToEnd ) :
		direction( startToEnd ),
		length2( Dot( startToEnd, startToEnd ) )
	{
	}

	/**
	 * @brief Squared distance from a point, relative to the segment's start, to the segment. Per texel, so inline.
	 */
	float Distance2( const Vector3& v ) const
	{
		float t = length2 > 1e-18f ? std::min( std::max( Dot( v, direction ) / length2, 0.0f ), 1.0f ) : 0.0f;
		Vector3 offset = v - direction * t;
		return Dot( offset, offset );
	}
};

/**
 * @brief What a segment paints in one brick, before it is combined with what the brick holds.
 */
struct Tr2PainterBrickPaint
{
	// Per layer, what the segment paints in each texel; 0 for nothing
	Tr2PainterTexels texels[Tr2PainterLayout::LAYER_COUNT];
	bool any[Tr2PainterLayout::LAYER_COUNT];
	// The brick's latest alive state; ticks are its high bits
	uint32_t maxState;
};

/**
 * @brief What a segment paints, set up once per segment (Tr2Painter::PrepareFootprint): its brush's settings in object
 * units and ticks, and the box and bricks it reaches. Measuring bricks against it is the painter's per-texel work, and
 * depends on nothing else. Positions are relative to the segment's start.
 */
struct Tr2PainterFootprint
{
	Tr2PainterSegment segment;
	// The painter's origin
	Vector3 origin;
	// The box every painted point lies in
	float lo[3];
	float hi[3];
	// The bricks the box touches, first and last per axis
	uint32_t brickRange[3][2];
	// Every painted point lies within this distance of the segment
	float reach;
	float reach2;

	bool paints[Tr2PainterLayout::LAYER_COUNT];
	float stainRadius;
	Vector4 stainValue;
	int32_t stainAddMask;
	float aliveRadius;
	float aliveFalloff;
	// The brush's entry in the pool's brush table
	uint32_t brushEntry;
	// In ticks since the painter's epoch (meaningful only while painting alive)
	float birthTicks;
	float nowTicks;
	float aliveTicks;

	/**
	 * @brief Measures every texel of a brick within the box against the segment: stain proximity 1 - d / stainRadius
	 * times the stain value, and glow that dies at birth + aliveTime (1 - d / aliveRadius)^aliveFalloff.
	 * @param brickOrigin The brick's first texel, relative to the segment's start.
	 * @return Whether the segment paints any of them.
	 */
	bool Measure( const Vector3& brickOrigin, float texel, Tr2PainterBrickPaint& paint ) const;
};
