// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2BrushStroke.h"

BLUE_DEFINE( Tr2BrushStroke );

const Be::ClassInfo* Tr2BrushStroke::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2BrushStroke, "The beam a Tr2Brush paints with, which moves from a start ray to an end ray during the stroke. Each ray is a position and a direction, which needn't be normalized; a beam that doesn't move has the same start and end. The pool's PaintRay takes it in world space, a painter's PaintLocalRay in its owner's object space. The directions default to zero, which paint calls refuse: set them" )
		MAP_INTERFACE( Tr2BrushStroke )

		MAP_ATTRIBUTE( "startPosition", m_startPosition, "Where the beam starts at the start of the stroke", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "startDirection", m_startDirection, "The beam's direction at the start of the stroke; needn't be normalized", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "endPosition", m_endPosition, "Where the beam starts at the end of the stroke; startPosition for a beam that doesn't move", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "endDirection", m_endDirection, "The beam's direction at the end of the stroke; startDirection for a beam that doesn't move", Be::READWRITE | Be::PERSIST )
	EXPOSURE_END()
}
