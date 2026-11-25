// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterBrush.h"
#include "Curves/Tr2CurveColor.h"

BLUE_DEFINE( Tr2PainterBrush );

const Be::ClassInfo* Tr2PainterBrush::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2PainterBrush, "What a segment painted on a Tr2Painter leaves behind: how far from the segment it paints, alive time and colour, and stain. Lengths are metres, times are seconds" )
		MAP_INTERFACE( Tr2PainterBrush )

		MAP_ATTRIBUTE( "aliveRadius", m_aliveRadius, "Metres from the segment painted into the alive layer", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "aliveFalloff", m_aliveFalloff, "Exponent on the alive weight w = (1 - d / aliveRadius), d being the distance to the segment; 1 is linear", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "aliveTime", m_aliveTime, "Seconds a texel at the footprint centre stays alive", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "aliveColor", m_aliveColor, "Colour over the curve position t in [0, 1]; rgb is emission, alpha is up to the consumer. None fades from white to black", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "aliveIntensity", m_aliveIntensity, "Multiplies the rgb of the alive colour", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "stainRadius", m_stainRadius, "Metres from the segment at which stain proximity (1 - d / stainRadius) reaches 0. Walls thinner than this show stain on both sides", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "stainValue", m_stainValue, "Per-channel stain value at proximity 1 (the shaders decide what the channels mean); 0 leaves a channel untouched", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "stainAddMask", m_stainAddMask, "Bit c set: stain channel c adds and saturates; clear: channel c takes the max", Be::READWRITE | Be::PERSIST )
	EXPOSURE_END()
}
