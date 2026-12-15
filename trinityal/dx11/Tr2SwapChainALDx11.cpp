// Copyright © 2012 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_DIRECTX11

#include "Tr2SwapChainALDx11.h"
#include "Tr2TextureALDx11.h"
#include "Tr2VideoAdapterInfoALDx11.h"
#include "ALLog.h"
#include "Tr2PrimaryRenderContextDx11.h"


namespace
{
const uint32_t DEFAULT_BUFFER_COUNT = 1;

DXGI_FORMAT ToSwapChainFormat( Tr2RenderContextEnum::PixelFormat format )
{
	DXGI_FORMAT out = static_cast<DXGI_FORMAT>( format );
	if( out == DXGI_FORMAT_B8G8R8X8_UNORM || out == DXGI_FORMAT_UNKNOWN )
	{
		return DXGI_FORMAT_B8G8R8A8_UNORM;
	}
	return out;
}
}

namespace TrinityALImpl
{
Tr2SwapChainAL::Tr2SwapChainAL() :
	m_owner( nullptr )
{
	m_backBuffer.m_texture = std::make_shared<TrinityALImpl::Tr2TextureAL>();
}

Tr2SwapChainAL::~Tr2SwapChainAL()
{
	Destroy();
}

// --------------------------------------------------------------------------------------
// Description:
//   Creates swap chain and associated buffers.
// Arguments:
//   windowHandle - Handle to window object (Tr2WindowHandle) for which the swap chain is created
//   renderContext - Primary render context
//   desc - Swap chain parameters
// Return value:
//   HRESULT value
// --------------------------------------------------------------------------------------
ALResult Tr2SwapChainAL::Create( Tr2WindowHandle windowHandle, const Tr2SwapChainDescAL& desc, Tr2PrimaryRenderContextAL& renderContext )
{
	Destroy();

	if( !renderContext.m_d3dDevice11 )
	{
		return E_INVALIDCALL;
	}
	if( !windowHandle )
	{
		return E_INVALIDARG;
	}

	DXGI_SWAP_CHAIN_DESC description = {};
	description.OutputWindow = windowHandle;
	description.BufferCount = desc.bufferCount ? desc.bufferCount : DEFAULT_BUFFER_COUNT;
	description.Windowed = true;
	description.SwapEffect = DXGI_SWAP_EFFECT( desc.swapEffect );
	description.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
	description.SampleDesc.Count = 1;
	description.SampleDesc.Quality = 0;
	description.BufferDesc.Width = desc.width;
	description.BufferDesc.Height = desc.height;
	description.BufferDesc.Format = ToSwapChainFormat( desc.format );
	description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;

	CComPtr<IDXGIDevice> dxgiDevice;
	CR_RETURN_HR( renderContext.m_d3dDevice11->QueryInterface( __uuidof( IDXGIDevice ), (void**)&dxgiDevice ) );

	CComPtr<IDXGIAdapter> dxgiAdapter;
	CR_RETURN_HR( dxgiDevice->GetParent( __uuidof( IDXGIAdapter ), (void**)&dxgiAdapter ) );

	CComPtr<IDXGIFactory> dxgiFactory;
	CR_RETURN_HR( dxgiAdapter->GetParent( __uuidof( IDXGIFactory ), (void**)&dxgiFactory ) );

	CComPtr<IDXGISwapChain> swapChain;
	CR_RETURN_HR( dxgiFactory->CreateSwapChain( renderContext.m_d3dDevice11, &description, &swapChain ) );

	// Disable Windows support for alt-enter fullscreen
	dxgiFactory->MakeWindowAssociation( windowHandle, DXGI_MWA_NO_WINDOW_CHANGES );

	m_owner = &renderContext;
	m_swapChain = swapChain;
	m_desc = desc;
	m_desc.bufferCount = description.BufferCount;
	m_desc.format = Tr2RenderContextEnum::PixelFormat( description.BufferDesc.Format );

	auto hr = AttachBackBuffer();
	if( FAILED( hr ) )
	{
		Destroy();
	}
	return hr;
}

ALResult Tr2SwapChainAL::AttachBackBuffer()
{
	CComPtr<ID3D11Texture2D> backBuffer;
	CR_RETURN_HR( m_swapChain->GetBuffer( 0, __uuidof( ID3D11Texture2D ), (LPVOID*)&backBuffer ) );
	CR_RETURN_HR( m_backBuffer.m_texture->Attach( backBuffer, *m_owner ) );
	m_desc.width = m_backBuffer.GetWidth();
	m_desc.height = m_backBuffer.GetHeight();
	if( !m_name.empty() )
	{
		m_backBuffer.SetName( m_name.c_str() );
	}
	return S_OK;
}

// --------------------------------------------------------------------------------------
// Description:
//   Destroys device resources (swap chain, buffers).
// --------------------------------------------------------------------------------------
void Tr2SwapChainAL::Destroy()
{
	// DXGI requires leaving fullscreen before a swap chain is released
	if( m_swapChain && m_fullscreenOutput )
	{
		m_swapChain->SetFullscreenState( FALSE, nullptr );
	}
	m_fullscreenOutput = nullptr;
	m_swapChain = nullptr;
	m_owner = nullptr;
	m_backBuffer.m_texture->Destroy();
}

// --------------------------------------------------------------------------------------
// Description:
//   Checks if the swap chain was successfully created.
// Return value:
//   true If the swap chain is valid and can be used
//   false Otherwise
// --------------------------------------------------------------------------------------
bool Tr2SwapChainAL::IsValid() const
{
	return m_swapChain != nullptr;
}

ALResult Tr2SwapChainAL::Resize( uint32_t width, uint32_t height, Tr2RenderContextEnum::PixelFormat format )
{
	if( !IsValid() )
	{
		return E_INVALIDCALL;
	}
	if( format != Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN )
	{
		m_desc.format = Tr2RenderContextEnum::PixelFormat( ToSwapChainFormat( format ) );
	}

	m_backBuffer.m_texture->Destroy();

	CR_RETURN_HR( m_swapChain->ResizeBuffers(
		m_desc.bufferCount,
		width,
		height,
		DXGI_FORMAT( m_desc.format ),
		DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH ) );

	return AttachBackBuffer();
}

// --------------------------------------------------------------------------------------
// Description:
//   Records a present of the swap chain back buffer. The present is executed when the
//   primary render context finishes the frame.
// Return value:
//   HRESULT value
// --------------------------------------------------------------------------------------
ALResult Tr2SwapChainAL::Present( Tr2RenderContextEnum::PresentInterval presentInterval, Tr2RenderContextAL& renderContext )
{
	if( !IsValid() )
	{
		return E_INVALIDCALL;
	}
	if( !renderContext.IsValid() )
	{
		return E_INVALIDARG;
	}
	m_owner->ScheduleSwapChainPresentDx11( m_swapChain, m_backBuffer, uint32_t( presentInterval ) );
	return S_OK;
}

ALResult Tr2SwapChainAL::LeaveFullscreen()
{
	if( !IsValid() )
	{
		return E_INVALIDCALL;
	}
	if( !m_fullscreenOutput )
	{
		return S_OK;
	}
	CR_RETURN_HR( m_swapChain->SetFullscreenState( FALSE, nullptr ) );
	m_fullscreenOutput = nullptr;
	// Back buffers follow the window's client area again
	return Resize( 0, 0, Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN );
}

ALResult Tr2SwapChainAL::EnterFullscreen( uint32_t adapter, const Tr2DisplayModeInfo& mode )
{
	if( !IsValid() )
	{
		return E_INVALIDCALL;
	}

	CComPtr<IDXGIOutput> output;
	CComPtr<IDXGIAdapter1> outputAdapter;
	if( FAILED( Tr2VideoAdapterInfo::GetVideoAdapterDX11( adapter, &outputAdapter, &output ) ) || !output )
	{
		return E_INVALIDARG;
	}

	if( !m_owner->m_softwareAdapter )
	{
		// The monitor must be driven by the adapter the device was created on, otherwise the
		// device has to be recreated on the other adapter.
		CComPtr<IDXGIDevice> dxgiDevice;
		CComPtr<IDXGIAdapter> deviceAdapter;
		DXGI_ADAPTER_DESC deviceAdapterDesc;
		DXGI_ADAPTER_DESC1 outputAdapterDesc;
		if( SUCCEEDED( m_owner->m_d3dDevice11->QueryInterface( __uuidof( IDXGIDevice ), (void**)&dxgiDevice ) ) &&
			SUCCEEDED( dxgiDevice->GetAdapter( &deviceAdapter ) ) &&
			SUCCEEDED( deviceAdapter->GetDesc( &deviceAdapterDesc ) ) &&
			SUCCEEDED( outputAdapter->GetDesc1( &outputAdapterDesc ) ) )
		{
			if( memcmp( &deviceAdapterDesc.AdapterLuid, &outputAdapterDesc.AdapterLuid, sizeof( LUID ) ) != 0 )
			{
				CCP_AL_LOGERR( "Tr2SwapChainAL::EnterFullscreen: adapter %u is not the adapter of the device", adapter );
				return E_INVALIDARG;
			}
		}
	}

	if( m_fullscreenOutput && m_fullscreenOutput != output )
	{
		// If we are switching between two monitors in fullscreen mode it seems we first should
		// go windowed and then fullscreen on another monitor, otherwise DXGI behaves funny.
		CR( m_swapChain->SetFullscreenState( FALSE, nullptr ) );
	}

	if( mode.format != Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN )
	{
		m_desc.format = Tr2RenderContextEnum::PixelFormat( ToSwapChainFormat( mode.format ) );
	}

	DXGI_MODE_DESC modeDesc;
	modeDesc.Width = mode.width;
	modeDesc.Height = mode.height;
	// The refresh rate is chosen by DXGI, as it always has been
	modeDesc.RefreshRate.Numerator = modeDesc.RefreshRate.Denominator = 0;
	modeDesc.Format = DXGI_FORMAT( m_desc.format );
	modeDesc.ScanlineOrdering = DXGI_MODE_SCANLINE_ORDER( mode.scanlineOrdering );
	modeDesc.Scaling = DXGI_MODE_SCALING( mode.scaling );

	m_backBuffer.m_texture->Destroy();

	CR( m_swapChain->ResizeBuffers( m_desc.bufferCount, mode.width, mode.height, modeDesc.Format, DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH ) );
	CR( m_swapChain->ResizeTarget( &modeDesc ) );
	auto hr = m_swapChain->SetFullscreenState( TRUE, output );
	if( SUCCEEDED( hr ) )
	{
		m_fullscreenOutput = output;
	}
	else
	{
		CCP_AL_LOGERR( "Tr2SwapChainAL::EnterFullscreen: SetFullscreenState failed (0x%08x)", hr );
		m_fullscreenOutput = nullptr;
	}

	FORWARD_HR( AttachBackBuffer() );
	return hr;
}

bool Tr2SwapChainAL::IsFullscreen() const
{
	return m_fullscreenOutput != nullptr;
}

// --------------------------------------------------------------------------------------
// Description:
//   Returns width of the swap chain back buffer (if swap chain is not valid the result
//   is undefined).
// Return value:
//   Width of the back buffer
// --------------------------------------------------------------------------------------
uint32_t Tr2SwapChainAL::GetWidth() const
{
	return m_desc.width;
}

// --------------------------------------------------------------------------------------
// Description:
//   Returns height of the swap chain back buffer (if swap chain is not valid the result
//   is undefined).
// Return value:
//   Height of the back buffer
// --------------------------------------------------------------------------------------
uint32_t Tr2SwapChainAL::GetHeight() const
{
	return m_desc.height;
}

const Tr2SwapChainDescAL& Tr2SwapChainAL::GetDesc() const
{
	return m_desc;
}

void Tr2SwapChainAL::Describe( Tr2DeviceResourceDescriptionAL& description ) const
{
	description["type"] = "Tr2SwapChainAL";
	description["width"] = std::to_string( m_desc.width );
	description["height"] = std::to_string( m_desc.height );
	description["name"] = m_name;
}

ALResult Tr2SwapChainAL::SetName( const char* name )
{
	if( !m_swapChain )
	{
		return E_INVALIDCALL;
	}
	m_name = name;
	m_backBuffer.SetName( name );
	return m_swapChain->SetPrivateData( WKPDID_D3DDebugObjectName, UINT( strlen( name ) ), name );
}

}
#endif
