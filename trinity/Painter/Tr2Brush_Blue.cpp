// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2Brush.h"
#include "Curves/Tr2CurveColor.h"

BLUE_DEFINE( Tr2Brush );

const Be::ClassInfo* Tr2Brush::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2Brush, "What a segment painted on an EveChildPainter leaves behind: an impact, drawn until it ends, and a stain, which stays until its time runs out. An impact is a colour or a damage type (brushType), a stain is a type; the material decides what types look like. Lengths are metres, times are seconds" )
		MAP_INTERFACE( Tr2Brush )

		MAP_ATTRIBUTE( "radius", m_radius, "Metres from the segment an impact reaches", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "falloff", m_falloff, "Exponent on an impact's weight (1 - d / radius), d being the distance to the segment; 1 is linear", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "time", m_time, "Seconds an impact lasts; 0 leaves none", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "brushType", m_brushType, "1-255: impacts are that damage type, which the material shades by their age; 0: impacts are color", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "color", m_color, "A colour impact's colour over its life, 0 (painted) to 1 (ended), evaluated every frame. None fades from white to black", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "stainRadius", m_stainRadius, "Metres from the segment a stain reaches", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "stainType", m_stainType, "1-255: the stain's type, which the material shades; 0 leaves no stain", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "stainTime", m_stainTime, "Seconds a stain lasts, at most the pool's maxStainTime; it fades out over the pool's stain fade time before then", Be::READWRITE | Be::PERSIST )
	EXPOSURE_END()
}
