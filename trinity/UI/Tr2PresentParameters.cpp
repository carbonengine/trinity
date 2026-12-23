// Copyright © 2013 CCP ehf.

#include "StdAfx.h"
#include "Tr2PresentParameters.h"


Tr2PresentParameters::Tr2PresentParameters( IRoot* lockobj /*= nullptr */ )
{
	backBufferCount = 0;
	outputWindow = 0;
	windowed = false;
	software = false;
	presentInterval = Tr2RenderContextEnum::PRESENT_INTERVAL_ONE;
}
