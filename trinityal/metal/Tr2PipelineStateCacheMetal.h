// Copyright © 2026 CCP ehf.

#pragma once

#if TRINITY_PLATFORM == TRINITY_METAL

#include "../Tr2PipelineStateCacheAL.h"
#include "../Tr2PipelineStateDescriptionAL.h"

#import <Metal/Metal.h>

namespace TrinityALImpl
{
class MetalContext;
}

// The Metal pipeline state of a draw or a dispatch: a render pipeline state for a graphics program, a compute pipeline
// state for a compute program.
struct Tr2PipelineStateMetal
{
	id<MTLRenderPipelineState> render = nil;
	id<MTLComputePipelineState> compute = nil;
};

// The render and compute pipeline states of a Metal context. Depth-stencil state isn't part of a Metal render pipeline
// state (see MetalContext::GetDepthStencilState), and the rasterizer state is set on the render encoder.
class Tr2PipelineStateCacheMetal : public Tr2PipelineStateCacheAL<Tr2PipelineStateMetal>
{
public:
	// Creates pipeline states on the context's device.
	explicit Tr2PipelineStateCacheMetal( TrinityALImpl::MetalContext& context );

protected:
	bool CreatePipelineState( const Tr2PipelineStateDescriptionAL::Key& key, Tr2PipelineStateMetal& pipelineState ) override;

private:
	TrinityALImpl::MetalContext& m_context;
};

#endif
