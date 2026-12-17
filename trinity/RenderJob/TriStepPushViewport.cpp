// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "TriStepPushViewport.h"
#include "Tr2Renderer.h"

TriStepResult TriStepPushViewport::Execute( Be::Time realTime, Be::Time simTime, Tr2RenderContext& renderContext )
{
	GetEffectStateManager( renderContext ).PushViewport();
	return RS_OK;
}
