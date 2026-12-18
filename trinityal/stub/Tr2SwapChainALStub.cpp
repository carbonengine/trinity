// Copyright © 2023 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_STUB

#include "Tr2SwapChainALStub.h"
#include "Tr2PrimaryRenderContextStub.h"
#include "ALLog.h"

namespace TrinityALImpl
{

namespace
{
const uint32_t DEFAULT_SIZE = 4;
}

Tr2SwapChainAL::Tr2SwapChainAL() :
	m_owner( nullptr )
{
}

ALResult Tr2SwapChainAL::Create( Tr2WindowHandle, const Tr2SwapChainDescAL& desc, Tr2PrimaryRenderContextAL& renderContext )
{
	if( !renderContext.IsValid() )
	{
		return E_INVALIDARG;
	}
	Destroy();
	m_owner = &renderContext;
	m_desc = desc;
	m_desc.bufferCount = desc.bufferCount ? desc.bufferCount : 1;
	return CreateBackBuffer();
}

ALResult Tr2SwapChainAL::CreateBackBuffer()
{
	m_desc.width = m_desc.width ? m_desc.width : DEFAULT_SIZE;
	m_desc.height = m_desc.height ? m_desc.height : DEFAULT_SIZE;
	if( m_desc.format == Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN )
	{
		m_desc.format = Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM;
	}
	return m_backBuffer.Create(
		Tr2BitmapDimensions( m_desc.width, m_desc.height, 1, m_desc.format ),
		Tr2GpuUsage::RENDER_TARGET,
		*m_owner );
}

void Tr2SwapChainAL::Destroy()
{
	m_backBuffer = ::Tr2TextureAL();
	m_owner = nullptr;
	m_desc = Tr2SwapChainDescAL();
}

bool Tr2SwapChainAL::IsValid() const
{
	return m_backBuffer.IsValid();
}

ALResult Tr2SwapChainAL::Resize( uint32_t width, uint32_t height, Tr2RenderContextEnum::PixelFormat format )
{
	if( !IsValid() )
	{
		return E_INVALIDCALL;
	}
	m_desc.width = width;
	m_desc.height = height;
	if( format != Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN )
	{
		m_desc.format = format;
	}
	return CreateBackBuffer();
}

ALResult Tr2SwapChainAL::Present( Tr2RenderContextEnum::PresentInterval, Tr2RenderContextAL& )
{
	return S_OK;
}

ALResult Tr2SwapChainAL::EnterFullscreen( uint32_t, const Tr2DisplayModeInfo& )
{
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
	return m_backBuffer.GetWidth();
}

uint32_t Tr2SwapChainAL::GetHeight() const
{
	return m_backBuffer.GetHeight();
}

const Tr2SwapChainDescAL& Tr2SwapChainAL::GetDesc() const
{
	return m_desc;
}

void Tr2SwapChainAL::Describe( Tr2DeviceResourceDescriptionAL& ) const
{
}

ALResult Tr2SwapChainAL::SetName( const char* )
{
	return S_OK;
}

}

#endif // TRINITY_PLATFORM==TRINITY_STUB
