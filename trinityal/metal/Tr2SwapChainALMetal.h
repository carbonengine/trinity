// Copyright © 2023 CCP ehf.

#pragma once

#if TRINITY_PLATFORM == TRINITY_METAL

#include "../include/Tr2SwapChainAL.h"
#include "../include/Tr2TextureAL.h"

#define METAL_MAX_NUM_BACK_BUFFERS 3

namespace TrinityALImpl
{
class Tr2SwapChainAL : public Tr2DeviceResourceAL<Tr2SwapChainAL>
{
public:
	Tr2SwapChainAL();

	ALResult Create( Tr2WindowHandle windowHandle, const Tr2SwapChainDescAL& desc, Tr2PrimaryRenderContextAL& renderContext );
	void Destroy();

	bool IsValid() const;

	ALResult Resize( uint32_t width, uint32_t height, Tr2RenderContextEnum::PixelFormat format );
	ALResult Present( Tr2RenderContextEnum::PresentInterval presentInterval, Tr2RenderContextAL& renderContext );
	ALResult EnterFullscreen( uint32_t adapter, const Tr2DisplayModeInfo& mode );
	ALResult LeaveFullscreen();
	bool IsFullscreen() const;

	uint32_t GetWidth() const;
	uint32_t GetHeight() const;
	const Tr2SwapChainDescAL& GetDesc() const;

	Tr2ALMemoryType GetMemoryClass() const
	{
		return AL_MEMORY_VIDEO;
	}
	void Describe( Tr2DeviceResourceDescriptionAL& description ) const;
	ALResult SetName( const char* name );

	::Tr2TextureAL m_backBuffer;

private:
	ALResult CreateBackBuffer();

	Tr2PrimaryRenderContextAL* m_owner;
	Tr2WindowHandle m_windowHandle;
	Tr2SwapChainDescAL m_desc;
	std::string m_name;
};
}

#endif
