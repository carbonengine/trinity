// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PipelineStateDescriptionAL.h"

#include <cstring>

Tr2PipelineStateDescriptionAL::Key::Key( const Tr2PipelineStateDescriptionAL& source, uint32_t dependencies )
{
	if( dependencies & PROGRAM )
	{
		program = source.program;
	}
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

bool Tr2PipelineStateDescriptionAL::Key::operator==( const Key& other ) const
{
	return program == other.program &&
		   vertexLayout == other.vertexLayout &&
		   memcmp( &blend, &other.blend, sizeof( blend ) ) == 0 &&
		   memcmp( &rasterizer, &other.rasterizer, sizeof( rasterizer ) ) == 0 &&
		   memcmp( &depthStencil, &other.depthStencil, sizeof( depthStencil ) ) == 0 &&
		   topology == other.topology &&
		   memcmp( &attachments, &other.attachments, sizeof( attachments ) ) == 0 &&
		   memcmp( &vertexStrides, &other.vertexStrides, sizeof( vertexStrides ) ) == 0;
}

size_t Tr2PipelineStateDescriptionAL::Key::Hash() const
{
	const void* objects[2] = { program.TrinityALImpl_GetObject(), vertexLayout.TrinityALImpl_GetObject() };
	unsigned hash = CcpHashFNV1( objects, sizeof( objects ) );
	hash = CcpHashFNV1( &blend, sizeof( blend ), hash );
	hash = CcpHashFNV1( &rasterizer, sizeof( rasterizer ), hash );
	hash = CcpHashFNV1( &depthStencil, sizeof( depthStencil ), hash );
	hash = CcpHashFNV1( &topology, sizeof( topology ), hash );
	hash = CcpHashFNV1( &attachments, sizeof( attachments ), hash );
	return CcpHashFNV1( &vertexStrides, sizeof( vertexStrides ), hash );
}

Tr2PipelineStateDescriptionAL::Key Tr2PipelineStateDescriptionAL::MakeKey( uint32_t dependencies ) const
{
	return Key( *this, dependencies );
}
