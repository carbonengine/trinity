// Copyright © 2023 CCP ehf.

#pragma once

#ifndef Tr2SwapChain_h
#define Tr2SwapChain_h


#include "Tr2DeviceResource.h"

BLUE_DECLARE( Tr2RenderTarget );
BLUE_DECLARE( Tr2DepthStencil );

BLUE_DECLARE( Tr2SwapChain );

BLUE_CLASS( Tr2SwapChain ) : public IRoot,
					 public Tr2DeviceResource
{
public:
	EXPOSE_TO_BLUE();

	Tr2SwapChain( IRoot* lockobj = NULL );

	bool CreateForWindow( size_t windowHandle );
	/** Sets the window and creation parameters. The AL swap chain is (re)created when resources are prepared;
		if it already exists it is resized to the new parameters. */
	bool Create( Tr2WindowHandle windowHandle, const Tr2SwapChainDescAL& desc, bool createDepthStencil );
	/** Requests exclusive fullscreen (DX11 only) on the given adapter's monitor with the given mode.
		If the AL swap chain doesn't exist yet, it enters fullscreen when it is created. */
	bool EnterFullscreen( uint32_t adapter, const Tr2DisplayModeInfo& mode );
	/** Requests windowed mode */
	bool LeaveFullscreen();
	bool IsFullscreen() const;

	/** Records a present of the back buffer, executed when the render context ends the frame */
	bool Present( Tr2RenderContext& renderContext );
	bool Present( Tr2RenderContextEnum::PresentInterval presentInterval, Tr2RenderContext& renderContext );

	int GetWidth() const;
	int GetHeight() const;
	Tr2RenderContextEnum::PixelFormat GetFormat() const;

	const Tr2SwapChainAL& GetSwapChainAL() const
	{
		return m_swapChain;
	}
	Tr2RenderTarget* GetBackBuffer() const
	{
		return m_backBuffer;
	}

	/////////////////////////////////////////////////////////////////////////////
	// ITriDeviceResource
	void ReleaseResources( TriStorage s );

private:
	bool OnPrepareResources();
	bool OnSwapChainChanged();
	bool OnFullscreenChanged( ALResult hr );
	/** Whether the AL swap chain's size or format differs from m_desc */
	bool IsResizeNeeded() const;

	Tr2WindowHandle m_windowHandle;
	Tr2SwapChainDescAL m_desc;
	bool m_createDepthStencil;
	Tr2RenderContextEnum::PresentInterval m_presentInterval;

	struct FullscreenRequest
	{
		bool enabled = false;
		uint32_t adapter = 0;
		Tr2DisplayModeInfo mode = {};
	} m_fullscreen;

	Tr2SwapChainAL m_swapChain;
	Tr2RenderTargetPtr m_backBuffer;
	Tr2DepthStencilPtr m_depthStencil;
};

TYPEDEF_BLUECLASS( Tr2SwapChain );

#endif //Tr2SwapChain_h
