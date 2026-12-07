// Copyright © 2026 CCP ehf.

#pragma once

BLUE_CLASS_IMPL( Tr2BrushStroke );

/**
 * @brief The beam a Tr2Brush paints with, which moves from a start ray to an end ray during the stroke. Each ray is a
 * position and a direction, which needn't be normalized; a beam that doesn't move has the same start and end.
 * Tr2PainterPool::PaintRay takes it in world space, Tr2Painter::PaintLocalRay in the owner's object space.
 */
class Tr2BrushStroke : public IRoot
{
public:
	EXPOSE_TO_BLUE();

	Tr2BrushStroke( IRoot* lockobj = nullptr );

	/**
	 * @brief Whether the positions are finite and the directions finite and not zero.
	 */
	bool IsValid() const;

	Vector3 m_startPosition = Vector3( 0.0f, 0.0f, 0.0f );
	Vector3 m_startDirection = Vector3( 0.0f, 0.0f, 0.0f );
	Vector3 m_endPosition = Vector3( 0.0f, 0.0f, 0.0f );
	Vector3 m_endDirection = Vector3( 0.0f, 0.0f, 0.0f );
};

TYPEDEF_BLUECLASS( Tr2BrushStroke );
