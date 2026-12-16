// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_DIRECTX12

#include "Tr2PipelineStateCacheDx12.h"
#include "Tr2PrimaryRenderContextDx12.h"
#include "Tr2ShaderProgramALDx12.h"
#include "Tr2VertexLayoutALDx12.h"

namespace
{
float FloatFromBits( uint32_t bits )
{
	float value;
	memcpy( &value, &bits, sizeof( value ) );
	return value;
}
}

Tr2PipelineStateCacheDx12::Tr2PipelineStateCacheDx12( Tr2PrimaryRenderContextAL& primaryRenderContext ) :
	Tr2PipelineStateCacheAL(
		Tr2PipelineStateDescriptionAL::PROGRAM |
		Tr2PipelineStateDescriptionAL::VERTEX_LAYOUT |
		Tr2PipelineStateDescriptionAL::BLEND |
		Tr2PipelineStateDescriptionAL::RASTERIZER |
		Tr2PipelineStateDescriptionAL::DEPTH_STENCIL |
		Tr2PipelineStateDescriptionAL::TOPOLOGY |
		Tr2PipelineStateDescriptionAL::ATTACHMENTS ),
	m_primaryRenderContext( primaryRenderContext )
{
}

bool Tr2PipelineStateCacheDx12::CreatePipelineState( const Tr2PipelineStateDescriptionAL::Key& key, CComPtr<ID3D12PipelineState>& pipelineState )
{
	ID3D12Device* device = m_primaryRenderContext.m_device;
	const TrinityALImpl::Tr2ShaderProgramAL& program = *key.program.TrinityALImpl_GetObject();

	if( program.IsComputeProgramDx12() )
	{
		D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
		desc.pRootSignature = program.m_rootSignature.m_rootSignature;
		desc.CS = program.m_CS;

		const HRESULT hr = device->CreateComputePipelineState( &desc, IID_PPV_ARGS( &pipelineState ) );
		CR( hr );
		return SUCCEEDED( hr );
	}

	// Trinity's enumerations have D3D12's values.
	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};

	if( key.program.IsValid() )
	{
		desc.pRootSignature = program.m_rootSignature.m_rootSignature;
		desc.VS = program.m_VS;
		desc.PS = program.m_PS;
		desc.DS = program.m_DS;
		desc.HS = program.m_HS;
		desc.GS = program.m_GS;
	}

	// Without independent blending, render target 0's blending applies to every render target.
	D3D12_RENDER_TARGET_BLEND_DESC& blend = desc.BlendState.RenderTarget[0];
	blend.BlendEnable = key.blend.enable;
	blend.SrcBlend = D3D12_BLEND( key.blend.srcColor );
	blend.DestBlend = D3D12_BLEND( key.blend.destColor );
	blend.BlendOp = D3D12_BLEND_OP( key.blend.colorOp );
	blend.SrcBlendAlpha = D3D12_BLEND( key.blend.srcAlpha );
	blend.DestBlendAlpha = D3D12_BLEND( key.blend.destAlpha );
	blend.BlendOpAlpha = D3D12_BLEND_OP( key.blend.alphaOp );
	blend.LogicOp = D3D12_LOGIC_OP_NOOP;
	blend.RenderTargetWriteMask = UINT8( key.blend.writeMask );

	D3D12_RASTERIZER_DESC& rasterizer = desc.RasterizerState;
	rasterizer.FillMode = D3D12_FILL_MODE( key.rasterizer.fillMode );
	rasterizer.CullMode = D3D12_CULL_MODE( key.rasterizer.cullMode );
	// The render context rounds the depth bias.
	rasterizer.DepthBias = INT( FloatFromBits( key.rasterizer.depthBias ) );
	rasterizer.SlopeScaledDepthBias = FloatFromBits( key.rasterizer.slopeScaledDepthBias );
	rasterizer.DepthClipEnable = key.rasterizer.depthClipEnable;

	D3D12_DEPTH_STENCIL_DESC& depthStencil = desc.DepthStencilState;
	depthStencil.DepthEnable = key.depthStencil.depthEnable;
	depthStencil.DepthWriteMask = key.depthStencil.depthWriteEnable ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
	depthStencil.DepthFunc = D3D12_COMPARISON_FUNC( key.depthStencil.depthFunc );
	depthStencil.StencilEnable = key.depthStencil.stencilEnable;
	depthStencil.StencilReadMask = UINT8( key.depthStencil.stencilReadMask );
	depthStencil.StencilWriteMask = UINT8( key.depthStencil.stencilWriteMask );
	depthStencil.FrontFace.StencilFailOp = D3D12_STENCIL_OP( key.depthStencil.stencilFail );
	depthStencil.FrontFace.StencilDepthFailOp = D3D12_STENCIL_OP( key.depthStencil.stencilDepthFail );
	depthStencil.FrontFace.StencilPassOp = D3D12_STENCIL_OP( key.depthStencil.stencilPass );
	depthStencil.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC( key.depthStencil.stencilFunc );
	depthStencil.BackFace = depthStencil.FrontFace;

	desc.SampleMask = 0xff;

	std::vector<D3D12_INPUT_ELEMENT_DESC> layout;
	const TrinityALImpl::Tr2VertexLayoutAL& vertexLayout = *key.vertexLayout.TrinityALImpl_GetObject();
	if( !vertexLayout.m_elements.empty() )
	{
		vertexLayout.PopulateInputLayout( layout, program.m_iaInputs );
		if( !layout.empty() )
		{
			desc.InputLayout.NumElements = UINT( layout.size() );
			desc.InputLayout.pInputElementDescs = layout.data();
		}
	}
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE( key.topology );

	desc.NumRenderTargets = key.attachments.renderTargetCount;
	for( uint32_t i = 0; i < key.attachments.renderTargetCount; ++i )
	{
		desc.RTVFormats[i] = DXGI_FORMAT( key.attachments.renderTargetFormats[i] );
	}
	desc.DSVFormat = DXGI_FORMAT( key.attachments.depthStencilFormat );
	desc.SampleDesc.Count = key.attachments.samples;
	desc.SampleDesc.Quality = key.attachments.sampleQuality;

	const HRESULT hr = device->CreateGraphicsPipelineState( &desc, IID_PPV_ARGS( &pipelineState ) );
	CR( hr );
	return SUCCEEDED( hr );
}

void Tr2PipelineStateCacheDx12::ReleasePipelineState( CComPtr<ID3D12PipelineState>& pipelineState )
{
	RELEASE_LATER( &m_primaryRenderContext, pipelineState );
}

#endif
