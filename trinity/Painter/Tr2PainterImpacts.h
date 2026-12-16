// Copyright © 2026 CCP ehf.

#pragma once

#include "Painter/Tr2Brush.h"
#include "Painter/Tr2PainterPool.h"

/**
 * @brief A Tr2Painter's impacts: each kept until it ends, and packed every frame for the shaders to draw, followed by a
 * cell grid over the painter's bounds (Tr2PainterLayout::ImpactGrid) so a pixel tests only the impacts near it.
 *
 * An impact of the same brush as the latest merges into it, so a beam held on a spot or dragged across the object stays
 * a few impacts rather than one a frame:
 * - Both its ends within 3% of a radius of the latest impact: the latest is painted again, and takes the later
 *   birth.
 * - It starts where the latest ends, the distances of the joints dropped so far from the line as it was then sum to at
 *   most 3% of a radius, and it was painted within 0.2 s of the latest's birth: the latest reaches its end. No part of
 *   it is then more than 0.2 s off in age.
 */
class Tr2PainterImpacts
{
public:
	struct Impact
	{
		Vector3 p0 = Vector3( 0.0f, 0.0f, 0.0f );
		Vector3 p1 = Vector3( 0.0f, 0.0f, 0.0f );
		// In object units
		float radius = 0.0f;
		float falloff = 0.0f;
		uint32_t type = 0;
		double birth = 0.0;
		double end = 0.0;
		// Summed distances of the joints merging dropped, each from the line it made: bounds how far the line has drifted
		float bend = 0.0f;
		// For a color impact's color, which follows the brush's curve as it is now
		Tr2BrushPtr brush;
	};

	/**
	 * @brief Keeps an impact, merged into the latest where it can be.
	 */
	void Add( const Impact& impact );
	/**
	 * @brief Forgets the impacts that have ended.
	 */
	void Expire( double now );
	void ShiftTimes( double shift );
	void Clear();
	uint32_t GetCount() const;
	/**
	 * @brief How many impacts Pack draws when they fit: the newest, up to a limit.
	 */
	uint32_t GetCountToDraw() const;
	/**
	 * @brief Appends the newest impacts that fit with their cell grid, oldest first, then the grid.
	 * @param origin, extent The box the grid covers, in object units: the painter's bounds.
	 * @param room Most words to append.
	 * @return How many impacts it appended; none when not even one fits.
	 */
	uint32_t Pack( double now, const Vector3& origin, const Vector3& extent, uint32_t room, std::vector<uint32_t>& words ) const;

private:
	bool Merge( const Impact& impact );

	std::vector<Impact> m_impacts;
};
