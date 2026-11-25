// Copyright © 2026 CCP ehf.

#pragma once

BLUE_DECLARE( Tr2CurveColor );
BLUE_CLASS_IMPL( Tr2PainterBrush );

/**
 * @brief A reusable description of what a segment painted on a Tr2Painter leaves behind: how far from the segment it
 * paints, how long the marks stay alive, how their colour changes while alive, and what stain they leave.
 * Lengths are in metres and times in seconds. Any number of painters can share one brush.
 */
class Tr2PainterBrush : public IRoot
{
public:
	EXPOSE_TO_BLUE();

	Tr2PainterBrush( IRoot* lockobj = nullptr );

	/**
	 * @brief Returns whether segments painted with this brush write to the alive layer.
	 */
	bool PaintsAlive() const;

	/**
	 * @brief Returns whether segments painted with this brush write to the stain layer.
	 */
	bool PaintsStain() const;

	/**
	 * @brief Evaluates the alive colour at a curve position.
	 * @param t Curve position in [0, 1]: 0 when a texel is painted at full weight, 1 when it dies.
	 * @return rgb is the emission, already multiplied by the intensity; alpha is passed through.
	 * Without a colour curve, the colour fades linearly from white to black.
	 */
	Vector4 EvaluateAliveColor( float t ) const;

	// Metres from the segment painted into the alive layer
	float m_aliveRadius = 1.0f;
	// Exponent on the alive weight w = (1 - d / aliveRadius)
	float m_aliveFalloff = 1.0f;
	// Seconds a texel at the footprint centre stays alive
	float m_aliveTime = 4.5f;
	// Colour over the curve position t in [0, 1]
	Tr2CurveColorPtr m_aliveColor;
	// Multiplies the rgb of the alive colour
	float m_aliveIntensity = 1.0f;
	// Metres from the segment at which stain proximity reaches 0
	float m_stainRadius = 2.8f;
	// Per-channel stain value at proximity 1 (the shaders decide what the channels mean); 0 leaves a channel untouched
	Vector4 m_stainValue = Vector4( 1.0f, 0.0f, 0.0f, 0.0f );
	// Bit c set: stain channel c adds and saturates; clear: channel c takes the max
	int32_t m_stainAddMask = 0;
};

TYPEDEF_BLUECLASS( Tr2PainterBrush );
BLUE_DECLARE_VECTOR( Tr2PainterBrush );
