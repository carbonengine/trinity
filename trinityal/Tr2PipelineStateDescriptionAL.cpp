// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PipelineStateDescriptionAL.h"

Tr2PipelineStateDescriptionAL::Key::Key( const Tr2PipelineStateDescriptionAL& source, uint32_t dependencies ) :
	program( source.program )
{
	if( dependencies & VERTEX_LAYOUT )
	{
		vertexLayout = source.vertexLayout;
	}
	if( dependencies & BLEND )
	{
		blend = source.blend;
	}
	if( dependencies & RASTERIZER )
	{
		rasterizer = source.rasterizer;
	}
	if( dependencies & DEPTH_STENCIL )
	{
		depthStencil = source.depthStencil;
	}
	if( dependencies & TOPOLOGY )
	{
		topology = source.topology;
	}
	if( dependencies & ATTACHMENTS )
	{
		attachments = source.attachments;
	}
	if( dependencies & VERTEX_STRIDES )
	{
		vertexStrides = source.vertexStrides;
	}
}

Tr2PipelineStateDescriptionAL::Key Tr2PipelineStateDescriptionAL::MakeKey( uint32_t dependencies ) const
{
	return Key( *this, dependencies );
}
