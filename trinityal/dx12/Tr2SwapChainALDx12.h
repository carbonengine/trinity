// Copyright © 2019 CCP ehf.

#pragma once

#if TRINITY_PLATFORM == TRINITY_DIRECTX12

#include "../include/Tr2SwapChainAL.h"
#include "../Tr2MemoryCounterAL.h"
#include "../include/Tr2TextureAL.h"
#include "../Tr2AdapterStructures.h"
#include "util/DescriptorHeapViewDx12.h"

namespace Tr2SwapChainUtils
{
/** Default number of swap chain back buffers */
const uint32_t BACK_BUFFER_COUNT = 3;
/** Flip model swap chains need at least two back buffers */
const uint32_t MIN_BACK_BUFFER_COUNT = 2;

DXGI_FORMAT SafeConvertD3DBackBufferFormat( Tr2RenderContextEnum::PixelFormat bbFormat );

/** Creates a flip model swap chain. desc.bufferCount must be resolved (non-zero).
	Only a swap chain with desc.enableFrameGeneration goes through the upscaler's factory and swap chain replacement. */
ALResult CreateSwapChain(
	CComPtr<IDXGISwapChain4>& swapChain,
	Tr2WindowHandle window,
	const Tr2SwapChainDescAL& desc,
	ID3D12CommandQueue* commandQueue,
	IDXGIOutput* output,
	Tr2PrimaryRenderContextAL& renderContext );
}

namespace TrinityALImpl
{
class Tr2SwapChainAL : public Tr2DeviceResourceAL<Tr2SwapChainAL>
{
public:
	Tr2SwapChainAL();
	~Tr2SwapChainAL();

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

	::Tr2TextureAL m_backBuffer;

	Tr2ALMemoryType GetMemoryClass() const;

	static ALResult GetBackBuffers(
		Tr2PrimaryRenderContextAL* primaryContext,
		std::vector<CComPtr<ID3D12Resource>>& backBuffers,
		std::vector<std::shared_ptr<RenderTargetViewDx12>>& rtvs,
		IDXGISwapChain1* swapChain );

	void Describe( Tr2DeviceResourceDescriptionAL& description ) const;
	ALResult SetName( const char* name );

private:
	Tr2SwapChainAL( const Tr2SwapChainAL& ) /* = delete */;
	Tr2SwapChainAL& operator=( const Tr2SwapChainAL& ) /* = delete */;

	ALResult AttachBackBuffers();

	CComPtr<IDXGISwapChain4> m_swapChain;
	Tr2PrimaryRenderContextAL* m_owner;
	Tr2SwapChainDescAL m_desc;
	uint32_t m_swapChainFlags;
	std::string m_name;

	friend class Tr2PrimaryRenderContextAL;
};
}
#endif
