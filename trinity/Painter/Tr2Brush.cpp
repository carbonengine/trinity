// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2Brush.h"
#include "Curves/Tr2CurveColor.h"

Tr2Brush::Tr2Brush( IRoot* )
{
}

bool Tr2Brush::LeavesImpact() const
{
	return m_radius > 0.0f && m_time > 0.0f;
}

bool Tr2Brush::LeavesStain() const
{
	return m_stainRadius > 0.0f && m_stainTime > 0.0f && m_stainType != 0;
}

bool Tr2Brush::HasValidTypes() const
{
	return m_brushType >= 0 && m_brushType <= 255 && m_stainType >= 0 && m_stainType <= 255;
}

Vector4 Tr2Brush::EvaluateColor( float t ) const
{
	t = std::min( std::max( t, 0.0f ), 1.0f );
	if( !m_color )
	{
		return Vector4( 1.0f - t, 1.0f - t, 1.0f - t, 1.0f - t );
	}
	Color color = m_color->GetValue( t );
	return Vector4( color.r, color.g, color.b, color.a );
}
