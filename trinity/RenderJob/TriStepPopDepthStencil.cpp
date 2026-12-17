// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "TriStepPopDepthStencil.h"
#include "Tr2Renderer.h"


TriStepPopDepthStencil::TriStepPopDepthStencil( IRoot* lockobj )
{
}

TriStepPopDepthStencil::~TriStepPopDepthStencil( void )
{
}

TriStepResult TriStepPopDepthStencil::Execute( Be::Time realTime, Be::Time simTime, Tr2RenderContext& renderContext )
{
	GetEffectStateManager( renderContext ).PopDepthStencilBuffer();
	return RS_OK;
}