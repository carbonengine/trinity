// Copyright © 2023 CCP ehf.

#pragma once
#ifndef Tr2RenderContextDx11_h_
#define Tr2RenderContextDx11_h_


#include <vector>

#include <d3d11_1.h>

#include "../Tr2RenderContextEnum.h"
#include "../Tr2DrawUPHelper.h"
#include "../include/Tr2ConstantBufferAL.h"
#include "../include/Tr2BufferAL.h"
#include "../include/Tr2SamplerStateAL.h"
#include "../include/Tr2TextureAL.h"
#include "../include/Tr2ShaderAL.h"
#include "../include/Tr2ShaderProgramAL.h"
#include "../include/Tr2VertexLayoutAL.h"
#include "../include/Tr2RenderPassAL.h"
#include "../include/Tr2RtTopLevelAccelerationStructureAL.h"


class Tr2ConstantBufferAL;
struct ITr2RenderContextEvents;

class Tr2RtPipelineStateAL;
class Tr2RtShaderTableAL;
struct Tr2Viewport;


#if ( TRINITY_PLATFORM == TRINITY_DIRECTX11 )

#include "../Tr2PipelineStateTrackerAL.h"
#include "Tr2PipelineStateCacheDx11.h"
#include "Tr2ResourceBindingsDx11.h"
#include "Tr2ShaderProgramALDx11.h"


class Tr2BindlessResourcesAL
{
public:
	void Add( const Tr2TextureAL& )
	{
	}
	void Add( const Tr2BufferAL& )
	{
	}
	void Add( const Tr2BindlessResourcesAL& )
	{
	}
	void Clear()
	{
	}
};

// -------------------------------------------------------------
// Description:
//   See http://carbon/wiki/Tr2RenderContext
// -------------------------------------------------------------
class Tr2RenderContextAL
{
public:
	Tr2RenderContextAL() throw();
	~Tr2RenderContextAL() throw();
	void Destroy() throw();

	static void SetPrimaryRenderContext( Tr2PrimaryRenderContextAL* );
	static Tr2PrimaryRenderContextAL& GetPrimaryRenderContext();
	static Tr2PrimaryRenderContextAL* GetPrimaryRenderContextPointer();

	ALResult BeginScene() throw();
	ALResult EndScene()
	{
		return S_OK;
	}

	bool IsValid() const throw();

	void ReleaseDeviceResources() throw();


	ALResult SetStreamSource(
		uint32_t stream,
		const Tr2BufferAL& buffer,
		uint32_t offset,
		uint32_t stride ) throw();
	ALResult SetIndices( const Tr2BufferAL& buffer ) throw();
	ALResult SetIndices( const Tr2BufferAL& buffer, uint32_t stride ) throw();
	ALResult ClearUav( const Tr2BufferAL& buffer, const float values[4] ) throw();
	ALResult ClearUav( const Tr2BufferAL& buffer, const uint32_t values[4] ) throw();

	ALResult CopySubBuffer(
		Tr2BufferAL& dest,
		uint32_t destOffset,
		Tr2BufferAL& src,
		uint32_t offset,
		uint32_t length );

	ALResult SetTopology( Tr2RenderContextEnum::Topology topology ) throw();
	ALResult SetVertexLayout( const Tr2VertexLayoutAL& layout ) throw();
	ALResult SetShaderProgram( const Tr2ShaderProgramAL& shader ) throw();

	ALResult ClearUav( const Tr2TextureAL& rt, uint32_t mipLevel, const float values[4] ) throw();
	ALResult ClearUav( const Tr2TextureAL& rt, uint32_t mipLevel, const uint32_t values[4] ) throw();

	ALResult SetSrv( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2BufferAL& buffer ) throw();
	ALResult SetSrv( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2TextureAL& texture, Tr2RenderContextEnum::ColorSpace colorSpace = Tr2RenderContextEnum::COLOR_SPACE_LINEAR ) throw();
	ALResult SetUav( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2BufferAL& buffer ) throw();
	ALResult SetUav( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2TextureAL& texture, uint32_t mip = 0 ) throw();
	ALResult SetSrvHeapView( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex ) throw();
	ALResult SetUavHeapView( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex ) throw();
	ALResult SetSamplerHeapView( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex ) throw();
	ALResult SetSampler( Tr2RenderContextEnum::ShaderType stage, uint32_t registerIndex, const Tr2SamplerStateAL& sampler ) throw();

	ALResult ResetResourceBindings() throw();

	ALResult DrawIndexedPrimitive(
		uint32_t numVertices,
		uint32_t startIndex,
		uint32_t primitiveCount,
		uint32_t minimumIndex = 0 ) throw();

	ALResult DrawPrimitive( uint32_t startVertex, uint32_t primitiveCount ) throw();

	ALResult DrawIndexedInstanced(
		uint32_t numVertices,
		uint32_t startIndex,
		uint32_t primitiveCount,
		uint32_t numInstances ) throw();
	ALResult DrawIndexedInstanced(
		uint32_t indexCountPerInstance,
		uint32_t instanceCount,
		uint32_t startIndexLocation,
		int32_t baseVertexLocation,
		uint32_t startInstanceLocation ) throw();
	ALResult DrawInstanced(
		uint32_t vertexCountPerInstance,
		uint32_t instanceCount,
		uint32_t startVertexLocation,
		uint32_t startInstanceLocation ) throw();

	ALResult DrawIndexedInstancedIndirect( Tr2BufferAL& params, uint32_t offset ) throw();
	ALResult DrawInstancedIndirect( Tr2BufferAL& params, uint32_t offset ) throw();

	// Whether the graphics pipeline state for the current state is ready, for draws that can be skipped until it is.
	// Call it after setting all the state the draw uses. If it is ready, it is bound, so the draw doesn't look it up
	// again. If not, its creation is queued for the pipeline state workers, and drawing anyway would wait for it.
	bool IsPipelineStateLoaded();

	ALResult DrawIndexedPrimitiveUP(
		uint32_t numVertices,
		uint32_t primitiveCount,
		const uint32_t* indexData,
		const void* vertexStreamZeroData,
		uint32_t vertexStreamZeroStride ) throw();

	ALResult DrawIndexedPrimitiveUP(
		uint32_t numVertices,
		uint32_t primitiveCount,
		const uint16_t* indexData,
		const void* vertexStreamZeroData,
		uint32_t vertexStreamZeroStride ) throw();

	ALResult DrawPrimitiveUP(
		uint32_t primitiveCount,
		const void* vertexStreamZeroData,
		uint32_t VertexStreamZeroStride ) throw();

	ALResult RunComputeShader( unsigned groupDimX, unsigned groupDimY, unsigned groupDimZ ) throw();
	ALResult RunComputeShaderIndirect( Tr2BufferAL& indirectParams, unsigned offset ) throw();

	ALResult DispatchRays( Tr2RtPipelineStateAL& pipeline, Tr2RtShaderTableAL& shaderTable, const wchar_t* rayGenShader, uint32_t width, uint32_t height, uint32_t depth );
	ALResult SetRtPipelineState( Tr2RtPipelineStateAL& pipeline, const wchar_t* rayGenShader );

	ALResult SetRenderState( Tr2RenderContextEnum::RenderState state, uint32_t value ) throw();

	ALResult SetRenderStates( const uint32_t* stateValuePairs, uint32_t count ) throw();

	ALResult SetConstants(
		const Tr2ConstantBufferAL& buffer,
		Tr2RenderContextEnum::ShaderType constantType,
		uint32_t registerIndex,
		uint32_t unusedArgument = 0 ) throw();

	// Set a depth stencil.  Ideally you'd set renderTarget and depthStencil at the same time.
	ALResult SetDepthStencil( const Tr2TextureAL& depthStencil ) throw();
	void SetReadOnlyDepth( bool enable ) throw();
	bool GetReadOnlyDepth() const;
	ALResult SetRenderTarget( const Tr2TextureAL& renderTarget, uint32_t slot = 0, uint32_t slice = 0 ) throw();

	void RenderPassHint( const Tr2ColorAttachment& rt0, const Tr2DepthAttachment& depth );
	void RenderPassHint( const Tr2ColorAttachment& rt0, const Tr2ColorAttachment& rt1, const Tr2DepthAttachment& depth );

	static void DestroyMainThreadRenderContext();

	// Helper function to clear the current primary backbuffer, depth and/or stencil.
	ALResult Clear(
		uint32_t clearFlags,
		uint32_t color,
		float depth,
		uint32_t stencil = 0,
		uint32_t slot = 0 ) throw();

	ALResult SetViewport( const Tr2Viewport& viewport ) throw();
	ALResult GetViewport( Tr2Viewport& viewport ) throw();

	ALResult PushRenderTarget( uint32_t slot = 0 ) throw();
	ALResult PopRenderTarget( uint32_t slot = 0 ) throw();
	ALResult PushDepthStencil() throw();
	ALResult PopDepthStencil() throw();
	ALResult GetRenderTargetSize( uint32_t& width, uint32_t& height, uint32_t slot = 0 ) throw();

	Tr2RenderContextEnum::PixelFormat GetBackBufferFormat() const throw();

	static const uint32_t SHADER_TYPE_MASK =
		( 1 << Tr2RenderContextEnum::VERTEX_SHADER ) |
		( 1 << Tr2RenderContextEnum::PIXEL_SHADER ) |
		( 1 << Tr2RenderContextEnum::COMPUTE_SHADER ) |
		( 1 << Tr2RenderContextEnum::GEOMETRY_SHADER ) |
		( 1 << Tr2RenderContextEnum::HULL_SHADER ) |
		( 1 << Tr2RenderContextEnum::DOMAIN_SHADER );

	// Debug helpers
	size_t GetStackSizeRT( uint32_t RT = 0 ) const
	{
		return m_stackRT[RT].size();
	}
	size_t GetStackSizeDS() const
	{
		return m_stackDS.size();
	}

	// Set of variables that are the first thing we need in ApplyShadowState, keep them
	// close for the cache -- don't put renderstates, renderStateEmulation or m_esm
	// in between.

	void AddGpuMarker( const char* marker );
	void PushGpuMarker( const char* marker );
	void PopGpuMarker();
	ALResult GetGpuStateMarker( Tr2RenderContextEnum::RenderContextStatus& status, std::string& marker ) const;

	ALResult UseResources( Tr2UseResourceDestination dest, Tr2GpuUsage::Type usage, const Tr2BindlessResourcesAL& resources );
	ALResult UseAccelerationStructure( Tr2RtTopLevelAccelerationStructureAL tlas );

public:
	CComPtr<ID3D11DeviceContext> m_context;

protected:
	// Opens and closes GPU marker regions on m_context. Null unless /gpuMarkers=1 is set and a device exists.
	CComPtr<ID3DUserDefinedAnnotation> m_annotation;

private:
	// The state pipeline states are made from.
	Tr2PipelineStateTrackerAL m_pipelineState;
	// The pipeline state bound to m_context.
	Tr2PipelineStateDx11 m_boundPipelineState;
	// The pipeline state must be looked up and bound again, even if the description didn't change.
	bool m_pipelineStateOutdated = true;
	// Passed with the depth-stencil state, but not part of it.
	uint32_t m_stencilRef = 0;

	Tr2ResourceBindings m_bindings;

	ALResult UseResourceBindings() throw();

	Tr2RenderContextEnum::Topology m_topology;
	Tr2RenderContextEnum::Topology m_lastSetTopology;
	// Whether the bound depth-stencil view is the read-only one.
	bool m_isDepthReadOnly;
	// Whether the bound render target views are the sRGB ones.
	bool m_isSrgbRenderTarget;

	ALResult SetRenderStatesImpl( const uint32_t* stateValuePairs, uint32_t count ) throw();

	struct SharedConstantBuffer
	{
		Tr2ConstantBufferAL constantBuffer;
		CcpMallocBuffer mirror;
		size_t size;
	};

	static const uint32_t CB_SLOT_COUNT = 16;
	SharedConstantBuffer m_sharedConstantBuffers[Tr2RenderContextEnum::SHADER_TYPE_COUNT * CB_SLOT_COUNT];

public:
	uint32_t ComputeVertexCount( uint32_t primitiveCount ) const throw();

	CComPtr<ID3D11Device> m_secondaryDevice11;
	CComPtr<IDXGISwapChain> m_secondarySwapChain;

	Tr2TextureAL m_secondaryDefaultBackBuffer;

	bool IsBackBuffer( const Tr2TextureAL& rt ) const throw();

	// If you need this, you're probably doing something wrong :P
	Tr2TextureAL& GetDefaultBackBuffer();

private:
	// We can only set renderTarget and depthStencil together, so remember what's set in case code asks
	// to update only one.
	enum
	{
		MAX_RENDER_TARGET = 8
	};
	struct BoundRT
	{
		Tr2TextureAL texture;
		uint32_t slice;
	};
	BoundRT m_boundRenderTarget[MAX_RENDER_TARGET];
	uint32_t m_renderTargetHighWaterMark;

	Tr2TextureAL m_boundDepthStencil;

	bool ApplyShadowRenderStates() throw();
	void BindPipelineState( const Tr2PipelineStateDx11& pipelineState );
	void ApplyReadOnlyDepth() throw();

	Tr2ConstantBufferAL m_fragmentOpBuffer;

	// Has active hull shader (requires changing topology)
	bool m_previouslyHadHullShader;

	TrinityALImpl::Tr2DrawUPHelper m_drawUP;

	ALResult SetRtDsToDevice( uint32_t changedSlot ) throw();

private:
	friend class Tr2PrimaryRenderContextAL;
	typedef TrackableStdStack<Tr2TextureAL> TextureStack;
	TrackableStdStack<BoundRT> m_stackRT[MAX_RENDER_TARGET];
	TextureStack m_stackDS;

	Tr2RenderContextAL( const Tr2RenderContextAL& ) /* = delete */;
	Tr2RenderContextAL& operator=( const Tr2RenderContextAL& ) /* = delete */;

public:
	ITr2RenderContextEvents* m_events;
};

namespace TrinityALImpl
{
void SetDebugName( ID3D11DeviceChild* resource, const char* name );
}

#endif // ( TRINITY_PLATFORM==TRINITY_DIRECTX11 )

#endif //Tr2RenderContextDx11_h_
