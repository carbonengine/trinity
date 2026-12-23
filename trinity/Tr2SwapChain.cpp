// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "Tr2SwapChain.h"
#include "Tr2DepthStencil.h"
#include "Tr2RenderTarget.h"

Tr2SwapChain::Tr2SwapChain( IRoot* lockobj ) :
	m_windowHandle( 0 ),
	m_createDepthStencil( false ),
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
	m_createDepthStencil = true;
	return PrepareResources();
}

bool Tr2SwapChain::ReCreate( Tr2WindowHandle windowHandle, const Tr2SwapChainDescAL& desc )
{
	const bool recreate = windowHandle != m_windowHandle ||
		desc.bufferCount != m_desc.bufferCount ||
		desc.swapEffect != m_desc.swapEffect ||
		desc.allowTearing != m_desc.allowTearing ||
		desc.enableFrameGeneration != m_desc.enableFrameGeneration ||
		m_createDepthStencil;

	m_windowHandle = windowHandle;
	m_desc = desc;
	m_createDepthStencil = false;

	if( !m_swapChain.IsValid() )
	{
		return true;
	}
	if( recreate )
	{
		m_swapChain = Tr2SwapChainAL();
		return PrepareResources();
	}
	CR_RETURN_VAL( HRESULT( m_swapChain.Resize( m_desc.width, m_desc.height, m_desc.format ) ), false );
	return OnSwapChainChanged();
}

bool Tr2SwapChain::EnterFullscreen( uint32_t adapter, const Tr2DisplayModeInfo& mode )
{
	m_fullscreen.enabled = true;
	m_fullscreen.adapter = adapter;
	m_fullscreen.mode = mode;
	if( !m_swapChain.IsValid() )
	{
		return true;
	}
	return OnFullscreenChanged( m_swapChain.EnterFullscreen( adapter, mode ) );
}

bool Tr2SwapChain::LeaveFullscreen()
{
	m_fullscreen.enabled = false;
	if( !m_swapChain.IsValid() )
	{
		return true;
	}
	auto hr = m_swapChain.LeaveFullscreen();
	if( HRESULT( hr ) == E_NOTIMPL )
	{
		return true;
	}
	CR_RETURN_VAL( HRESULT( hr ), false );
	CR_RETURN_VAL( HRESULT( m_swapChain.Resize( m_desc.width, m_desc.height, m_desc.format ) ), false );
	return OnSwapChainChanged();
}

bool Tr2SwapChain::OnFullscreenChanged( ALResult hr )
{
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
	if( s & TRISTORAGE_MANAGEDMEMORY )
	{
		m_swapChain = Tr2SwapChainAL();
	}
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

	if( FAILED( m_swapChain.Create( m_windowHandle, m_desc, GetGlobalTr2DeviceAL() ) ) )
	{
		return false;
	}
	if( m_fullscreen.enabled )
	{
		auto hr = m_swapChain.EnterFullscreen( m_fullscreen.adapter, m_fullscreen.mode );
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
	return Present( m_presentInterval, renderContext );
}

bool Tr2SwapChain::Present( Tr2RenderContextEnum::PresentInterval presentInterval, Tr2RenderContext& renderContext )
{
	return SUCCEEDED( m_swapChain.Present( presentInterval, renderContext ) );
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
