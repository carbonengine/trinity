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
	Tr2DisplayModeInfo mode;
	/** Number of swap chain buffers; 0 or 1 means the platform's default */
	uint32_t backBufferCount;
	/** Ignored: swap chains have no MSAA */
	uint32_t msaaType;
	/** Ignored: swap chains have no MSAA */
	uint32_t msaaQuality;
	Tr2RenderContextEnum::SwapEffect swapEffect;
	Tr2WindowHandle outputWindow;
	bool windowed;
	bool software;
	Tr2RenderContextEnum::PresentInterval presentInterval;
	bool variableRefreshRateSupported;
};

#endif // TriPresentParameters_H
