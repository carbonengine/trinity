// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "Tr2SwapChain.h"
#include "Tr2DepthStencil.h"
#include "Tr2RenderTarget.h"

Tr2SwapChain::Tr2SwapChain( IRoot* lockobj ) :
	m_windowHandle( 0 ),
	m_createDepthStencil( true ),
	m_presentInterval( Tr2RenderContextEnum::PRESENT_INTERVAL_IMMEDIATE )
{
}

bool Tr2SwapChain::CreateForWindow( size_t windowHandle )
{
#if __APPLE__
	void* windowHandleAsPtr = (void*)windowHandle;
	m_windowHandle = (__bridge Tr2WindowHandle)windowHandleAsPtr;
#else
	m_windowHandle = (Tr2WindowHandle)windowHandle;
#endif
	m_swapChain = Tr2SwapChainAL();
	return PrepareResources();
}

bool Tr2SwapChain::Configure( Tr2WindowHandle windowHandle, const Tr2SwapChainDescAL& desc, bool createDepthStencil )
{
	const bool recreate = windowHandle != m_windowHandle ||
		desc.bufferCount != m_desc.bufferCount ||
		desc.swapEffect != m_desc.swapEffect ||
		desc.allowTearing != m_desc.allowTearing ||
		desc.enableFrameGeneration != m_desc.enableFrameGeneration ||
		createDepthStencil != m_createDepthStencil;

	m_windowHandle = windowHandle;
	m_desc = desc;
	m_createDepthStencil = createDepthStencil;

	if( !m_swapChain.IsValid() )
	{
		return true;
	}
	if( recreate )
	{
		m_swapChain = Tr2SwapChainAL();
		return PrepareResources();
	}
	if( m_desc.width != m_swapChain.GetWidth() || m_desc.height != m_swapChain.GetHeight() || ( m_desc.format != Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN && m_desc.format != m_swapChain.GetFormat() ) )
	{
		CR_RETURN_VAL( HRESULT( m_swapChain.Resize( m_desc.width, m_desc.height, m_desc.format ) ), false );
		return OnSwapChainChanged();
	}
	return true;
}

bool Tr2SwapChain::SetFullscreen( bool fullscreen, uint32_t adapter, const Tr2DisplayModeInfo& mode )
{
	m_fullscreen.fullscreen = fullscreen;
	m_fullscreen.adapter = adapter;
	m_fullscreen.mode = mode;
	if( !m_swapChain.IsValid() )
	{
		return true;
	}
	auto hr = m_swapChain.SetFullscreen( fullscreen, adapter, mode );
	if( HRESULT( hr ) == E_NOTIMPL )
	{
		return true;
	}
	if( FAILED( hr ) )
	{
		return false;
	}
	return OnSwapChainChanged();
}

bool Tr2SwapChain::IsFullscreen() const
{
	return m_swapChain.IsFullscreen();
}

void Tr2SwapChain::ReleaseResources( TriStorage s )
{
	m_swapChain = Tr2SwapChainAL();
}

bool Tr2SwapChain::OnPrepareResources()
{
	if( m_swapChain.IsValid() )
	{
		return true;
	}
	if( !m_windowHandle )
	{
		return false;
	}

	USE_MAIN_THREAD_RENDER_CONTEXT();
	if( FAILED( m_swapChain.Create( m_windowHandle, renderContext, m_desc ) ) )
	{
		return false;
	}
	if( m_fullscreen.fullscreen )
	{
		auto hr = m_swapChain.SetFullscreen( true, m_fullscreen.adapter, m_fullscreen.mode );
		if( FAILED( hr ) && HRESULT( hr ) != E_NOTIMPL )
		{
			CCP_LOGERR( "Tr2SwapChain: failed to switch to fullscreen" );
		}
	}
	return OnSwapChainChanged();
}

bool Tr2SwapChain::OnSwapChainChanged()
{
	if( m_createDepthStencil )
	{
		if( !m_depthStencil )
		{
			m_depthStencil.Attach( new OTr2DepthStencil );
		}
		CR_RETURN_VAL( HRESULT( m_depthStencil->Create( m_swapChain.GetWidth(), m_swapChain.GetHeight(), Tr2RenderContextEnum::DSFMT_D24S8, 0, 0 ) ), false );
	}
	else
	{
		m_depthStencil = Tr2DepthStencilPtr();
	}
	if( !m_backBuffer )
	{
		m_backBuffer.CreateInstance();
		m_backBuffer->SetName( "swapchain backbuffer" );
	}
	m_backBuffer->Attach( m_swapChain.GetBackBuffer(), this );
	return true;
}

bool Tr2SwapChain::Present( Tr2RenderContext& renderContext )
{
	return Present( renderContext, m_presentInterval );
}

bool Tr2SwapChain::Present( Tr2RenderContext& renderContext, Tr2RenderContextEnum::PresentInterval presentInterval )
{
	return SUCCEEDED( m_swapChain.Present( renderContext, presentInterval ) );
}

int Tr2SwapChain::GetWidth() const
{
	return m_swapChain.GetWidth();
}

int Tr2SwapChain::GetHeight() const
{
	return m_swapChain.GetHeight();
}

Tr2RenderContextEnum::PixelFormat Tr2SwapChain::GetFormat() const
{
	return m_swapChain.GetFormat();
}
