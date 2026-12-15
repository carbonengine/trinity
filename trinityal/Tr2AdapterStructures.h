// Copyright © 2023 CCP ehf.

#pragma once
#ifndef Tr2AdapterStructures_H
#define Tr2AdapterStructures_H

#include "Tr2RenderContextEnum.h"

struct AdapterGuid
{
	uint32_t data1;
	uint16_t data2;
	uint16_t data3;
	uint8_t data4[8];
};

struct Tr2DisplayModeInfo
{
	uint32_t width;
	uint32_t height;
	uint32_t refreshRateNumerator;
	uint32_t refreshRateDenominator;
	Tr2RenderContextEnum::PixelFormat format;
	Tr2RenderContextEnum::ScanlineOrdering scanlineOrdering;
	Tr2RenderContextEnum::DisplayScaling scaling;
};

struct Tr2VideoDriverInfo
{
	int64_t driverVersion;
	std::string driverVersionString;
	std::string driverVendor;
	std::string driverDate;
	bool isOptimus;
	bool isAmdDynamicSwitchable;
};

struct Tr2AdapterInfo
{
	std::string driver;
	std::wstring description;
	std::string deviceName;
	int64_t driverVersion;
	uint32_t vendorID;
	uint32_t deviceID;
	uint32_t subSystemID;
	uint32_t revision;
	AdapterGuid deviceIdentifier;
	uint8_t luid[8];
};

/** Creation parameters of the device (Tr2PrimaryRenderContextAL::CreateDevice) */
struct Tr2DeviceDescAL
{
	/** Use a software rasterizer (WARP) */
	bool software = false;
	/** Number of frames the CPU can record ahead of the GPU, clamped to [1, 3];
		0 means the backend's default (DX12: 3, Metal: 2) */
	uint32_t maxFramesInFlight = 0;
};

/** Creation parameters of a Tr2SwapChainAL */
struct Tr2SwapChainDescAL
{
	/** Back buffer width; 0 uses the width of the window's client area */
	uint32_t width = 0;
	/** Back buffer height; 0 uses the height of the window's client area */
	uint32_t height = 0;
	/** Back buffer format; PIXEL_FORMAT_UNKNOWN means B8G8R8A8_UNORM */
	Tr2RenderContextEnum::PixelFormat format = Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN;
	/** Number of back buffers; 0 means the backend's default (DX11: 1, DX12: 3) */
	uint32_t bufferCount = 0;
	/** Swap effect, only used by DX11 */
	Tr2RenderContextEnum::SwapEffect swapEffect = Tr2RenderContextEnum::SWAP_EFFECT_DISCARD;
	/** Allow tearing when presenting with PRESENT_INTERVAL_IMMEDIATE, if the device supports it */
	bool allowTearing = false;
	/** This swap chain receives the upscaler's swap chain integration (frame generation).
		At most one live swap chain can have this set. */
	bool enableFrameGeneration = false;
};

struct Tr2PresentParametersAL
{
	Tr2DisplayModeInfo mode;
	uint32_t backBufferCount;
	uint32_t msaaType;
	uint32_t msaaQuality;
	Tr2RenderContextEnum::SwapEffect swapEffect;
	Tr2WindowHandle outputWindow;
	bool windowed;
	bool software;
	Tr2RenderContextEnum::PresentInterval presentInterval;
	bool variableRefreshRateSupported;
};

#endif // Tr2AdapterStructures_H