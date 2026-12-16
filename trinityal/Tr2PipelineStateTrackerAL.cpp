// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PipelineStateTrackerAL.h"

using Description = Tr2PipelineStateDescriptionAL;

namespace
{
const Description::TopologyType s_topologyTypes[] = {
	Description::TOPOLOGY_TYPE_UNDEFINED, // TOP_INVALID
	Description::TOPOLOGY_TYPE_TRIANGLE,  // TOP_TRIANGLES
	Description::TOPOLOGY_TYPE_TRIANGLE,  // TOP_TRIANGLE_STRIP
	Description::TOPOLOGY_TYPE_TRIANGLE,  // TOP_TRIANGLE_FAN
	Description::TOPOLOGY_TYPE_LINE,      // TOP_LINES
	Description::TOPOLOGY_TYPE_LINE,      // TOP_LINE_STRIP
	Description::TOPOLOGY_TYPE_POINT      // TOP_POINTS
};
static_assert( std::size( s_topologyTypes ) == Tr2RenderContextEnum::TOP_MAX_TOPOLOGY, "One topology type per topology" );

// The alpha factor for each colour factor, used without separate alpha blending. 18 and 19 are D3D's SRC1_ALPHA and
// INV_SRC1_ALPHA, which have no BlendMode name.
const uint32_t s_alphaBlendRemap[] = {
	Tr2RenderContextEnum::BM_ZERO,
	Tr2RenderContextEnum::BM_ZERO,
	Tr2RenderContextEnum::BM_ONE,
	Tr2RenderContextEnum::BM_SRCALPHA,
	Tr2RenderContextEnum::BM_INVSRCALPHA,
	Tr2RenderContextEnum::BM_SRCALPHA,
	Tr2RenderContextEnum::BM_INVSRCALPHA,
	Tr2RenderContextEnum::BM_DESTALPHA,
	Tr2RenderContextEnum::BM_INVDESTALPHA,
	Tr2RenderContextEnum::BM_DESTALPHA,
	Tr2RenderContextEnum::BM_INVDESTALPHA,
	Tr2RenderContextEnum::BM_SRCALPHASAT,
	Tr2RenderContextEnum::BM_BLENDFACTOR,
	Tr2RenderContextEnum::BM_INVBLENDFACTOR,
	18,
	19,
	18,
	19
};

// Floats arrive as their bits. -0.0 is stored as 0.0, so that it doesn't make another pipeline state.
uint32_t FloatBits( uint32_t bits )
{
	return bits == 0x80000000u ? 0u : bits;
}
}

bool Tr2PipelineStateTrackerAL::SetRenderState( Tr2RenderContextEnum::RenderState state, uint32_t value )
{
	auto& blend = m_description.blend;
	auto& rasterizer = m_description.rasterizer;
	auto& depthStencil = m_description.depthStencil;

	switch( state )
	{
	case Tr2RenderContextEnum::RS_ALPHABLENDENABLE:
		Set( blend.enable, value != 0, Description::BLEND );
		break;
	case Tr2RenderContextEnum::RS_SRCBLEND:
		Set( blend.srcColor, value, Description::BLEND );
		m_alphaBlendOutdated = true;
		break;
	case Tr2RenderContextEnum::RS_DESTBLEND:
		Set( blend.destColor, value, Description::BLEND );
		m_alphaBlendOutdated = true;
		break;
	case Tr2RenderContextEnum::RS_BLENDOP:
		Set( blend.colorOp, value, Description::BLEND );
		m_alphaBlendOutdated = true;
		break;
	case Tr2RenderContextEnum::RS_SRCBLENDALPHA:
		m_srcAlpha = value;
		m_alphaBlendOutdated = true;
		break;
	case Tr2RenderContextEnum::RS_DESTBLENDALPHA:
		m_destAlpha = value;
		m_alphaBlendOutdated = true;
		break;
	case Tr2RenderContextEnum::RS_BLENDOPALPHA:
		m_alphaOp = value;
		m_alphaBlendOutdated = true;
		break;
	case Tr2RenderContextEnum::RS_SEPARATEALPHABLENDENABLE:
		m_separateAlphaBlendEnable = value != 0;
		m_alphaBlendOutdated = true;
		break;
	case Tr2RenderContextEnum::RS_COLORWRITEENABLE:
		Set( blend.writeMask, value & 0xf, Description::BLEND );
		break;

	case Tr2RenderContextEnum::RS_CULLMODE:
		Set( rasterizer.cullMode, value, Description::RASTERIZER );
		break;
	case Tr2RenderContextEnum::RS_FILLMODE:
		Set( rasterizer.fillMode, value, Description::RASTERIZER );
		break;
	case Tr2RenderContextEnum::RS_DEPTH_CLIP_ENABLE:
		Set( rasterizer.depthClipEnable, value != 0, Description::RASTERIZER );
		break;
	case Tr2RenderContextEnum::RS_DEPTHBIAS:
	case Tr2RenderContextEnum::RS_ZBIAS:
		Set( rasterizer.depthBias, FloatBits( value ), Description::RASTERIZER );
		break;
	case Tr2RenderContextEnum::RS_SLOPESCALEDEPTHBIAS:
		Set( rasterizer.slopeScaledDepthBias, FloatBits( value ), Description::RASTERIZER );
		break;

	case Tr2RenderContextEnum::RS_ZENABLE:
		Set( depthStencil.depthEnable, value != 0, Description::DEPTH_STENCIL );
		break;
	case Tr2RenderContextEnum::RS_ZWRITEENABLE:
		m_depthWriteEnable = value != 0;
		Set( depthStencil.depthWriteEnable, m_depthWriteEnable && !m_readOnlyDepth, Description::DEPTH_STENCIL );
		break;
	case Tr2RenderContextEnum::RS_ZFUNC:
		Set( depthStencil.depthFunc, value, Description::DEPTH_STENCIL );
		break;
	case Tr2RenderContextEnum::RS_STENCILENABLE:
		Set( depthStencil.stencilEnable, value != 0, Description::DEPTH_STENCIL );
		break;
	case Tr2RenderContextEnum::RS_STENCILMASK:
		Set( depthStencil.stencilReadMask, value & 0xff, Description::DEPTH_STENCIL );
		Set( depthStencil.stencilWriteMask, value & 0xff, Description::DEPTH_STENCIL );
		break;
	case Tr2RenderContextEnum::RS_STENCILFAIL:
		Set( depthStencil.stencilFail, value, Description::DEPTH_STENCIL );
		break;
	case Tr2RenderContextEnum::RS_STENCILZFAIL:
		Set( depthStencil.stencilDepthFail, value, Description::DEPTH_STENCIL );
		break;
	case Tr2RenderContextEnum::RS_STENCILPASS:
		Set( depthStencil.stencilPass, value, Description::DEPTH_STENCIL );
		break;
	case Tr2RenderContextEnum::RS_STENCILFUNC:
		Set( depthStencil.stencilFunc, value, Description::DEPTH_STENCIL );
		break;

	case Tr2RenderContextEnum::RS_SRGBWRITEENABLE:
		m_srgbWriteEnable = value != 0;
		for( uint32_t slot = 0; slot < Description::RENDER_TARGET_COUNT; ++slot )
		{
			SetRenderTargetFormat( slot, Tr2RenderContextEnum::PixelFormat( m_renderTargetFormats[slot] ) );
		}
		break;

	default:
		return false;
	}
	return true;
}

uint32_t Tr2PipelineStateTrackerAL::TakeChanges()
{
	if( m_alphaBlendOutdated )
	{
		auto& blend = m_description.blend;
		if( m_separateAlphaBlendEnable )
		{
			Set( blend.srcAlpha, m_srcAlpha, Description::BLEND );
			Set( blend.destAlpha, m_destAlpha, Description::BLEND );
			Set( blend.alphaOp, m_alphaOp, Description::BLEND );
		}
		else
		{
			// Without separate alpha blending, alpha blends like colour.
			Set( blend.srcAlpha, s_alphaBlendRemap[blend.srcColor], Description::BLEND );
			Set( blend.destAlpha, s_alphaBlendRemap[blend.destColor], Description::BLEND );
			Set( blend.alphaOp, blend.colorOp, Description::BLEND );
		}
		m_alphaBlendOutdated = false;
	}
	const uint32_t changes = m_changes;
	m_changes = 0;
	return changes;
}

void Tr2PipelineStateTrackerAL::SetShaderProgram( const Tr2ShaderProgramAL& program )
{
	if( !( m_description.program == program ) )
	{
		m_description.program = program;
		m_changes |= Description::PROGRAM;
	}
}

void Tr2PipelineStateTrackerAL::SetVertexLayout( const Tr2VertexLayoutAL& layout )
{
	if( !( m_description.vertexLayout == layout ) )
	{
		m_description.vertexLayout = layout;
		m_changes |= Description::VERTEX_LAYOUT;
	}
}

void Tr2PipelineStateTrackerAL::SetTopology( Tr2RenderContextEnum::Topology topology )
{
	if( m_description.topology != s_topologyTypes[topology] )
	{
		m_description.topology = s_topologyTypes[topology];
		m_changes |= Description::TOPOLOGY;
	}
}

void Tr2PipelineStateTrackerAL::SetVertexStride( uint32_t stream, uint32_t stride )
{
	Set( m_description.vertexStrides.stride[stream], stride, Description::VERTEX_STRIDES );
}

void Tr2PipelineStateTrackerAL::SetRenderTargetCount( uint32_t count )
{
	Set( m_description.attachments.renderTargetCount, count, Description::ATTACHMENTS );
}

void Tr2PipelineStateTrackerAL::SetRenderTargetFormat( uint32_t slot, Tr2RenderContextEnum::PixelFormat format )
{
	m_renderTargetFormats[slot] = format;
	Set( m_description.attachments.renderTargetFormats[slot], m_srgbWriteEnable ? Tr2RenderContextEnum::MakeSrgb( format ) : format, Description::ATTACHMENTS );
}

void Tr2PipelineStateTrackerAL::SetSampleDesc( const Tr2MsaaDesc& msaa )
{
	Set( m_description.attachments.samples, msaa.samples, Description::ATTACHMENTS );
	Set( m_description.attachments.sampleQuality, msaa.quality, Description::ATTACHMENTS );
}

void Tr2PipelineStateTrackerAL::SetDepthStencilFormat( Tr2RenderContextEnum::PixelFormat format )
{
	Set( m_description.attachments.depthStencilFormat, format, Description::ATTACHMENTS );
}

void Tr2PipelineStateTrackerAL::SetReadOnlyDepth( bool enable )
{
	m_readOnlyDepth = enable;
	Set( m_description.depthStencil.depthWriteEnable, m_depthWriteEnable && !m_readOnlyDepth, Description::DEPTH_STENCIL );
}
