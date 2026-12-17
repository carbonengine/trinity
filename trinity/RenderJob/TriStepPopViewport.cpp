// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "TriStepPopViewport.h"
#include "Tr2Renderer.h"

TriStepResult TriStepPopViewport::Execute( Be::Time realTime, Be::Time simTime, Tr2RenderContext& renderContext )
{
	GetEffectStateManager( renderContext ).PopViewport();
	return RS_OK;
}
