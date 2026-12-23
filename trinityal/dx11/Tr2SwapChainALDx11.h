// Copyright © 2012 CCP ehf.

#pragma once

#if TRINITY_PLATFORM == TRINITY_DIRECTX11

#include "../include/Tr2SwapChainAL.h"
#include "../include/Tr2TextureAL.h"
#include "../Tr2MemoryCounterAL.h"


namespace TrinityALImpl
{
class Tr2SwapChainAL : public Tr2DeviceResourceAL<Tr2SwapChainAL>
{
public:
	Tr2SwapChainAL();
	~Tr2SwapChainAL();

	ALResult Create( Tr2WindowHandle windowHandle, const Tr2SwapChainDescAL& desc, Tr2DeviceAL& renderContext );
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

	::Tr2TextureAL m_backBuffer;

	Tr2ALMemoryType GetMemoryClass() const
	{
		return AL_MEMORY_MANAGED;
	}
	void Describe( Tr2DeviceResourceDescriptionAL& description ) const;
	ALResult SetName( const char* name );

	CComPtr<IDXGISwapChain> GetSwapChain() const;

private:
	Tr2SwapChainAL( const Tr2SwapChainAL& ) /* = delete */;
	Tr2SwapChainAL& operator=( const Tr2SwapChainAL& ) /* = delete */;

	ALResult AttachBackBuffer();

	Tr2DeviceAL* m_owner;
	CComPtr<IDXGISwapChain> m_swapChain;
	CComPtr<IDXGIOutput> m_fullscreenOutput;
	Tr2SwapChainDescAL m_desc;
	std::string m_name;
};

}

#endif
