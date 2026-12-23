// Copyright © 2023 CCP ehf.

#pragma once


#include "../Tr2DeviceResourceAL.h"
#include "../ALResult.h"
#include "../Tr2AdapterStructures.h"

class Tr2DeviceAL;
class Tr2RenderContextAL;
class Tr2TextureAL;
namespace TrinityALImpl
{
class Tr2SwapChainAL;
}


class Tr2SwapChainAL
{
public:
	Tr2SwapChainAL();

	/** Creates a swap chain for a window with default parameters (window size, B8G8R8A8_UNORM). */
	ALResult Create( Tr2WindowHandle windowHandle, Tr2DeviceAL& renderContext );
	/** Creates a swap chain for a window. */
	ALResult Create( Tr2WindowHandle windowHandle, const Tr2SwapChainDescAL& desc, Tr2DeviceAL& renderContext );

	/** Resizes the back buffers. A width or height of 0 uses the window's client area size.
		PIXEL_FORMAT_UNKNOWN keeps the current format. */
	ALResult Resize( uint32_t width, uint32_t height, Tr2RenderContextEnum::PixelFormat format = Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN );

	/** Records a present of the back buffer. Presents are executed when the device ends the frame. */
	ALResult Present( Tr2RenderContextAL& renderContext );
	ALResult Present( Tr2RenderContextEnum::PresentInterval presentInterval, Tr2RenderContextAL& renderContext );

	/** Switches to exclusive fullscreen mode. Only supported on DX11, other platforms return E_NOTIMPL.
		adapter identifies the monitor (the same index as used for creating the device),
		mode is the display mode to switch to. */
	ALResult EnterFullscreen( uint32_t adapter, const Tr2DisplayModeInfo& mode );
	/** Leaves exclusive fullscreen mode; the back buffers follow the window's client area again.
		Only supported on DX11, other platforms return E_NOTIMPL. */
	ALResult LeaveFullscreen();
	bool IsFullscreen() const;

	bool IsValid() const;
	Tr2TextureAL GetBackBuffer() const;
	uint32_t GetWidth() const;
	uint32_t GetHeight() const;
	Tr2RenderContextEnum::PixelFormat GetFormat() const;
	const Tr2SwapChainDescAL& GetDesc() const;

	bool operator==( const Tr2SwapChainAL& other ) const;

	Tr2ALMemoryType GetMemoryClass() const;

	ALResult SetName( const char* name );

	TrinityALImpl::Tr2SwapChainAL* TrinityALImpl_GetObject() const;

private:
	std::shared_ptr<TrinityALImpl::Tr2SwapChainAL> m_swapChain;
	friend class Tr2RenderContextAL;
};
