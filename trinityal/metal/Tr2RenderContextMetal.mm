// Copyright © 2023 CCP ehf.

#include "StdAfx.h"

#if ( TRINITY_PLATFORM == TRINITY_METAL )

#include "Tr2RenderContextMetal.h"
#include "ITr2RenderContextEvents.h"
#include "ALLog.h"
#include "Tr2AdapterStructures.h"
#include "Tr2BufferALMetal.h"
#include "Tr2ConstantBufferALMetal.h"
#include "Tr2RenderContextMetal.h"
#include "Tr2VertexLayoutALMetal.h"
#include "Tr2ShaderProgramALMetal.h"
#include "Tr2TextureALMetal.h"
#include "Tr2SamplerStateALMetal.h"
#include "Tr2SwapChainALMetal.h"
#include "Tr2RtPipelineStateALMetal.h"
#include "Tr2RtShaderTableALMetal.h"
#include "Tr2RtTopLevelAccelerationStructureALMetal.h"
#include "upscaling/Tr2UpscalingALMetal.h"

#include "MetalContext.h"

CCP_STATS_DECLARE( primitiveCount,
				   "Trinity/AL/primitiveCount",
				   true,
				   CST_COUNTER_HIGH,
				   "Primitive count in DrawPrimitive calls." );
CCP_STATS_DECLARE( vertexCount,
				   "Trinity/AL/vertexCount",
				   true,
				   CST_COUNTER_HIGH,
				   "Vertex count in DrawPrimitive calls." );
CCP_STATS_DECLARE( sceneDrawcallCount,
				   "Trinity/AL/sceneDrawcallCount",
				   true,
				   CST_COUNTER_LOW,
				   "Number of DrawPrimitive calls." );


using namespace Tr2RenderContextEnum;
#pragma warning( disable : 4189 ) // Scopeguard

bool g_gatherPipelineStatistics = false;
bool g_enableMetalCounters = false;

namespace
{
Tr2PrimaryRenderContextAL*& GetPrimaryRenderContextPointer()
{
	static Tr2PrimaryRenderContextAL* primaryRenderContext = nullptr;
	return primaryRenderContext;
}

MTLClearColor MakeClearColor( uint32_t color )
{
	MTLClearColor clearColor;
	clearColor.alpha = float( ( color >> 24 ) & 0xff ) / 255.f;
	clearColor.red = float( ( color >> 16 ) & 0xff ) / 255.f;
	clearColor.green = float( ( color >> 8 ) & 0xff ) / 255.f;
	clearColor.blue = float( ( color >> 0 ) & 0xff ) / 255.f;
	return clearColor;
}
}

Tr2RenderContextAL::Tr2RenderContextAL() :
	m_isValid( false ),
	m_events( nullptr ),
	m_metalContext( nil ),
	m_workQueue( nil ),
	m_isPrimary( false ),
	m_caps(),
	m_upscalingTechnique( nullptr )
{
}

Tr2RenderContextAL::~Tr2RenderContextAL()
{

	if( m_upscalingTechnique )
	{
		m_upscalingTechnique->ReleaseResources();
		delete m_upscalingTechnique;
		m_upscalingTechnique = nullptr;
	}

	m_vertexLayout = Tr2VertexLayoutAL();
	m_shaderProgram = Tr2ShaderProgramAL();
	// Before the Metal context and its pipeline state caches go.
	m_pipelineState.Reset();

	std::fill( std::begin( m_boundRenderTargets ), std::end( m_boundRenderTargets ), BoundRT{} );
	std::fill( std::begin( m_stackRT ), std::end( m_stackRT ), TrackableStdStack<BoundRT>{} );
	m_stackDS = TrackableStdStack<Tr2TextureAL>();
	m_boundDepthStencil = {};
	m_defaultBackBuffer = {};
	m_swapChain = Tr2SwapChainAL();

	if( m_isPrimary )
	{
		delete m_metalContext;
	}
	m_metalContext = nil;
	m_workQueue = nil;
}

void Tr2RenderContextAL::SetAsPrimary()
{
	m_isPrimary = true;
	m_metalContext = new TrinityALImpl::MetalContext;

	m_metalIndexBuffer = nil;
	m_caMetalLayer = nil;
	m_defaultBackBuffer.m_texture = std::make_shared<TrinityALImpl::Tr2TextureAL>();
	m_boundDepthStencil.m_texture = nullptr;

	m_swapChain.m_swapChain = std::make_shared<TrinityALImpl::Tr2SwapChainAL>();
}

void Tr2RenderContextAL::SetPrimaryRenderContext( Tr2PrimaryRenderContextAL* renderContext )
{
	if( renderContext )
	{
		renderContext->SetAsPrimary();
	}
	::GetPrimaryRenderContextPointer() = renderContext;
}

Tr2PrimaryRenderContextAL& Tr2RenderContextAL::GetPrimaryRenderContext()
{
	CCP_ASSERT( GetPrimaryRenderContextPointer() );
	return *GetPrimaryRenderContextPointer();
}

Tr2PrimaryRenderContextAL* Tr2RenderContextAL::GetPrimaryRenderContextPointer()
{
	return ::GetPrimaryRenderContextPointer();
}

void Tr2RenderContextAL::Destroy()
{
	for( unsigned i = 0; i != MAX_RENDER_TARGET; ++i )
	{
		m_boundRenderTargets[i] = {};
	}
	m_boundDepthStencil = Tr2TextureAL();
	m_bindings.Discard();
	m_shaderProgram = Tr2ShaderProgramAL();
	m_vertexLayout = Tr2VertexLayoutAL();
	m_pipelineState.Reset();
	m_usedVertexStreamsOutdated = true;
	m_isValid = false;
}

ALResult Tr2RenderContextAL::SetStreamSource( uint32_t stream,
											  const Tr2BufferAL& buffer,
											  uint32_t offset,
											  uint32_t stride ) throw()
{
	if( !IsValid() )
	{
		return E_FAIL;
	}
	if( stream >= VERTEX_STREAM_COUNT || stream == METAL_VERTEX_STREAM_DUMMY )
	{
		return E_INVALIDARG;
	}

	if( !buffer.IsValid() )
	{
		m_workQueue->SetVertexStream( stream, nil, 0 );
		m_boundVertexStreams[stream].buffer = nil;
		m_boundVertexStreams[stream].offset = 0;
		m_boundVertexStreams[stream].stride = 0;
		return S_OK;
	}

	m_workQueue->SetVertexStream( stream, buffer.m_buffer->GetMetalBuffer(), offset );

	m_boundVertexStreams[stream].buffer = buffer.m_buffer->GetMetalBuffer();
	m_boundVertexStreams[stream].offset = offset;
	m_boundVertexStreams[stream].stride = stride;

	return S_OK;
}

ALResult Tr2RenderContextAL::SetIndices( const Tr2BufferAL& buffer ) throw()
{
	return SetIndices( buffer, buffer.GetDesc().stride );
}

ALResult Tr2RenderContextAL::SetIndices( const Tr2BufferAL& buffer, int stride ) throw()
{
	if( !buffer.IsValid() )
	{
		m_metalIndexBuffer = nil;
		return S_OK;
	}

	if( stride == 2 )
	{
		m_metalIndexType = MTLIndexTypeUInt16;
	}
	else if( stride == 4 )
	{
		m_metalIndexType = MTLIndexTypeUInt32;
	}
	else
	{
		m_metalIndexType = MTLIndexTypeUInt32;
		CCP_AL_LOGWARN( "Unsupported index buffer stride: %d. Defaulting to 4.", (int)stride );
	}

	m_metalIndexBuffer = buffer.m_buffer->GetMetalBuffer();

	return S_OK;
}

void Tr2RenderContextAL::BufferRewritten( id<MTLBuffer> from, id<MTLBuffer> to )
{
	if( m_metalIndexBuffer == from )
	{
		m_metalIndexBuffer = to;
	}
	for( uint32_t i = 0; i < VERTEX_STREAM_COUNT; ++i )
	{
		if( m_boundVertexStreams[i].buffer == from )
		{
			TrinityALImpl::MetalContext* metalContext = GetMetalContext();
			m_workQueue->SetVertexStream( i, to, m_boundVertexStreams[i].offset );
			m_boundVertexStreams[i].buffer = to;
		}
	}
}

ALResult Tr2RenderContextAL::ClearUav( const Tr2BufferAL& buffer, const float values[4] ) throw()
{
	if( !buffer.IsValid() )
	{
		return E_INVALIDARG;
	}
	m_workQueue->ClearBuffer( buffer.m_buffer->GetMetalBuffer(), values );

	return S_OK;
}

ALResult Tr2RenderContextAL::ClearUav( const Tr2BufferAL& buffer, const uint32_t values[4] ) throw()
{
	if( !buffer.IsValid() )
	{
		return E_INVALIDARG;
	}
	m_workQueue->ClearBuffer( buffer.m_buffer->GetMetalBuffer(), values );

	return S_OK;
}

ALResult Tr2RenderContextAL::ClearUav( const Tr2TextureAL& texture, uint32_t mipLevel, const float values[4] ) throw()
{
	if( !texture.IsValid() )
	{
		return E_INVALIDARG;
	}
	m_workQueue->ClearTexture( texture.m_texture->GetUAVMetalTexture( mipLevel ), values );

	return S_OK;
}

ALResult
	Tr2RenderContextAL::ClearUav( const Tr2TextureAL& texture, uint32_t mipLevel, const uint32_t values[4] ) throw()
{
	if( !texture.IsValid() )
	{
		return E_INVALIDARG;
	}
	m_workQueue->ClearTexture( texture.m_texture->GetUAVMetalTexture( mipLevel ), values );

	return S_OK;
}

ALResult Tr2RenderContextAL::CopySubBuffer( Tr2BufferAL& dest,
											uint32_t destOffset,
											Tr2BufferAL& src,
											uint32_t srcOffset,
											uint32_t length )
{
	if( !dest.IsValid() || !src.IsValid() )
	{
		return E_INVALIDARG;
	}
	m_workQueue->CopyBufferToBuffer(
		dest.m_buffer->GetMetalBuffer(), destOffset, src.m_buffer->GetMetalBuffer(), srcOffset, length );
	return S_OK;
}

ALResult Tr2RenderContextAL::Clear( uint32_t clearFlags, uint32_t color, float depth, uint32_t stencil, uint32_t slot )
{
	if( !IsValid() )
	{
		return E_FAIL;
	}

	MTLClearColor* clearColor = nullptr;
	float* clearDepth = nullptr;
	uint32_t* clearStencil = nullptr;
	MTLClearColor metalClearColor;

	if( clearFlags & Tr2RenderContextEnum::CLEARFLAGS_TARGET )
	{
		if( m_boundRenderTargets[slot].texture.IsValid() )
		{
			metalClearColor = MakeClearColor( color );
			clearColor = &metalClearColor;
		}
		else
		{
			return E_INVALIDCALL;
		}
	}

	if( clearFlags & Tr2RenderContextEnum::CLEARFLAGS_ZBUFFER )
	{
		if( m_boundDepthStencil.IsValid() )
		{
			clearDepth = &depth;
		}
		else
		{
			return E_INVALIDCALL;
		}
	}

	if( clearFlags & Tr2RenderContextEnum::CLEARFLAGS_STENCIL )
	{
		if( m_boundDepthStencil.IsValid() )
		{
			clearStencil = &stencil;
		}
		else
		{
			return E_INVALIDCALL;
		}
	}

	if( clearColor || clearDepth || clearStencil )
	{
		m_workQueue->ClearAttachment( clearColor, clearDepth, clearStencil, slot );
	}

	return S_OK;
}

ALResult Tr2RenderContextAL::SetTopology( Tr2RenderContextEnum::Topology topology )
{
	if( topology >= TOP_MAX_TOPOLOGY )
	{
		return E_INVALIDARG;
	}
	if( topology == TOP_TRIANGLE_FAN )
	{
		CCP_AL_LOGERR( "Fan topology is not supported in Metal." );
		return E_FAIL;
	}

	static const MetalPrimitiveInfo topologyMapping[TOP_MAX_TOPOLOGY] = {
		{ MTLPrimitiveTypeTriangle, 3, 0, false }, // TOP_INVALID
		{ MTLPrimitiveTypeTriangle, 3, 0, true }, // TOP_TRIANGLES,
		{ MTLPrimitiveTypeTriangleStrip, 1, 2, true }, // TOP_TRIANGLE_STRIP
		{ MTLPrimitiveTypeTriangle, 3, 0, false }, // TOP_TRIANGLE_FAN - NOT SUPPORTED!
		{ MTLPrimitiveTypeLine, 2, 0, true }, // TOP_LINES
		{ MTLPrimitiveTypeLineStrip, 1, 1, true }, // TOP_LINE_STRIP
		{ MTLPrimitiveTypePoint, 1, 0, false } // TOP_POINTS
	};

	m_metalPrimitiveInfo = topologyMapping[topology];
	m_topology = topology;

	return S_OK;
}

uint32_t Tr2RenderContextAL::ComputeVertexCount( uint32_t primitiveCount )
{
	CCP_ASSERT( m_metalPrimitiveInfo.validType );

	return ( m_metalPrimitiveInfo.primitiveToIndexMultiplier * primitiveCount ) +
		m_metalPrimitiveInfo.primtiveToIndexAddition;
}

ALResult Tr2RenderContextAL::DrawIndexedPrimitive( uint32_t numVertices,
												   uint32_t startIndex,
												   uint32_t primitiveCount,
												   uint32_t minimumIndex )
{
	if( m_metalIndexBuffer == nil )
	{
		return E_INVALIDARG;
	}

	auto vc = ComputeVertexCount( primitiveCount );

	CCP_STATS_ADD( primitiveCount, primitiveCount );
	CCP_STATS_ADD( vertexCount, vc );
	CCP_STATS_INC( sceneDrawcallCount );

	CheckDrawResources();

	m_workQueue->DrawIndexedPrimitives(
		m_metalPrimitiveInfo.metalPrimitiveType, vc, m_metalIndexType, m_metalIndexBuffer, startIndex, 1 );

	return S_OK;
}

ALResult Tr2RenderContextAL::DrawIndexedInstanced( uint32_t numVertices,
												   uint32_t startIndex,
												   uint32_t primitiveCount,
												   uint32_t numInstances )
{
	if( m_metalIndexBuffer == nil )
	{
		return E_INVALIDARG;
	}

	auto vc = ComputeVertexCount( primitiveCount );

	CCP_STATS_ADD( primitiveCount, primitiveCount * numInstances );
	CCP_STATS_ADD( vertexCount, vc * numInstances );
	CCP_STATS_INC( sceneDrawcallCount );

	CheckDrawResources();

	m_workQueue->DrawIndexedPrimitives(
		m_metalPrimitiveInfo.metalPrimitiveType, vc, m_metalIndexType, m_metalIndexBuffer, startIndex, numInstances );

	return S_OK;
}

ALResult Tr2RenderContextAL::DrawIndexedInstanced( uint32_t indexCountPerInstance,
												   uint32_t instanceCount,
												   uint32_t startIndexLocation,
												   int32_t baseVertexLocation,
												   uint32_t startInstanceLocation )
{
	if( m_metalIndexBuffer == nil )
	{
		return E_INVALIDARG;
	}

	CCP_STATS_ADD( primitiveCount, indexCountPerInstance * instanceCount / 3 );
	CCP_STATS_ADD( vertexCount, indexCountPerInstance * instanceCount );
	CCP_STATS_INC( sceneDrawcallCount );

	CheckDrawResources();

	m_workQueue->DrawIndexedPrimitives( m_metalPrimitiveInfo.metalPrimitiveType,
										indexCountPerInstance,
										m_metalIndexType,
										m_metalIndexBuffer,
										startIndexLocation,
										instanceCount,
										baseVertexLocation,
										startInstanceLocation );

	return S_OK;
}

ALResult Tr2RenderContextAL::DrawInstanced( uint32_t vertexCountPerInstance,
											uint32_t instanceCount,
											uint32_t startVertexLocation,
											uint32_t startInstanceLocation )
{
	CCP_STATS_ADD( primitiveCount, vertexCountPerInstance * instanceCount / 3 );
	CCP_STATS_ADD( vertexCount, vertexCountPerInstance * instanceCount );
	CCP_STATS_INC( sceneDrawcallCount );

	CheckDrawResources();

	m_workQueue->DrawPrimitives( m_metalPrimitiveInfo.metalPrimitiveType,
								 vertexCountPerInstance,
								 startVertexLocation,
								 instanceCount,
								 startInstanceLocation );

	return S_OK;
}

ALResult Tr2RenderContextAL::DrawIndexedInstancedIndirect( Tr2BufferAL& params, uint32_t offset )
{
	if( !params.IsValid() )
	{
		return E_INVALIDARG;
	}

	CCP_STATS_INC( sceneDrawcallCount );

	CheckDrawResources();

	m_workQueue->DrawIndexedPrimitives( m_metalPrimitiveInfo.metalPrimitiveType,
										m_metalIndexType,
										m_metalIndexBuffer,
										0,
										params.m_buffer->GetMetalBuffer(),
										offset );

	return S_OK;
}

ALResult Tr2RenderContextAL::DrawInstancedIndirect( Tr2BufferAL& params, uint32_t offset )
{
	if( !params.IsValid() )
	{
		return E_INVALIDARG;
	}

	CCP_STATS_INC( sceneDrawcallCount );

	CheckDrawResources();

	m_workQueue->DrawPrimitives( m_metalPrimitiveInfo.metalPrimitiveType, params.m_buffer->GetMetalBuffer(), offset );

	return S_OK;
}

void Tr2RenderContextAL::UpdatePipelineStateChanges()
{
	if( m_usedVertexStreamsOutdated )
	{
		m_usedVertexStreams = 0;
		m_usesDummyVertexStream = false;
		if( m_vertexLayout.IsValid() )
		{
			const auto vertexDescriptor = m_vertexLayout.m_layout->GetVertexDescriptor( *m_shaderProgram.m_program );
			m_usedVertexStreams = vertexDescriptor.streamMask;
			m_usesDummyVertexStream = vertexDescriptor.needsDummyStream;
		}
		m_usedVertexStreamsOutdated = false;
	}
	// Only the strides of the streams the program reads are part of the pipeline state.
	for( uint32_t stream = 0; stream < VERTEX_STREAM_COUNT; ++stream )
	{
		uint32_t stride = 0;
		if( m_usedVertexStreams & ( 1 << stream ) )
		{
			stride = stream == METAL_VERTEX_STREAM_DUMMY ? sizeof( float ) * 4 : m_boundVertexStreams[stream].stride;
		}
		m_pipelineState.SetVertexStride( stream, stride );
	}

	m_pipelineStateChanges |= m_pipelineState.TakeChanges();
	if( m_pipelineStateChanges & m_metalContext->m_pipelineStates.GetGraphicsDependencies() )
	{
		m_renderPipelineStateOutdated = true;
	}
}

bool Tr2RenderContextAL::IsPipelineStateLoaded()
{
	UpdatePipelineStateChanges();
	if( !m_renderPipelineStateOutdated )
	{
		return true;
	}
	Tr2PipelineStateMetal pipelineState;
	if( !m_metalContext->m_pipelineStates.RequestGraphics( m_pipelineState.GetDescription(), pipelineState ) )
	{
		return false;
	}
	m_workQueue->SetRenderPipelineState( pipelineState.render );
	m_renderPipelineStateOutdated = false;
	return true;
}

void Tr2RenderContextAL::CheckDrawResources()
{
	UseResourceBindings();

	UpdatePipelineStateChanges();
	if( m_usesDummyVertexStream )
	{
		m_workQueue->SetVertexStream( METAL_VERTEX_STREAM_DUMMY, m_metalContext->GetDummyBuffer(), 0 );
	}

	const auto& description = m_pipelineState.GetDescription();
	if( m_renderPipelineStateOutdated )
	{
		Tr2PipelineStateMetal pipelineState;
		m_metalContext->m_pipelineStates.GetOrCreateGraphics( description, pipelineState );
		m_workQueue->SetRenderPipelineState( pipelineState.render );
		m_renderPipelineStateOutdated = false;
	}

	if( !m_pipelineStateChanges )
	{
		return;
	}
	TrinityALImpl::MetalUtils& utils = *m_metalContext->m_utils;

	if( m_pipelineStateChanges & ( Tr2PipelineStateDescriptionAL::DEPTH_STENCIL | Tr2PipelineStateDescriptionAL::ATTACHMENTS ) )
	{
		// Metal requires depth and stencil off when the depth-stencil target has none. The parts that are off keep
		// their defaults, so that they don't make more depth-stencil states.
		const MTLPixelFormat format = utils.GetMTLPixelFormat( PixelFormat( description.attachments.depthStencilFormat ) );
		const auto& source = description.depthStencil;
		Tr2PipelineStateDescriptionAL::DepthStencil depthStencil;
		depthStencil.depthEnable = source.depthEnable && TrinityALImpl::HasDepth( format );
		if( depthStencil.depthEnable )
		{
			depthStencil.depthWriteEnable = source.depthWriteEnable;
			depthStencil.depthFunc = source.depthFunc;
		}
		else
		{
			depthStencil.depthWriteEnable = 0;
		}
		if( source.stencilEnable && TrinityALImpl::HasStencil( format ) )
		{
			depthStencil.stencilEnable = 1;
			depthStencil.stencilReadMask = source.stencilReadMask;
			depthStencil.stencilWriteMask = source.stencilWriteMask;
			depthStencil.stencilFail = source.stencilFail;
			depthStencil.stencilDepthFail = source.stencilDepthFail;
			depthStencil.stencilPass = source.stencilPass;
			depthStencil.stencilFunc = source.stencilFunc;
		}
		m_workQueue->SetDepthStencilState( m_metalContext->GetDepthStencilState( depthStencil ) );
	}

	if( m_pipelineStateChanges & Tr2PipelineStateDescriptionAL::RASTERIZER )
	{
		const auto& rasterizer = description.rasterizer;
		m_workQueue->SetCullMode( utils.GetMTLCullMode( CullMode( rasterizer.cullMode ) ) );
		m_workQueue->SetFillMode( rasterizer.fillMode == FM_WIREFRAME ? MTLTriangleFillModeLines : MTLTriangleFillModeFill );
		// The tracker keeps the depth bias floats as their bits.
		float depthBias;
		float slopeScale;
		memcpy( &depthBias, &rasterizer.depthBias, sizeof( depthBias ) );
		memcpy( &slopeScale, &rasterizer.slopeScaledDepthBias, sizeof( slopeScale ) );
		m_workQueue->SetDepthBias( &depthBias, &slopeScale, nullptr );
		m_workQueue->SetDepthClipEnable( rasterizer.depthClipEnable != 0 );
	}

	m_pipelineStateChanges = 0;
}

// A compute pipeline state depends on the program only: the other changes wait for the next draw.
void Tr2RenderContextAL::ApplyComputePipelineState()
{
	m_pipelineStateChanges |= m_pipelineState.TakeChanges();
	if( m_pipelineStateChanges & Tr2PipelineStateDescriptionAL::PROGRAM )
	{
		Tr2PipelineStateMetal pipelineState;
		m_metalContext->m_pipelineStates.GetOrCreateCompute( m_pipelineState.GetDescription(), pipelineState );
		m_workQueue->SetComputePipelineState( pipelineState.compute );
		m_pipelineStateChanges &= ~Tr2PipelineStateDescriptionAL::PROGRAM;
	}
}

ALResult Tr2RenderContextAL::DrawPrimitive( uint32_t startVertex, uint32_t primitiveCount )
{
	auto vc = ComputeVertexCount( primitiveCount );

	CCP_STATS_ADD( primitiveCount, primitiveCount );
	CCP_STATS_ADD( vertexCount, vc );
	CCP_STATS_INC( sceneDrawcallCount );

	CheckDrawResources();

	m_workQueue->DrawPrimitives( m_metalPrimitiveInfo.metalPrimitiveType, vc, startVertex, 1 );

	return S_OK;
}

ALResult Tr2RenderContextAL::DrawPrimitiveUP( uint32_t primitiveCount,
											  const void* vertexStreamZeroData,
											  uint32_t vertexStreamZeroStride )
{
	auto vc = ComputeVertexCount( primitiveCount );

	CCP_STATS_ADD( primitiveCount, primitiveCount );
	CCP_STATS_ADD( vertexCount, vc );
	CCP_STATS_INC( sceneDrawcallCount );

	CheckDrawResources();

	return m_drawUPHelper.DrawPrimitiveUP(
		m_topology, primitiveCount, vertexStreamZeroData, vertexStreamZeroStride, *this, GetPrimaryRenderContext() );
}

ALResult Tr2RenderContextAL::DrawIndexedPrimitiveUP( uint32_t numVertices,
													 uint32_t primitiveCount,
													 const uint32_t* indexData,
													 const void* vertexStreamZeroData,
													 uint32_t vertexStreamZeroStride )
{
	CCP_STATS_ADD( primitiveCount, primitiveCount );
	CCP_STATS_ADD( vertexCount, numVertices );
	CCP_STATS_INC( sceneDrawcallCount );

	CheckDrawResources();

	return m_drawUPHelper.DrawIndexedPrimitiveUP( m_topology,
												  numVertices,
												  primitiveCount,
												  indexData,
												  vertexStreamZeroData,
												  vertexStreamZeroStride,
												  *this,
												  GetPrimaryRenderContext() );
}

ALResult Tr2RenderContextAL::DrawIndexedPrimitiveUP( uint32_t numVertices,
													 uint32_t primitiveCount,
													 const uint16_t* indexData,
													 const void* vertexStreamZeroData,
													 uint32_t vertexStreamZeroStride )
{
	CCP_STATS_ADD( primitiveCount, primitiveCount );
	CCP_STATS_ADD( vertexCount, numVertices );
	CCP_STATS_INC( sceneDrawcallCount );

	CheckDrawResources();

	return m_drawUPHelper.DrawIndexedPrimitiveUP( m_topology,
												  numVertices,
												  primitiveCount,
												  indexData,
												  vertexStreamZeroData,
												  vertexStreamZeroStride,
												  *this,
												  GetPrimaryRenderContext() );
}

ALResult Tr2RenderContextAL::RunComputeShader( unsigned groupDimX, unsigned groupDimY, unsigned groupDimZ )
{
	UseResourceBindings();
	ApplyComputePipelineState();

	m_workQueue->Dispatch( groupDimX, groupDimY, groupDimZ );

	return S_OK;
}

ALResult Tr2RenderContextAL::RunComputeShaderIndirect( Tr2BufferAL& indirectParams, unsigned offset )
{
	if( !indirectParams.IsValid() )
	{
		return E_FAIL;
	}

	UseResourceBindings();
	ApplyComputePipelineState();

	m_workQueue->Dispatch( indirectParams.m_buffer->GetMetalBuffer(), offset );

	return S_OK;
}

ALResult Tr2RenderContextAL::DispatchRays( Tr2RtPipelineStateAL& pipeline,
										   Tr2RtShaderTableAL& shaderTable,
										   const wchar_t* rayGenShader,
										   uint32_t width,
										   uint32_t height,
										   uint32_t depth )
{
	if( !pipeline.IsValid() )
	{
		return E_FAIL;
	}
	auto rayGen = pipeline.TrinityALImpl_GetObject()->GetRayGenIndex( rayGenShader );
	if( !rayGen )
	{
		return E_INVALIDARG;
	}
	if( @available( macOS 11.0, * ) )
	{
		// pass on shaderTable to bind it to the RayGen shader
		SetShaderProgram( pipeline.TrinityALImpl_GetObject()->GetShaderProgram( *rayGen ) );
		UseResourceBindings();
		m_workQueue->DispatchRays(
			pipeline.TrinityALImpl_GetObject(), shaderTable.TrinityALImpl_GetObject(), *rayGen, width, height, depth );
	}

	return S_OK;
}

ALResult Tr2RenderContextAL::SetRtPipelineState( Tr2RtPipelineStateAL& pipeline, const wchar_t* rayGenShader )
{
	if( !pipeline.IsValid() )
	{
		return E_INVALIDARG;
	}
	auto rayGen = pipeline.TrinityALImpl_GetObject()->GetRayGenIndex( rayGenShader );
	if( !rayGen )
	{
		return E_INVALIDARG;
	}
	return SetShaderProgram( pipeline.TrinityALImpl_GetObject()->GetShaderProgram( *rayGen ) );
}

ALResult Tr2RenderContextAL::SetConstants( const Tr2ConstantBufferAL& buffer,
										   ShaderType shaderType,
										   uint32_t registerIndex,
										   uint32_t maxRegisterCount )
{
	if( registerIndex >= METAL_CONST_BUFFER_COUNT )
	{
		return E_INVALIDARG;
	}

	buffer.m_buffer->SetConstants( shaderType, registerIndex, *this );

	return S_OK;
}

uint64_t Tr2RenderContextAL::UploadConstants( const void* data, size_t size )
{
	TrinityALImpl::ConstantBufferToken token;
	token.frame = 0;
	token.offset = 0;
	GetMetalWorkQueue()->UploadConstants( data, uint32_t( size ), token );
	return token.offset;
}

uint64_t Tr2RenderContextAL::UploadConstants( const Tr2ConstantBufferAL& buffer )
{
	if( buffer.m_buffer->m_buffer )
	{
		GetMetalWorkQueue()->UploadConstants(
			buffer.m_buffer->m_buffer, buffer.m_buffer->m_size, buffer.m_buffer->m_token );
		return buffer.m_buffer->m_token.offset;
	}
	return 0;
}

void Tr2RenderContextAL::SetReadOnlyDepth( bool enable )
{
	if( m_pipelineState.GetReadOnlyDepth() == enable )
	{
		return;
	}
	m_pipelineState.SetReadOnlyDepth( enable );

	if( !enable )
	{
		// We don't need to do anything special for READ -> WRITE transition
		return;
	}

	if( !m_boundDepthStencil.IsValid() )
	{
		return;
	}

	// JM - Blunt approach for now - barrier on render targets. Added proper resource tracking later (maybe).
	m_workQueue->RenderTargetBarrier();
}

bool Tr2RenderContextAL::GetReadOnlyDepth() const
{
	return m_pipelineState.GetReadOnlyDepth();
}

ALResult Tr2RenderContextAL::SetDepthStencil( const Tr2TextureAL& depthStencil )
{
	if( depthStencil == m_boundDepthStencil )
	{
		return S_OK;
	}

	id<MTLTexture> depthStencilTexture = depthStencil.m_texture->GetMetalTexture();

	if( depthStencil.IsValid() && depthStencilTexture == nullptr )
	{
		return E_INVALIDARG;
	}

	m_boundDepthStencil = depthStencil;

	m_workQueue->SetDepthStencilAttachment( depthStencilTexture );

	m_pipelineState.SetDepthStencilFormat( depthStencil.GetFormat() );
	TrackSampleDesc();
	return S_OK;
}

ALResult Tr2RenderContextAL::SetRenderTarget( const Tr2TextureAL& renderTarget, uint32_t slot, uint32_t slice )
{
	id<MTLTexture> renderTargetTexture = nil;
	if( renderTarget.m_texture->IsValid() )
	{
		renderTargetTexture = !m_pipelineState.GetSrgbWriteEnable() ?
			renderTarget.m_texture->GetMetalTexture() :
			renderTarget.m_texture->GetSRGBViewMetalTexture();
	}

	m_workQueue->SetRenderAttachments( renderTargetTexture, slot, slice );

	m_boundRenderTargets[slot] = { renderTarget, slice };

	if( m_boundRenderTargets[0].texture.IsValid() )
	{
		SetViewport(
			Tr2Viewport( m_boundRenderTargets[0].texture.GetWidth(), m_boundRenderTargets[0].texture.GetHeight() ) );
	}

	// The work queue binds the render targets up to the last one set, with gaps.
	uint32_t count = 0;
	for( uint32_t i = 0; i != MAX_RENDER_TARGET; ++i )
	{
		if( m_boundRenderTargets[i].texture.IsValid() )
		{
			count = i + 1;
		}
	}
	m_pipelineState.SetRenderTargetCount( count );
	m_pipelineState.SetRenderTargetFormat( slot, renderTarget.GetFormat() );
	TrackSampleDesc();

	return S_OK;
}

// A render pipeline state's sample count is that of render target 0, or of the depth-stencil target without one.
void Tr2RenderContextAL::TrackSampleDesc()
{
	const Tr2TextureAL& target =
		m_boundRenderTargets[0].texture.IsValid() ? m_boundRenderTargets[0].texture : m_boundDepthStencil;
	if( target.IsValid() )
	{
		m_pipelineState.SetSampleDesc( target.GetMsaaDesc() );
	}
}

ALResult Tr2RenderContextAL::CreateDevice( uint32_t Adapter,
										   Tr2WindowHandle hFocusWindow,
										   const Tr2PresentParametersAL& presentationParameters )
{
	m_isValid = true;
	m_workQueue = m_metalContext->GetPrimaryWorkQueue();
#if 0
	NSView *view = (NSView *)hFocusWindow;
#else
	NSView* view = (NSView*)presentationParameters.outputWindow;
#endif
	m_caMetalLayer = (CAMetalLayer*)view.layer;
	METAL_LOG( @"Creating device" );
	SetPresentParameters( Adapter, presentationParameters );

	if( m_events )
	{
		m_events->OnContextCreated( *this );
	}

	if( @available( macOS 11.0, * ) )
	{
		auto device = m_metalContext->GetDevice();
		bool isAppleSilicon = [device supportsFamily:MTLGPUFamilyMac2] && [device supportsFamily:MTLGPUFamilyApple7];
		bool raytracingAvailable = device.supportsRaytracing && isAppleSilicon;
		m_caps.m_supportsRaytracing = raytracingAvailable;
		if( m_caps.m_supportsRaytracing )
		{
			CCP_LOGNOTICE( "Device supports raytracing" );
		}
		else
		{
			CCP_LOGNOTICE( "Device does not support raytracing" );
		}
	}
	return S_OK;
}

PixelFormat Tr2RenderContextAL::GetBackBufferFormat() const
{
	return m_defaultBackBuffer.GetFormat();
}

ALResult Tr2RenderContextAL::SetPresentParameters( unsigned adapter,
												   const Tr2PresentParametersAL& presentationParameters )
{
	TrinityALImpl::MetalContext* metalContext = GetMetalContext();
#if 0
	m_caMetalLayer.device               = metalContext->GetDevice();
	m_caMetalLayer.pixelFormat          = metalContext->m_utils->GetMTLPixelFormat(PIXEL_FORMAT_B8G8R8A8_UNORM);
	// This will assert if the value is not 2 or 3
	m_caMetalLayer.maximumDrawableCount = presentationParameters.backBufferCount;
	m_caMetalLayer.drawableSize         = CGSizeMake(presentationParameters.mode.width, presentationParameters.mode.height);
	m_caMetalLayer.framebufferOnly      = false;
	m_caMetalLayer.wantsExtendedDynamicRangeContent = false;
	id<CAMetalDrawable> drawable = m_caMetalLayer.nextDrawable;
	id<MTLTexture> drawableTexture = drawable.texture;
#endif

	m_presentParameters = presentationParameters;
	if( m_presentParameters.mode.format == PIXEL_FORMAT_UNKNOWN )
	{
		m_presentParameters.mode.format = PIXEL_FORMAT_B8G8R8A8_UNORM;
	}
	m_swapChain.m_swapChain->Create( presentationParameters.outputWindow, *this );

	NSView* view = (NSView*)presentationParameters.outputWindow;
	if( view.layer && [view.layer isKindOfClass:CAMetalLayer.class] )
	{
		( (CAMetalLayer*)view.layer ).displaySyncEnabled =
			presentationParameters.presentInterval == Tr2RenderContextEnum::PRESENT_INTERVAL_IMMEDIATE ? NO : YES;
	}
	m_defaultBackBuffer = m_swapChain.GetBackBuffer();

	// Set a default viewport based around this
	m_workQueue->SetViewport( 0.0, 0.0, m_defaultBackBuffer.GetWidth(), m_defaultBackBuffer.GetHeight(), 0.0, 1.0 );

	ResetRenderTargets();
	SetRenderTarget( m_defaultBackBuffer );
	Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0, 0, 0 );

	return S_OK;
}

const Tr2CapsAL& Tr2RenderContextAL::GetCaps() const
{
	return m_caps;
}

ALResult Tr2RenderContextAL::BeginScene()
{
	m_workQueue->BeginFrame();
	ResetRenderTargets();
	return S_OK;
}

ALResult Tr2RenderContextAL::EndScene()
{
	m_workQueue->EndFrame();

	m_vertexLayout = Tr2VertexLayoutAL();
	m_shaderProgram = Tr2ShaderProgramAL();
	m_pipelineState.SetVertexLayout( m_vertexLayout );
	m_pipelineState.SetShaderProgram( m_shaderProgram );
	m_usedVertexStreamsOutdated = true;
	m_bindings.Discard();

	return S_OK;
}

ALResult Tr2RenderContextAL::Present()
{
	m_swapChain.Present( *this );
	m_defaultBackBuffer = m_swapChain.GetBackBuffer();

	ResetRenderTargets();

	return S_OK;
}

bool Tr2RenderContextAL::IsValid()
{
	return m_isValid;
}

ALResult Tr2RenderContextAL::SetVertexLayout( const Tr2VertexLayoutAL& layout )
{
	m_vertexLayout = layout;
	m_pipelineState.SetVertexLayout( layout );
	m_usedVertexStreamsOutdated = true;

	return S_OK;
}

ALResult Tr2RenderContextAL::SetShaderProgram( const Tr2ShaderProgramAL& shaderProgram )
{
	if( m_shaderProgram == shaderProgram )
	{
		return S_OK;
	}

	m_shaderProgram = shaderProgram;
	m_pipelineState.SetShaderProgram( shaderProgram );
	m_usedVertexStreamsOutdated = true;

	m_workQueue->SetProgramResources( shaderProgram.m_program->GetThreadGroupSize(), shaderProgram.m_program->GetResourceMasks() );

	m_bindings.SetProgram( shaderProgram.IsValid() ? shaderProgram.TrinityALImpl_GetObject() : nullptr );

	return S_OK;
}

ALResult Tr2RenderContextAL::SetRenderState( RenderState state, uint32_t value )
{
	if( m_pipelineState.SetRenderState( state, value ) )
	{
		if( state == RS_SRGBWRITEENABLE )
		{
			// Render targets are bound through their sRGB views while sRGB writes are on.
			for( unsigned i = 0; i != MAX_RENDER_TARGET; ++i )
			{
				if( m_boundRenderTargets[i].texture.IsValid() )
				{
					auto& texture = *m_boundRenderTargets[i].texture.m_texture;
					id<MTLTexture> renderTargetTexture =
						m_pipelineState.GetSrgbWriteEnable() ? texture.GetSRGBViewMetalTexture() : texture.GetMetalTexture();
					m_workQueue->SetRenderAttachments( renderTargetTexture, i, m_boundRenderTargets[i].slice );
				}
			}
		}
		return S_OK;
	}

	switch( state )
	{
	case RS_STENCILREF:
		m_workQueue->SetStencilRefValue( value );
		return S_OK;
	case RS_BLENDFACTOR:
		m_workQueue->SetBlendColor( value );
		return S_OK;
	case RS_ALPHATESTENABLE:
	case RS_ALPHAREF:
	case RS_ALPHAFUNC:
	case RS_CLIPPING:
	case RS_CLIPPLANEENABLE:
		return S_OK;
	default:
		return E_INVALIDARG;
	}
}

ALResult Tr2RenderContextAL::SetRenderStates( const uint32_t* stateValuePairs, uint32_t count )
{
	for( uint32_t i = 0; ( count != 0 && i != count ) || ( count == 0 && *stateValuePairs ); ++i, stateValuePairs += 2 )
	{
		SetRenderState( static_cast<RenderState>( stateValuePairs[0] ), stateValuePairs[1] );
	}
	return S_OK;
}

ALResult Tr2RenderContextAL::SetSrv( Tr2RenderContextEnum::ShaderType stage,
									 uint32_t registerIndex,
									 const Tr2BufferAL& buffer ) throw()
{
	return m_bindings.SetSrv( stage, registerIndex, buffer );
}

ALResult Tr2RenderContextAL::SetSrv( Tr2RenderContextEnum::ShaderType stage,
									 uint32_t registerIndex,
									 const Tr2TextureAL& texture,
									 Tr2RenderContextEnum::ColorSpace colorSpace ) throw()
{
	return m_bindings.SetSrv( stage, registerIndex, texture, colorSpace );
}

ALResult Tr2RenderContextAL::SetUav( Tr2RenderContextEnum::ShaderType stage,
									 uint32_t registerIndex,
									 const Tr2BufferAL& buffer ) throw()
{
	return m_bindings.SetUav( stage, registerIndex, buffer );
}

ALResult Tr2RenderContextAL::SetUav( Tr2RenderContextEnum::ShaderType stage,
									 uint32_t registerIndex,
									 const Tr2TextureAL& texture,
									 uint32_t mip ) throw()
{
	return m_bindings.SetUav( stage, registerIndex, texture, mip );
}

ALResult Tr2RenderContextAL::SetSrvHeapView( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex ) throw()
{
	return m_bindings.SetSrvHeapView( stage, registerIndex );
}

ALResult Tr2RenderContextAL::SetUavHeapView( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex ) throw()
{
	return m_bindings.SetUavHeapView( stage, registerIndex );
}

ALResult Tr2RenderContextAL::SetSamplerHeapView( Tr2RenderContextEnum::ShaderType stage,
												 uint32_t registerIndex ) throw()
{
	return m_bindings.SetSamplerHeapView( stage, registerIndex );
}

ALResult Tr2RenderContextAL::SetSampler( Tr2RenderContextEnum::ShaderType stage,
										 uint32_t registerIndex,
										 const Tr2SamplerStateAL& sampler ) throw()
{
	return m_bindings.SetSampler( stage, registerIndex, sampler );
}

ALResult Tr2RenderContextAL::ResetResourceBindings() throw()
{
	return m_bindings.Reset();
}

ALResult Tr2RenderContextAL::UseResourceBindings() throw()
{
	if( !m_bindings.GetProgram() )
	{
		return S_OK;
	}

	return m_bindings.Commit( *this );
}

ALResult Tr2RenderContextAL::SetViewport( const Tr2Viewport& viewport )
{
	m_viewport = viewport;
	TrinityALImpl::MetalContext* metalContext = GetMetalContext();
	m_workQueue->SetViewport(
		viewport.m_x, viewport.m_y, viewport.m_width, viewport.m_height, viewport.m_minZ, viewport.m_maxZ );
	return S_OK;
}

ALResult Tr2RenderContextAL::GetViewport( Tr2Viewport& viewport )
{
	viewport = m_viewport;
	return S_OK;
}

long Tr2RenderContextAL::GetTotalVideoMemory()
{
	return 0;
}

ALResult Tr2RenderContextAL::PushRenderTarget( uint32_t slot )
{
	CCP_ASSERT( slot < MAX_RENDER_TARGET );
	if( slot >= MAX_RENDER_TARGET )
	{
		return E_INVALIDARG;
	}

	m_stackRT[slot].push( m_boundRenderTargets[slot] );
	return S_OK;
}

ALResult Tr2RenderContextAL::PopRenderTarget( uint32_t slot )
{
	CCP_ASSERT( slot < MAX_RENDER_TARGET );
	if( slot >= MAX_RENDER_TARGET )
	{
		return E_INVALIDARG;
	}
	CCP_ASSERT( !m_stackRT[slot].empty() );
	if( m_stackRT[slot].empty() )
	{
		return E_FAIL;
	}

	auto rt = m_stackRT[slot].top();
	m_stackRT[slot].pop();

	return SetRenderTarget( rt.texture, slot, rt.slice );
}

ALResult Tr2RenderContextAL::PushDepthStencil()
{
	m_stackDS.push( m_boundDepthStencil );
	return S_OK;
}

ALResult Tr2RenderContextAL::PopDepthStencil()
{
	CCP_ASSERT( !m_stackDS.empty() );

	if( m_stackDS.empty() )
	{
		return E_FAIL;
	}

	auto ds = m_stackDS.top();
	m_stackDS.pop();

	// Popping implicitly sets the current depth stencil attachment attachment to this one
	return SetDepthStencil( ds );
}

ALResult Tr2RenderContextAL::GetRenderTargetSize( uint32_t& width, uint32_t& height, uint32_t slot )
{
	if( slot >= MAX_RENDER_TARGET )
	{
		return E_FAIL;
	}
	if( !m_boundRenderTargets[slot].texture.IsValid() )
	{
		return E_INVALIDCALL;
	}
	else
	{
		width = m_boundRenderTargets[slot].texture.GetWidth();
		height = m_boundRenderTargets[slot].texture.GetHeight();
	}
	return S_OK;
}

void Tr2RenderContextAL::ResetRenderTargets()
{
	Tr2TextureAL nullTex;
	SetDepthStencil( nullTex );
	//ResourceBarrierDx12( TrinityALImpl::Transition( m_defaultBackBuffer.m_texture->GetResourceDx12(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET ) );

	// Setting a default render target here means we will get unoptimal depth only ed
	SetRenderTarget( m_defaultBackBuffer );
	for( uint32_t i = 1; i < METAL_MAX_RENDER_TARGETS; ++i )
	{
		SetRenderTarget( nullTex, i );
	}
}

void Tr2RenderContextAL::ReleaseDeviceResources()
{
	for( unsigned i = 0; i != MAX_RENDER_TARGET; ++i )
	{
		m_boundRenderTargets[i] = {};
	}
	m_boundDepthStencil = Tr2TextureAL();

	m_defaultBackBuffer = Tr2TextureAL();
}

void Tr2RenderContextAL::AddGpuMarker( const char* )
{
}

void Tr2RenderContextAL::PushGpuMarker( const char* name )
{
	m_workQueue->PushDebugGroup( name );
}

void Tr2RenderContextAL::PopGpuMarker()
{
	m_workQueue->PopDebugGroup();
}

ALResult Tr2RenderContextAL::GetGpuStateMarker( Tr2RenderContextEnum::RenderContextStatus&, std::string& ) const
{
	return E_FAIL;
}

void Tr2RenderContextAL::RenderPassHint( const Tr2ColorAttachment& rt0, const Tr2DepthAttachment& depth )
{
	TrinityALImpl::MetalRenderPassHint hint;
	hint.depth = { MTLLoadAction( depth.load ), MTLStoreAction( depth.store ), depth.clearValue };
	hint.color[0] = { MTLLoadAction( rt0.load ), MTLStoreAction( rt0.store ), MakeClearColor( rt0.clearColor ) };
	for( int i = 1; i < METAL_MAX_RENDER_TARGETS; ++i )
	{
		hint.color[i] = { MTLLoadActionDontCare, MTLStoreActionDontCare };
	}
	m_workQueue->RenderPassHint( hint );
}

void Tr2RenderContextAL::RenderPassHint( const Tr2ColorAttachment& rt0,
										 const Tr2ColorAttachment& rt1,
										 const Tr2DepthAttachment& depth )
{
	TrinityALImpl::MetalRenderPassHint hint;
	hint.depth = { MTLLoadAction( depth.load ), MTLStoreAction( depth.store ), depth.clearValue };
	hint.color[0] = { MTLLoadAction( rt0.load ), MTLStoreAction( rt0.store ), MakeClearColor( rt0.clearColor ) };
	hint.color[1] = { MTLLoadAction( rt1.load ), MTLStoreAction( rt1.store ), MakeClearColor( rt1.clearColor ) };
	for( int i = 2; i < METAL_MAX_RENDER_TARGETS; ++i )
	{
		hint.color[i] = { MTLLoadActionDontCare, MTLStoreActionDontCare };
	}
	m_workQueue->RenderPassHint( hint );
}

void Tr2RenderContextAL::EndRenderPassHint()
{
	m_workQueue->EndRenderPassHint();
}

Tr2UpscalingAL::Result Tr2RenderContextAL::EnableUpscaling( Tr2UpscalingAL::Technique tech,
															Tr2UpscalingAL::Setting setting,
															bool frameGeneration,
															uint32_t adapter )
{
	if( m_upscalingTechnique )
	{
		delete m_upscalingTechnique;
		m_upscalingTechnique = nullptr;
	}

	if( tech == Tr2UpscalingAL::Technique::NONE )
	{
		return Tr2UpscalingAL::Result::OK;
	}

	// find the technique
	auto supportedTechnique = std::find( TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES.begin(),
										 TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES.end(),
										 tech );
	if( supportedTechnique == TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES.end() )
	{
		return Tr2UpscalingAL::Result::TECHNIQUE_NOT_SUPPORTED;
	}

	m_upscalingTechnique = TrinityALImpl::CreateUpscalingTechnique( *this, tech, setting, frameGeneration, adapter );
	if( m_upscalingTechnique == nullptr )
	{
		return Tr2UpscalingAL::Result::TECHNIQUE_NOT_SUPPORTED;
	}

	return Tr2UpscalingAL::Result::OK;
}

Tr2UpscalingContextAL* Tr2RenderContextAL::GetUpscalingContext( uint32_t upscalingContextID ) const
{
	if( m_upscalingTechnique == nullptr )
	{
		return nullptr;
	}

	return m_upscalingTechnique->GetContext( upscalingContextID );
}

Tr2UpscalingContextAL* Tr2RenderContextAL::CreateUpscalingContext( Tr2UpscalingAL::UpscalingContextParams params,
																   uint32_t existingContext )
{
	if( m_upscalingTechnique == nullptr )
	{
		return nullptr;
	}

	return m_upscalingTechnique->CreateContext( params, existingContext );
}

void Tr2PrimaryRenderContextAL::DeleteUpscalingContext( uint32_t contextID )
{
	if( m_upscalingTechnique == nullptr )
	{
		return;
	}

	return m_upscalingTechnique->DeleteContext( contextID );
}

std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>>
	Tr2RenderContextAL::GetSupportedUpscalingTechniques( uint32_t adapter )
{
	Tr2UpscalingAL::Technique activeTechnique = Tr2UpscalingAL::Technique::NONE;
	if( m_upscalingTechnique )
	{
		Tr2UpscalingAL::Setting setting;
		bool framegeneration;
		m_upscalingTechnique->GetState( activeTechnique, setting, framegeneration );
	}

	std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>> supportedTechniques;
	for( auto& technique : TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES )
	{
		if( technique == activeTechnique && m_upscalingTechnique )
		{
			uint32_t allSettings = 0;

			for( auto& setting : m_upscalingTechnique->GetAvailableSettings() )
			{
				allSettings |= setting;
			}

			supportedTechniques.push_back(
				{ technique, allSettings, m_upscalingTechnique->SupportsFrameGeneration() } );
			continue;
		}

		auto tech = TrinityALImpl::CreateUpscalingTechnique(
			*this, technique, Tr2UpscalingAL::Setting::NATIVE, false, adapter );
		if( tech )
		{
			uint32_t allSettings = 0;

			for( auto& setting : tech->GetAvailableSettings() )
			{
				allSettings |= setting;
			}

			supportedTechniques.push_back( { technique, allSettings, tech->SupportsFrameGeneration() } );
			tech = nullptr;
		}

		if( tech )
		{
			tech = nullptr;
		}
	}
	return supportedTechniques;
}

Tr2UpscalingAL::UpscalingInfo Tr2RenderContextAL::GetUpscalingInfo( uint32_t upscalingContextID ) const
{
	auto context = GetUpscalingContext( upscalingContextID );
	Tr2UpscalingAL::UpscalingInfo info = Tr2UpscalingAL::UpscalingInfo();

	if( context != nullptr )
	{
		info.temporal = m_upscalingTechnique->IsTemporal();
		info.upscalingAmount = context->GetUpscalingAmount();
		info.mipLevelBias = context->GetMipLevelBias( info.temporal );
		info.hasSharpening = context->HasSharpening();
		context->GetJitter( info.jitterX, info.jitterY );
		context->GetRenderDimensions( info.renderWidth, info.renderHeight );
		context->GetDisplayDimensions( info.displayWidth, info.displayHeight );
		m_upscalingTechnique->GetState( info.technique, info.setting, info.frameGeneration );
	}
	return info;
}

void Tr2RenderContextAL::GetUpscalingSetup( Tr2UpscalingAL::Technique& technique,
											Tr2UpscalingAL::Setting& setting,
											bool& framegeneration,
											bool& temporal ) const
{
	if( m_upscalingTechnique )
	{
		m_upscalingTechnique->GetState( technique, setting, framegeneration );
		temporal = m_upscalingTechnique->IsTemporal();
		return;
	}
	technique = Tr2UpscalingAL::Technique::NONE;
	setting = Tr2UpscalingAL::Setting::NATIVE;
	framegeneration = false;
	temporal = false;
}

void Tr2RenderContextAL::MarkFrameEvent( Tr2RenderContextEnum::FrameEvent frameEvent )
{
	if( m_upscalingTechnique == nullptr )
	{
		return;
	}

	return m_upscalingTechnique->MarkFrameEvent( frameEvent );
}
ALResult Tr2RenderContextAL::UseResources( Tr2UseResourceDestination dest,
										   Tr2GpuUsage::Type usage,
										   const Tr2BindlessResourcesAL& resources )
{
	if( resources.m_textures.empty() && resources.m_buffers.empty() )
	{
		return S_OK;
	}
	if( @available( macOS 13.0, * ) )
	{

		std::vector<__unsafe_unretained id<MTLResource>> mtlResources;
		mtlResources.reserve( resources.m_textures.size() * 2 + resources.m_buffers.size() );

		auto CopyMtlResources = [&mtlResources, &resources]( uint64_t encoderIndex ) {
			for( auto& tex : resources.m_textures )
			{
				if( tex->IsValid() && tex->m_usedInEncoder != encoderIndex )
				{
					tex->m_usedInEncoder = encoderIndex;
					__unsafe_unretained auto t0 = tex->m_mtlTexture;
					if( t0 )
					{
						mtlResources.push_back( t0 );
					}
					__unsafe_unretained auto t1 = tex->m_mtlTextureSRGBView;
					if( t1 && t1 != t0 )
					{
						mtlResources.push_back( t1 );
					}
				}
			}
			for( auto& buffer : resources.m_buffers )
			{
				if( buffer->IsValid() && buffer->m_usedInEncoder != encoderIndex )
				{
					buffer->m_usedInEncoder = encoderIndex;
					__unsafe_unretained auto t0 = buffer->m_mtlBuffer;
					if( t0 )
					{
						mtlResources.push_back( t0 );
					}
				}
			}
		};
		if( dest == Tr2UseResourceDestination::RENDER )
		{
			auto encoder = m_workQueue->GetRenderEncoder();
			CopyMtlResources( m_workQueue->GetCurrentEncoderIndex() );
			[encoder
				useResources:mtlResources.data()
					   count:NSUInteger( mtlResources.size() )
					   usage:usage == Tr2GpuUsage::UNORDERED_ACCESS ? MTLResourceUsageRead | MTLResourceUsageWrite :
																	  MTLResourceUsageRead];
		}
		else
		{
			auto encoder = m_workQueue->GetComputeEncoder();
			CopyMtlResources( m_workQueue->GetCurrentEncoderIndex() );
			[encoder
				useResources:mtlResources.data()
					   count:NSUInteger( mtlResources.size() )
					   usage:usage == Tr2GpuUsage::UNORDERED_ACCESS ? MTLResourceUsageRead | MTLResourceUsageWrite :
																	  MTLResourceUsageRead];
		}
		m_workQueue->ReleaseEncoder( false );
	}
	return S_OK;
}

ALResult Tr2RenderContextAL::UseAccelerationStructure( Tr2RtTopLevelAccelerationStructureAL tlas )
{
	if( @available( macOS 11.0, * ) )
	{
		id<MTLAccelerationStructure> accelerationStructure =
			tlas.TrinityALImpl_GetObject()->GetInstanceAccelerationStructure();

		auto computeEncoder = m_workQueue->GetComputeEncoder();

		[computeEncoder useResource:accelerationStructure usage:MTLResourceUsageRead];

		m_workQueue->ReleaseEncoder( false );

		return S_OK;
	}
	return E_FAIL;
}

ALResult Tr2RenderContextAL::UseConstantBuffer( id<MTLBuffer> constantBuffer )
{
	if( @available( macOS 11.0, * ) )
	{
		auto computeEncoder = m_workQueue->GetComputeEncoder();

		[computeEncoder useResource:constantBuffer usage:MTLResourceUsageRead];

		m_workQueue->ReleaseEncoder( false );

		return S_OK;
	}
	return E_FAIL;
}

bool Tr2RenderContextAL::SupportsBindlessTextures() const
{
	if( @available( macOS 13.0, * ) )
	{
		if( !m_metalContext || !m_metalContext->GetDevice() )
		{
			return false;
		}
		return m_metalContext->GetDevice().argumentBuffersSupport == MTLArgumentBuffersTier2;
	}
	return false;
}

uint64_t Tr2RenderContextAL::GetRecordingFrameNumber() const
{
	return m_metalContext->GetRecordingFrameNumber();
}

uint64_t Tr2RenderContextAL::GetRenderedFrameNumber() const
{
	return m_metalContext->GetRenderedFrameNumber();
}

void Tr2RenderContextAL::ReleaseLater( id<NSObject> obj )
{
	m_metalContext->ReleaseLater( obj );
}

void Tr2BindlessResourcesAL::Add( const Tr2TextureAL& texture )
{
	m_textures.push_back( texture.TrinityALImpl_GetObject() );
}

void Tr2BindlessResourcesAL::Add( const Tr2BufferAL& buffer )
{
	m_buffers.push_back( buffer.TrinityALImpl_GetObject() );
}

void Tr2BindlessResourcesAL::Add( const Tr2BindlessResourcesAL& resources )
{
	m_textures.insert( end( m_textures ), begin( resources.m_textures ), end( resources.m_textures ) );
	m_buffers.insert( end( m_buffers ), begin( resources.m_buffers ), end( resources.m_buffers ) );
}

void Tr2BindlessResourcesAL::Clear()
{
	m_textures.clear();
	m_buffers.clear();
}


#endif
