// Copyright © 2026 CCP ehf.

#pragma once

BLUE_DECLARE( Tr2CurveColor );
BLUE_CLASS_IMPL( Tr2Brush );

/**
 * @brief What a segment painted on an EveChildPainter leaves behind: an impact, drawn until it ends, and a stain, which
 * stays until its time runs out. Lengths are in metres and times in seconds. Any number of painters can share a brush.
 *
 * An impact is either a colour, color over its life, or a damage type (brushType 1-255) that the material shades by
 * the impact's age. A stain is a type (stainType 1-255) that the material shades.
 */
class Tr2Brush : public IRoot
{
public:
	EXPOSE_TO_BLUE();

	Tr2Brush( IRoot* lockobj = nullptr );

	bool LeavesImpact() const;
	bool LeavesStain() const;
	/**
	 * @brief Whether brushType and stainType are types paint can hold, 0 to 255.
	 */
	bool HasValidTypes() const;
	/**
	 * @brief The colour of a colour impact at a point in its life.
	 * @param t 0 when painted, 1 when it ends.
	 * @return color at t; without a curve, white fading linearly to black.
	 */
	Vector4 EvaluateColor( float t ) const;

	// Metres from the segment an impact reaches
	float m_radius = 1.0f;
	// Exponent on an impact's weight (1 - d / radius), d being the distance to the segment
	float m_falloff = 1.0f;
	// Seconds an impact lasts; 0 leaves none
	float m_time = 4.5f;
	// 1-255: impacts are that damage type, which the material shades by their age; 0: impacts are color
	int32_t m_brushType = 0;
	// A colour impact's colour over its life, 0 to 1
	Tr2CurveColorPtr m_color;
	// Metres from the segment a stain reaches
	float m_stainRadius = 2.8f;
	// 1-255: the stain's type, which the material shades; 0 leaves no stain
	int32_t m_stainType = 1;
	// Seconds a stain lasts, at most the pool's maxStainTime
	float m_stainTime = 600.0f;
};

TYPEDEF_BLUECLASS( Tr2Brush );
