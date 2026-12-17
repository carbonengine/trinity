// Copyright © 2019 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_DIRECTX12

#include "Tr2SwapChainALDx12.h"
#include "Tr2TextureALDx12.h"
#include "Tr2PrimaryRenderContextDx12.h"
#include "Utilities.h"
#include "ALLog.h"


extern bool g_requestDeviceDebugLayer;

using namespace Tr2RenderContextEnum;

namespace Tr2SwapChainUtils
{

DXGI_FORMAT SafeConvertD3DBackBufferFormat( Tr2RenderContextEnum::PixelFormat bbFormat )
{
	DXGI_FORMAT out = static_cast<DXGI_FORMAT>( bbFormat );
	if( out == DXGI_FORMAT_B8G8R8X8_UNORM )
	{
		return DXGI_FORMAT_B8G8R8A8_UNORM;
	}
	if( out == Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN )
	{
		return DXGI_FORMAT_B8G8R8A8_UNORM;
	}
	return out;
}

ALResult CreateSwapChain(
	CComPtr<IDXGISwapChain4>& swapChain,
	Tr2WindowHandle window,
	const Tr2SwapChainDescAL& desc,
	ID3D12CommandQueue* commandQueue,
	IDXGIOutput* output,
	Tr2PrimaryRenderContextAL& renderContext )
{
	CComPtr<IDXGIFactory4> factory;

	UINT createFactoryFlags = 0;
	if( g_requestDeviceDebugLayer )
	{
		createFactoryFlags = DXGI_CREATE_FACTORY_DEBUG;
	}

	CR_RETURN_HR( renderContext.CreateFactory2( createFactoryFlags, factory, desc.enableFrameGeneration ) );

	DXGI_SWAP_CHAIN_DESC1 swapChainDesc = {};
	swapChainDesc.Width = desc.width;
	swapChainDesc.Height = desc.height;
	swapChainDesc.Format = SafeConvertD3DBackBufferFormat( desc.format );
	swapChainDesc.Stereo = FALSE;
	swapChainDesc.SampleDesc.Count = 1;
	swapChainDesc.SampleDesc.Quality = 0;
	swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	swapChainDesc.BufferCount = desc.bufferCount;
	swapChainDesc.Scaling = DXGI_SCALING_STRETCH;
	swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	swapChainDesc.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;
	swapChainDesc.Flags = 0;

	if( desc.allowTearing )
	{
		swapChainDesc.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
	}

	CR_RETURN_HR( renderContext.CreateSwapChainForHwnd( factory, commandQueue, window, &swapChainDesc, nullptr, output, swapChain, desc.enableFrameGeneration ) );

	CR_RETURN_HR( factory->MakeWindowAssociation( window, DXGI_MWA_NO_ALT_ENTER ) );
	return S_OK;
}
}

namespace TrinityALImpl
{

Tr2SwapChainAL::Tr2SwapChainAL() :
	m_owner( nullptr ),
	m_swapChainFlags( 0 )
{
	m_backBuffer.m_texture = std::make_shared<TrinityALImpl::Tr2TextureAL>();
}

Tr2SwapChainAL::~Tr2SwapChainAL()
{
	Destroy();
}

ALResult Tr2SwapChainAL::Create( Tr2WindowHandle windowHandle, const Tr2SwapChainDescAL& desc, Tr2PrimaryRenderContextAL& renderContext )
{
	Destroy();
	if( !renderContext.IsValid() )
	{
		return E_INVALIDCALL;
	}
	if( !windowHandle )
	{
		return E_INVALIDARG;
	}
	if( desc.enableFrameGeneration && renderContext.GetFrameGenerationSwapChainDx12() )
	{
		CCP_AL_LOGERR( "Tr2SwapChainAL::Create: only one swap chain can have frame generation enabled" );
		return E_INVALIDCALL;
	}

	Tr2SwapChainDescAL resolvedDesc = desc;
	resolvedDesc.bufferCount = desc.bufferCount ? std::max( desc.bufferCount, Tr2SwapChainUtils::MIN_BACK_BUFFER_COUNT ) : Tr2SwapChainUtils::BACK_BUFFER_COUNT;
	resolvedDesc.format = Tr2RenderContextEnum::PixelFormat( Tr2SwapChainUtils::SafeConvertD3DBackBufferFormat( desc.format ) );
	resolvedDesc.allowTearing = desc.allowTearing && renderContext.GetCaps().SupportsVariableRefreshRate();

	CComPtr<IDXGISwapChain4> swapChain;
	auto hr = Tr2SwapChainUtils::CreateSwapChain( swapChain, windowHandle, resolvedDesc, renderContext.m_commandQueue, nullptr, renderContext );
	if( hr == E_ACCESSDENIED )
	{
		// A window can only have one flip model swap chain. A previous swap chain of this window
		// might still be referenced by pending releases, so wait for the GPU and try again.
		FORWARD_HR( renderContext.FlushAndSyncDx12( renderContext.GetRenderContext() ) );
		renderContext.FlushPendingRelease();
		hr = Tr2SwapChainUtils::CreateSwapChain( swapChain, windowHandle, resolvedDesc, renderContext.m_commandQueue, nullptr, renderContext );
	}
	FORWARD_HR( hr );

	DXGI_SWAP_CHAIN_DESC1 scDesc;
	CR_RETURN_HR( swapChain->GetDesc1( &scDesc ) );
	resolvedDesc.width = scDesc.Width;
	resolvedDesc.height = scDesc.Height;

	m_swapChain = swapChain;
	m_owner = &renderContext;
	m_desc = resolvedDesc;
	m_swapChainFlags = scDesc.Flags;

	hr = AttachBackBuffers();
	if( FAILED( hr ) )
	{
		Destroy();
		return hr;
	}

	if( m_desc.enableFrameGeneration )
	{
		renderContext.SetFrameGenerationSwapChainDx12( m_swapChain, m_desc.format );
	}
	return S_OK;
}

ALResult Tr2SwapChainAL::AttachBackBuffers()
{
	std::vector<std::shared_ptr<RenderTargetViewDx12>> rtvs;
	std::vector<CComPtr<ID3D12Resource>> backBuffers;
	FORWARD_HR( GetBackBuffers( m_owner, backBuffers, rtvs, m_swapChain ) );

	m_backBuffer.m_texture->AssignFromSwapChainDx12( backBuffers, rtvs, *m_owner );
	m_backBuffer.m_texture->SetSwapChainBufferIndexDx12( m_swapChain->GetCurrentBackBufferIndex() );
	if( !m_name.empty() )
	{
		m_backBuffer.SetName( m_name.c_str() );
	}

	m_owner->GetRenderContext().ResourceBarrierDx12( TrinityALImpl::Transition( m_backBuffer.m_texture->GetResourceDx12(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET ) );
	return S_OK;
}

void Tr2SwapChainAL::Destroy()
{
	if( m_owner )
	{
		m_owner->RemoveScheduledPresentDx12( m_swapChain );
		if( m_owner->GetFrameGenerationSwapChainDx12() == m_swapChain.p )
		{
			m_owner->SetFrameGenerationSwapChainDx12( nullptr, Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN );
		}

		m_backBuffer.m_texture->Destroy();
		// The swap chain might still be used by frames in flight
		RELEASE_LATER( m_owner, m_swapChain );

		m_owner = nullptr;
		m_swapChain = nullptr;
		m_desc = Tr2SwapChainDescAL();
		m_swapChainFlags = 0;
	}
}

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
		m_desc.format = Tr2RenderContextEnum::PixelFormat( Tr2SwapChainUtils::SafeConvertD3DBackBufferFormat( format ) );
	}

	// ResizeBuffers requires all references to the back buffers to be released,
	// including the ones held by frames in flight.
	m_owner->RemoveScheduledPresentDx12( m_swapChain );
	m_backBuffer.m_texture->Destroy();
	FORWARD_HR( m_owner->FlushAndSyncDx12( m_owner->GetRenderContext() ) );
	m_owner->FlushPendingRelease();

	CR_RETURN_HR( m_swapChain->ResizeBuffers( m_desc.bufferCount, width, height, DXGI_FORMAT( m_desc.format ), m_swapChainFlags ) );

	DXGI_SWAP_CHAIN_DESC1 scDesc;
	CR_RETURN_HR( m_swapChain->GetDesc1( &scDesc ) );
	m_desc.width = scDesc.Width;
	m_desc.height = scDesc.Height;

	FORWARD_HR( AttachBackBuffers() );

	if( m_desc.enableFrameGeneration )
	{
		m_owner->SetFrameGenerationSwapChainDx12( m_swapChain, m_desc.format );
	}
	return S_OK;
}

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

	uint32_t flags = 0;
	if( presentInterval == Tr2RenderContextEnum::PRESENT_INTERVAL_IMMEDIATE && ( m_swapChainFlags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING ) )
	{
		flags |= DXGI_PRESENT_ALLOW_TEARING;
	}
	m_owner->ScheduleSwapchainPresentDx12( m_swapChain, m_backBuffer, uint32_t( presentInterval ) & 0xf, flags );
	return S_OK;
}

ALResult Tr2SwapChainAL::EnterFullscreen( uint32_t, const Tr2DisplayModeInfo& )
{
	// DX12 swap chains are always presented in (borderless) windows
	return E_NOTIMPL;
}

ALResult Tr2SwapChainAL::LeaveFullscreen()
{
	return E_NOTIMPL;
}

bool Tr2SwapChainAL::IsFullscreen() const
{
	return false;
}

uint32_t Tr2SwapChainAL::GetWidth() const
{
	return m_desc.width;
}

uint32_t Tr2SwapChainAL::GetHeight() const
{
	return m_desc.height;
}

const Tr2SwapChainDescAL& Tr2SwapChainAL::GetDesc() const
{
	return m_desc;
}

Tr2ALMemoryType Tr2SwapChainAL::GetMemoryClass() const
{
	return AL_MEMORY_MANAGED;
}

/** Gather backbuffer textures and RTVs (JB: Make this public-static since it was duplicated) */
ALResult Tr2SwapChainAL::GetBackBuffers(
	Tr2PrimaryRenderContextAL* primaryContext,
	std::vector<CComPtr<ID3D12Resource>>& backBuffers,
	std::vector<std::shared_ptr<RenderTargetViewDx12>>& rtvs,
	IDXGISwapChain1* swapChain )
{
	if( !swapChain )
	{
		return E_INVALIDARG;
	}

	DXGI_SWAP_CHAIN_DESC scDesc;
	CR_RETURN_HR( swapChain->GetDesc( &scDesc ) );

	for( uint32_t i = 0; i < scDesc.BufferCount; ++i )
	{
		CComPtr<ID3D12Resource> backBuffer;
		CR_RETURN_HR( swapChain->GetBuffer( i, IID_PPV_ARGS( &backBuffer ) ) );
		backBuffers.push_back( backBuffer );

		std::shared_ptr<RenderTargetViewDx12> view;
		primaryContext->CreateRenderTargetView( backBuffer, nullptr, view );
		rtvs.push_back( view );


		D3D12_RENDER_TARGET_VIEW_DESC rtv = { DXGI_FORMAT( Tr2RenderContextEnum::MakeSrgb( Tr2RenderContextEnum::PixelFormat( scDesc.BufferDesc.Format ) ) ), D3D12_RTV_DIMENSION_TEXTURE2D };
		rtv.Texture2D.MipSlice = rtv.Texture2D.PlaneSlice = 0;

		primaryContext->CreateRenderTargetView( backBuffer, &rtv, view );
		rtvs.push_back( view );
	}
	return S_OK;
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
	m_name = name;
	if( m_swapChain )
	{
		m_swapChain->SetPrivateData( WKPDID_D3DDebugObjectName, UINT( strlen( name ) ), name );
	}
	return m_backBuffer.SetName( name );
}

}
#endif