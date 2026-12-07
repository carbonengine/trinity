// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2BrushStroke.h"
#include "include/TriMath.h"

namespace
{
// Finite and not zero, with a squared length a float holds, so it can be normalized
bool IsDirection( const Vector3& v )
{
	float length2 = LengthSq( v );
	return length2 > 0.0f && std::isfinite( length2 );
}
}

Tr2BrushStroke::Tr2BrushStroke( IRoot* )
{
}

bool Tr2BrushStroke::IsValid() const
{
	return IsFinite( m_startPosition ) && IsFinite( m_endPosition ) && IsDirection( m_startDirection ) && IsDirection( m_endDirection );
}
