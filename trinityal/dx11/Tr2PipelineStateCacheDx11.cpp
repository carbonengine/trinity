// Copyright © 2026 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_DIRECTX11

#include "Tr2PipelineStateCacheDx11.h"
#include "Tr2PrimaryRenderContextDx11.h"
#include "Tr2ShaderProgramALDx11.h"
#include "Tr2VertexLayoutALDx11.h"

namespace
{
float FloatFromBits( uint32_t bits )
{
	float value;
	memcpy( &value, &bits, sizeof( value ) );
	return value;
}
}

Tr2PipelineStateCacheDx11::Tr2PipelineStateCacheDx11( Tr2PrimaryRenderContextAL& primaryRenderContext ) :
	Tr2PipelineStateCacheAL(
		Tr2PipelineStateDescriptionAL::PROGRAM |
		Tr2PipelineStateDescriptionAL::VERTEX_LAYOUT |
		Tr2PipelineStateDescriptionAL::BLEND |
		Tr2PipelineStateDescriptionAL::RASTERIZER |
		Tr2PipelineStateDescriptionAL::DEPTH_STENCIL ),
	m_primaryRenderContext( primaryRenderContext )
{
}

bool Tr2PipelineStateCacheDx11::CreatePipelineState( const Tr2PipelineStateDescriptionAL::Key& key, Tr2PipelineStateDx11& pipelineState )
{
	ID3D11Device* device = m_primaryRenderContext.m_d3dDevice11;

	// Trinity's enumerations have D3D11's values.
	D3D11_BLEND_DESC blendDesc = {};
	// Without independent blending, render target 0's blending applies to every render target.
	D3D11_RENDER_TARGET_BLEND_DESC& blend = blendDesc.RenderTarget[0];
	blend.BlendEnable = key.blend.enable;
	blend.SrcBlend = D3D11_BLEND( key.blend.srcColor );
	blend.DestBlend = D3D11_BLEND( key.blend.destColor );
	blend.BlendOp = D3D11_BLEND_OP( key.blend.colorOp );
	blend.SrcBlendAlpha = D3D11_BLEND( key.blend.srcAlpha );
	blend.DestBlendAlpha = D3D11_BLEND( key.blend.destAlpha );
	blend.BlendOpAlpha = D3D11_BLEND_OP( key.blend.alphaOp );
	blend.RenderTargetWriteMask = UINT8( key.blend.writeMask );
	CR_RETURN_VAL( device->CreateBlendState( &blendDesc, &pipelineState.blendState ), false );

	D3D11_RASTERIZER_DESC rasterizer = {};
	rasterizer.FillMode = D3D11_FILL_MODE( key.rasterizer.fillMode );
	rasterizer.CullMode = D3D11_CULL_MODE( key.rasterizer.cullMode );
	// The render context rounds the depth bias.
	rasterizer.DepthBias = INT( FloatFromBits( key.rasterizer.depthBias ) );
	rasterizer.SlopeScaledDepthBias = FloatFromBits( key.rasterizer.slopeScaledDepthBias );
	rasterizer.DepthClipEnable = key.rasterizer.depthClipEnable;
	// Recommended to be always on; it affects line drawing, not whether the render target is multisampled.
	rasterizer.MultisampleEnable = TRUE;
	CR_RETURN_VAL( device->CreateRasterizerState( &rasterizer, &pipelineState.rasterizerState ), false );

	D3D11_DEPTH_STENCIL_DESC depthStencil = {};
	depthStencil.DepthEnable = key.depthStencil.depthEnable;
	depthStencil.DepthWriteMask = key.depthStencil.depthWriteEnable ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
	depthStencil.DepthFunc = D3D11_COMPARISON_FUNC( key.depthStencil.depthFunc );
	depthStencil.StencilEnable = key.depthStencil.stencilEnable;
	depthStencil.StencilReadMask = UINT8( key.depthStencil.stencilReadMask );
	depthStencil.StencilWriteMask = UINT8( key.depthStencil.stencilWriteMask );
	depthStencil.FrontFace.StencilFailOp = D3D11_STENCIL_OP( key.depthStencil.stencilFail );
	depthStencil.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP( key.depthStencil.stencilDepthFail );
	depthStencil.FrontFace.StencilPassOp = D3D11_STENCIL_OP( key.depthStencil.stencilPass );
	depthStencil.FrontFace.StencilFunc = D3D11_COMPARISON_FUNC( key.depthStencil.stencilFunc );
	depthStencil.BackFace = depthStencil.FrontFace;
	CR_RETURN_VAL( device->CreateDepthStencilState( &depthStencil, &pipelineState.depthStencilState ), false );

	if( key.vertexLayout.IsValid() )
	{
		const TrinityALImpl::Tr2ShaderProgramAL& program = *key.program.TrinityALImpl_GetObject();
		if( !program.m_shaders.vertexShader )
		{
			return false;
		}
		CR_RETURN_VAL( key.vertexLayout.TrinityALImpl_GetObject()->GetInputLayout( *program.m_vertexShader.TrinityALImpl_GetObject(), *device, pipelineState.inputLayout ), false );
	}
	return true;
}

#endif
