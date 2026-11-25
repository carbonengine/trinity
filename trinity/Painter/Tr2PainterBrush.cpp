// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterBrush.h"
#include "Curves/Tr2CurveColor.h"

Tr2PainterBrush::Tr2PainterBrush( IRoot* )
{
}

bool Tr2PainterBrush::PaintsAlive() const
{
	return m_aliveRadius > 0.0f && m_aliveTime > 0.0f;
}

bool Tr2PainterBrush::PaintsStain() const
{
	if( m_stainRadius <= 0.0f )
	{
		return false;
	}
	return m_stainValue.x > 0.0f || m_stainValue.y > 0.0f || m_stainValue.z > 0.0f || m_stainValue.w > 0.0f;
}

Vector4 Tr2PainterBrush::EvaluateAliveColor( float t ) const
{
	t = std::min( std::max( t, 0.0f ), 1.0f );
	if( !m_aliveColor )
	{
		float v = ( 1.0f - t ) * m_aliveIntensity;
		return Vector4( v, v, v, 1.0f - t );
	}
	Color color = m_aliveColor->GetValue( t );
	return Vector4( color.r * m_aliveIntensity, color.g * m_aliveIntensity, color.b * m_aliveIntensity, color.a );
}
