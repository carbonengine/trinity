// Copyright © 2023 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_METAL

#include "Tr2SwapChainALMetal.h"
#include "Tr2TextureALMetal.h"
#include "Tr2DeviceMetal.h"
#include "ALLog.h"

namespace
{
// A new back buffer holds whatever was in memory, so clear it in case it gets presented before anything renders
// into it. This uses its own command buffer, committed right away: command buffers execute in commit order, so
// the clear runs before the work queue's current command buffer, which holds everything that uses the new texture.
void ClearBackBuffer( TrinityALImpl::MetalContext* metalContext, id<MTLTexture> texture )
{
    id<MTLCommandQueue> commandQueue = metalContext ? metalContext->GetCommandQueue() : nil;
    if( !commandQueue || !texture )
    {
        return;
    }

    id<MTLCommandBuffer> commandBuffer = [commandQueue commandBuffer];
    commandBuffer.label = @"Clear swap chain back buffer";

    MTLRenderPassDescriptor* renderPass = [MTLRenderPassDescriptor renderPassDescriptor];
    renderPass.colorAttachments[0].texture = texture;
    renderPass.colorAttachments[0].loadAction = MTLLoadActionClear;
    renderPass.colorAttachments[0].storeAction = MTLStoreActionStore;
    renderPass.colorAttachments[0].clearColor = MTLClearColorMake( 0.0, 0.0, 0.0, 0.0 );

    id<MTLRenderCommandEncoder> encoder = [commandBuffer renderCommandEncoderWithDescriptor:renderPass];
    encoder.label = @"Clear swap chain back buffer";
    [encoder endEncoding];
    [commandBuffer commit];
}
}

namespace TrinityALImpl
{

Tr2SwapChainAL::Tr2SwapChainAL() :
	m_owner( nullptr ),
	m_windowHandle( Tr2WindowHandle() )
{
	m_backBuffer.m_texture = std::make_shared<TrinityALImpl::Tr2TextureAL>();
}

Tr2SwapChainAL::~Tr2SwapChainAL()
{
	Destroy();
}

ALResult Tr2SwapChainAL::Create( Tr2WindowHandle windowHandle, const Tr2SwapChainDescAL& desc, Tr2DeviceAL& renderContext )
{
	if( !renderContext.IsValid() )
	{
		return E_INVALIDARG;
	}
	NSView* view = (NSView*)windowHandle;
	if( !view.layer || ![view.layer isKindOfClass:CAMetalLayer.class] )
	{
		return E_INVALIDARG;
	}
	Destroy();

	m_owner = &renderContext;
	m_windowHandle = windowHandle;
	m_desc = desc;
	m_desc.bufferCount = desc.bufferCount ? desc.bufferCount : METAL_MAX_NUM_BACK_BUFFERS;

	auto hr = CreateBackBuffer();
	if( FAILED( hr ) )
	{
		Destroy();
	}
	return hr;
}

ALResult Tr2SwapChainAL::CreateBackBuffer()
{
	m_backBuffer.m_texture->Destroy();

	auto layer = (CAMetalLayer*)( (NSView*)m_windowHandle ).layer;
	if( m_desc.width == 0 || m_desc.height == 0 )
	{
		auto scale = layer.contentsScale;
		layer.drawableSize = CGSizeMake( layer.bounds.size.width * scale, layer.bounds.size.height * scale );
		m_desc.width = layer.drawableSize.width;
		m_desc.height = layer.drawableSize.height;
	}
	if( m_desc.format == Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN )
	{
		m_desc.format = Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM;
	}

	Tr2BitmapDimensions textureInfo = Tr2BitmapDimensions( m_desc.width, m_desc.height, 1, m_desc.format );

	Tr2GpuUsage::Type gpuUsage = Tr2GpuUsage::RENDER_TARGET | Tr2GpuUsage::SHADER_RESOURCE;
	// Have to make this READ to get the screeshot facility to work
	Tr2CpuUsage::Type cpuUsage = Tr2CpuUsage::READ;

	CR_RETURN_HR( m_backBuffer.m_texture->Create( textureInfo, Tr2MsaaDesc(), gpuUsage, cpuUsage, nil, *m_owner ) );
	if( !m_name.empty() )
	{
		m_backBuffer.SetName( m_name.c_str() );
	}
    ClearBackBuffer( m_owner->GetMetalContext(), m_backBuffer.m_texture->GetMetalTexture() );
	return S_OK;
}

void Tr2SwapChainAL::Destroy()
{
	if( m_owner && m_owner->GetMetalContext() && m_windowHandle )
	{
		m_owner->GetMetalContext()->RemoveScheduledPresent( (NSView*)m_windowHandle );
	}
	m_backBuffer.m_texture->Destroy();
	m_owner = nullptr;
	m_windowHandle = Tr2WindowHandle();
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

ALResult Tr2SwapChainAL::Present( Tr2RenderContextEnum::PresentInterval presentInterval, Tr2RenderContextAL& renderContext )
{
	if( !IsValid() )
	{
		return E_INVALIDCALL;
	}
	NSView* view = (NSView*)m_windowHandle;
	if( view.layer && [view.layer isKindOfClass:CAMetalLayer.class] )
	{
		( (CAMetalLayer*)view.layer ).displaySyncEnabled = presentInterval == Tr2RenderContextEnum::PRESENT_INTERVAL_IMMEDIATE ? NO : YES;
	}

	MetalContext* metalContext = renderContext.GetMetalContext();
	id<MTLTexture> backBufferTexture = m_backBuffer.m_texture->GetMetalTexture();
	metalContext->SchedulePresent( backBufferTexture, view );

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

void Tr2SwapChainAL::Describe( Tr2DeviceResourceDescriptionAL& description ) const
{
	description["type"] = "Tr2SwapChainAL";
	description["name"] = m_name;
}

ALResult Tr2SwapChainAL::SetName( const char* name )
{
	m_name = name;
	return S_OK;
}
}

#endif // TRINITY_PLATFORM == TRINITY_METAL
