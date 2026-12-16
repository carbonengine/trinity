// Copyright © 2026 CCP ehf.

#pragma once

#if TRINITY_PLATFORM == TRINITY_DIRECTX12

#include "../Tr2PipelineStateCacheAL.h"
#include "../Tr2PipelineStateDescriptionAL.h"

class Tr2PrimaryRenderContextAL;

// The D3D12 pipeline states, graphics and compute, of a primary render context and its render contexts.
class Tr2PipelineStateCacheDx12 : public Tr2PipelineStateCacheAL<CComPtr<ID3D12PipelineState>>
{
public:
	// Creates pipeline states on the primary render context's device.
	explicit Tr2PipelineStateCacheDx12( Tr2PrimaryRenderContextAL& primaryRenderContext );

protected:
	bool CreatePipelineState( const Tr2PipelineStateDescriptionAL::Key& key, CComPtr<ID3D12PipelineState>& pipelineState ) override;
	// The GPU may still be using it, so it is released once the frames in flight are done.
	void ReleasePipelineState( CComPtr<ID3D12PipelineState>& pipelineState ) override;

private:
	Tr2PrimaryRenderContextAL& m_primaryRenderContext;
};

#endif
