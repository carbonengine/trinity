// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_METAL

#include "Tr2PipelineStateCacheMetal.h"
#include "MetalContext.h"
#include "Tr2ShaderProgramALMetal.h"
#include "Tr2VertexLayoutALMetal.h"
#include "ALLog.h"

using namespace Tr2RenderContextEnum;
using TrinityALImpl::MetalUtils;

Tr2PipelineStateCacheMetal::Tr2PipelineStateCacheMetal( TrinityALImpl::MetalContext& context ) :
	Tr2PipelineStateCacheAL(
		Tr2PipelineStateDescriptionAL::PROGRAM |
		Tr2PipelineStateDescriptionAL::VERTEX_LAYOUT |
		Tr2PipelineStateDescriptionAL::VERTEX_STRIDES |
		Tr2PipelineStateDescriptionAL::BLEND |
		Tr2PipelineStateDescriptionAL::ATTACHMENTS ),
	m_context( context )
{
}

bool Tr2PipelineStateCacheMetal::CreatePipelineState( const Tr2PipelineStateDescriptionAL::Key& key, Tr2PipelineStateMetal& pipelineState )
{
	// Draws and dispatches without a program are skipped.
	if( !key.program.IsValid() )
	{
		return false;
	}
	const TrinityALImpl::Tr2ShaderProgramAL& program = *key.program.TrinityALImpl_GetObject();
	id<MTLDevice> device = m_context.GetDevice();
	NSError* error = nil;

	if( id<MTLFunction> kernel = program.GetComputeKernel() )
	{
		pipelineState.compute = [device newComputePipelineStateWithFunction:kernel error:&error];
		if( !pipelineState.compute )
		{
			CCP_AL_LOGERR( "Failed to create compute pipeline state. Error: %s", error.localizedDescription.UTF8String );
			return false;
		}
		return true;
	}

	MetalUtils& utils = *m_context.m_utils;

	MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
	descriptor.label = @"Standard render pipeline";
	descriptor.vertexFunction = program.GetVertexShader();
	descriptor.fragmentFunction = program.GetFragmentShader();
	descriptor.rasterizationEnabled = descriptor.fragmentFunction != nil;
	descriptor.inputPrimitiveTopology = MTLPrimitiveTopologyClassUnspecified;

	if( key.vertexLayout.IsValid() )
	{
		// The vertex layout shares its descriptor between pipeline states: set the strides on a copy.
		MTLVertexDescriptor* vertexDescriptor =
			[key.vertexLayout.TrinityALImpl_GetObject()->GetVertexDescriptor( program ).descriptor copy];
		for( uint32_t stream = 0; stream < METAL_VERTEX_STREAM_BUFFER_COUNT; ++stream )
		{
			vertexDescriptor.layouts[stream].stride = key.vertexStrides.stride[stream];
		}
		descriptor.vertexDescriptor = vertexDescriptor;
	}

	// Trinity has no independent blending: the blend state applies to every render target.
	const auto& blend = key.blend;
	CCP_ASSERT( key.attachments.renderTargetCount <= METAL_MAX_RENDER_TARGETS );
	for( uint32_t i = 0; i < key.attachments.renderTargetCount; ++i )
	{
		MTLRenderPipelineColorAttachmentDescriptor* attachment = descriptor.colorAttachments[i];
		attachment.pixelFormat = utils.GetMTLPixelFormat( PixelFormat( key.attachments.renderTargetFormats[i] ) );
		attachment.writeMask = utils.GetMTLColorWriteMask( ColorWriteEnable( blend.writeMask ) );
		attachment.blendingEnabled = blend.enable ? YES : NO;
		if( blend.enable )
		{
			attachment.sourceRGBBlendFactor = utils.GetMTLBlendFactor( blend.srcColor );
			attachment.destinationRGBBlendFactor = utils.GetMTLBlendFactor( blend.destColor );
			attachment.rgbBlendOperation = utils.GetMTLBlendOperation( blend.colorOp );
			attachment.sourceAlphaBlendFactor = utils.GetMTLBlendFactor( blend.srcAlpha );
			attachment.destinationAlphaBlendFactor = utils.GetMTLBlendFactor( blend.destAlpha );
			attachment.alphaBlendOperation = utils.GetMTLBlendOperation( blend.alphaOp );
		}
	}

	const MTLPixelFormat depthStencilFormat = utils.GetMTLPixelFormat( PixelFormat( key.attachments.depthStencilFormat ) );
	if( TrinityALImpl::HasDepth( depthStencilFormat ) )
	{
		descriptor.depthAttachmentPixelFormat = depthStencilFormat;
	}
	if( TrinityALImpl::HasStencil( depthStencilFormat ) )
	{
		descriptor.stencilAttachmentPixelFormat = depthStencilFormat;
	}
	descriptor.rasterSampleCount = key.attachments.samples;

	pipelineState.render = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
	if( !pipelineState.render )
	{
		CCP_AL_LOGERR( "Failed to create render pipeline state. Error: %s", error.localizedDescription.UTF8String );
		return false;
	}
	return true;
}

#endif
