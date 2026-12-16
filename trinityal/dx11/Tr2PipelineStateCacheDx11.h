// Copyright © 2026 CCP ehf.

#pragma once

#if TRINITY_PLATFORM == TRINITY_DIRECTX11

#include "../Tr2PipelineStateCacheAL.h"
#include "../Tr2PipelineStateDescriptionAL.h"

class Tr2PrimaryRenderContextAL;

// The D3D11 objects that make up a draw's pipeline state.
struct Tr2PipelineStateDx11
{
	// Null without a vertex layout.
	CComPtr<ID3D11InputLayout> inputLayout;
	CComPtr<ID3D11BlendState> blendState;
	CComPtr<ID3D11DepthStencilState> depthStencilState;
	CComPtr<ID3D11RasterizerState> rasterizerState;
};

// The pipeline states of a primary render context and its render contexts. D3D11 has no compute pipeline states, so
// only graphics pipeline states are looked up. D3D11 returns the same state object for identical descs, so pipeline
// states share them.
class Tr2PipelineStateCacheDx11 : public Tr2PipelineStateCacheAL<Tr2PipelineStateDx11>
{
public:
	// Creates pipeline states on the primary render context's device.
	explicit Tr2PipelineStateCacheDx11( Tr2PrimaryRenderContextAL& primaryRenderContext );

protected:
	bool CreatePipelineState( const Tr2PipelineStateDescriptionAL::Key& key, Tr2PipelineStateDx11& pipelineState ) override;

private:
	Tr2PrimaryRenderContextAL& m_primaryRenderContext;
};

#endif
