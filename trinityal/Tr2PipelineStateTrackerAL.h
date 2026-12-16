// Copyright © 2026 CCP ehf.

#pragma once
#ifndef Tr2PipelineStateTrackerAL_h_
#define Tr2PipelineStateTrackerAL_h_

#include "Tr2PipelineStateDescriptionAL.h"
#include "Tr2HalHelperStructures.h"

// The state a render context's pipeline state is made from, kept up to date by the render context's setters, and
// which parts of it changed since the render context last looked. The description holds the values the pipeline state
// uses: settings that depend on each other (separate alpha blending, read-only depth, sRGB writes) are already
// applied, and a part counts as changed only when one of those values changes.
class Tr2PipelineStateTrackerAL
{
public:
	// The parts changed since the last call, as PipelineStateDependency bits. Brings the description up to date first.
	uint32_t TakeChanges();

	// Up to date only after TakeChanges: the blend's alpha values are made there.
	const Tr2PipelineStateDescriptionAL& GetDescription() const
	{
		CCP_ASSERT( !m_alphaBlendOutdated );
		return m_description;
	}

	const Tr2ShaderProgramAL& GetShaderProgram() const
	{
		return m_description.program;
	}

	// Returns false for a state that pipeline states don't depend on, which the render context handles itself.
	bool SetRenderState( Tr2RenderContextEnum::RenderState state, uint32_t value );

	void SetShaderProgram( const Tr2ShaderProgramAL& program );
	void SetVertexLayout( const Tr2VertexLayoutAL& layout );
	void SetTopology( Tr2RenderContextEnum::Topology topology );
	void SetVertexStride( uint32_t stream, uint32_t stride );

	void SetRenderTargetCount( uint32_t count );
	// The format as bound; the description gets its sRGB format while sRGB writes are on.
	void SetRenderTargetFormat( uint32_t slot, Tr2RenderContextEnum::PixelFormat format );
	void SetSampleDesc( const Tr2MsaaDesc& msaa );
	void SetDepthStencilFormat( Tr2RenderContextEnum::PixelFormat format );

	void SetReadOnlyDepth( bool enable );
	bool GetReadOnlyDepth() const
	{
		return m_readOnlyDepth;
	}
	bool GetSrgbWriteEnable() const
	{
		return m_srgbWriteEnable;
	}

	// Back to the defaults, with every part changed.
	void Reset()
	{
		*this = Tr2PipelineStateTrackerAL();
	}

private:
	void Set( uint32_t& field, uint32_t value, uint32_t part )
	{
		if( field != value )
		{
			field = value;
			m_changes |= part;
		}
	}
	Tr2PipelineStateDescriptionAL m_description;
	uint32_t m_changes = Tr2PipelineStateDescriptionAL::ALL_DEPENDENCIES;

	// Settings as the render context set them, which the description's values are made from.
	bool m_separateAlphaBlendEnable = false;
	uint32_t m_srcAlpha = Tr2RenderContextEnum::BM_ONE;
	uint32_t m_destAlpha = Tr2RenderContextEnum::BM_ZERO;
	uint32_t m_alphaOp = Tr2RenderContextEnum::BO_ADD;
	// A setting the blend's alpha values are made from changed since TakeChanges last made them.
	bool m_alphaBlendOutdated = false;
	bool m_depthWriteEnable = true;
	bool m_readOnlyDepth = false;
	bool m_srgbWriteEnable = false;
	uint32_t m_renderTargetFormats[Tr2PipelineStateDescriptionAL::RENDER_TARGET_COUNT] = {};
};

#endif
