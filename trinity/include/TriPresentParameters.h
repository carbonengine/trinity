// Copyright © 2026 CCP ehf.

#pragma once
#ifndef TriPresentParameters_H
#define TriPresentParameters_H

// --------------------------------------------------------------------------------------
// Description:
//   Settings of the device window: display mode, fullscreen and presentation. TriDevice
//   creates its main swap chain (TriDevice.mainSwapChain) from these.
// --------------------------------------------------------------------------------------
struct TriPresentParameters
{
	Tr2DisplayModeInfo mode = {};
	/** Number of swap chain buffers; 0 or 1 means the platform's default */
	uint32_t backBufferCount = 0;
	Tr2WindowHandle outputWindow = {};
	bool windowed = true;
	bool software = false;
	Tr2RenderContextEnum::PresentInterval presentInterval = {};
	bool variableRefreshRateSupported = false;
};

#endif // TriPresentParameters_H
