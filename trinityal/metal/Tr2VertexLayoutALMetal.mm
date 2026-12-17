// Copyright © 2023 CCP ehf.

#include "StdAfx.h"

#if ( TRINITY_PLATFORM == TRINITY_METAL )

#include "Tr2VertexLayoutALMetal.h"
#include "Tr2VertexDefinition.h"
#include "Tr2RenderContextMetal.h"
#include "Tr2ShaderALMetal.h"
#include "MetalContext.h"
#include "ALLog.h"


using namespace Tr2RenderContextEnum;

namespace TrinityALImpl
{
Tr2VertexLayoutAL::Tr2VertexLayoutAL() : m_renderContext( nullptr )
{
}

Tr2VertexLayoutAL::~Tr2VertexLayoutAL()
{
	Destroy();
}

ALResult Tr2VertexLayoutAL::Create( const Tr2VertexDefinition& definition, Tr2RenderContextAL& renderContext )
{
	Destroy();

	if( !renderContext.IsValid() )
	{
		return E_INVALIDCALL;
	}

	m_renderContext = &renderContext;
	MetalContext* metalContext = m_renderContext->GetMetalContext();

	for( const auto& src : definition.m_items )
	{
		MTLVertexStepFunction metalStepFunction;
		unsigned stepRate = src.m_instanceStepRate;

		if( stepRate )
		{
			metalStepFunction = MTLVertexStepFunctionPerInstance;
		}
		else
		{
			metalStepFunction = MTLVertexStepFunctionPerVertex;
			// Metal requires step rate to be 1 for per vertex function.
			stepRate = 1;
		}

		MTLVertexFormat metalVertexFormat = metalContext->m_utils->GetMTLVertexFormat( src.m_dataType );
		CCP_ASSERT( metalVertexFormat != MTLVertexFormatInvalid );

		Item dst;
		dst.m_usage = src.m_usage;
		dst.m_usageIndex = src.m_usageIndex;
		dst.m_offset = src.m_offset;
		dst.m_stream = src.m_stream;
		dst.m_format = metalVertexFormat;
		dst.m_stepFunction = metalStepFunction;
		dst.m_stepRate = stepRate;

		m_items.push_back( dst );
	};

	return S_OK;
}

bool Tr2VertexLayoutAL::IsValid() const
{
	return m_renderContext != nullptr;
}

void Tr2VertexLayoutAL::Destroy()
{
	if( m_renderContext )
	{
		MetalContext* metalContext = m_renderContext->GetMetalContext();

		std::lock_guard<std::mutex> lock( m_vertexDescriptorsMutex );
		for( const auto& existing : m_vertexDescriptors )
		{
			metalContext->DestroyVertexLayout( existing.vertexDescriptor.descriptor );
		}
		m_vertexDescriptors.clear();
	}
	m_items.clear();
	m_renderContext = nullptr;
}

void Tr2VertexLayoutAL::Describe( Tr2DeviceResourceDescriptionAL& description ) const
{
	description["type"] = "Tr2VertexLayoutAL";
	description["name"] = m_name;
}

ALResult Tr2VertexLayoutAL::SetName( const char* name )
{
	m_name = name;
	return S_OK;
}

Tr2VertexLayoutAL::VertexDescriptor
	Tr2VertexLayoutAL::GenerateVertexDescriptor( const std::vector<Tr2ShaderPipelineInputAL>& shaderInputs ) const
{
	MetalContext* metalContext = m_renderContext->GetMetalContext();
	VertexDescriptor result;
	result.descriptor = metalContext->CreateVertexLayout();

	static_assert( sizeof( result.streamMask ) * 8 >= METAL_VERTEX_STREAM_BUFFER_COUNT,
				   "Please use a type with more bits for m_vertexStreamMask." );

	for( auto& input : shaderInputs )
	{
		bool found = false;
		for( auto& item : m_items )
		{
			if( input.usage == item.m_usage && input.usageIndex == item.m_usageIndex )
			{
				auto attrIndex = input.registerIndex;
				auto stream = item.m_stream;

				result.descriptor.attributes[attrIndex].format = item.m_format;
				result.descriptor.attributes[attrIndex].offset = item.m_offset;
				result.descriptor.attributes[attrIndex].bufferIndex = stream;

				result.descriptor.layouts[stream].stepFunction = item.m_stepFunction;
				result.descriptor.layouts[stream].stepRate = item.m_stepRate;

				result.streamMask |= 1 << stream;

				found = true;
				break;
			}
		}

		// Point any missing inputs at the dummy stream.
		if( !found )
		{
			auto attrIndex = input.registerIndex;
			switch( input.type )
			{
			case Tr2ShaderPipelineInputAL::INT:
				result.descriptor.attributes[attrIndex].format = MTLVertexFormatChar4;
				break;
			case Tr2ShaderPipelineInputAL::UINT:
				result.descriptor.attributes[attrIndex].format = MTLVertexFormatUChar4;
				break;
			default:
				result.descriptor.attributes[attrIndex].format = MTLVertexFormatFloat4;
				break;
			}
			result.descriptor.attributes[attrIndex].offset = 0;
			result.descriptor.attributes[attrIndex].bufferIndex = METAL_VERTEX_STREAM_DUMMY;
			result.descriptor.layouts[METAL_VERTEX_STREAM_DUMMY].stepFunction = MTLVertexStepFunctionConstant;
			result.descriptor.layouts[METAL_VERTEX_STREAM_DUMMY].stepRate = 0;

			result.streamMask |= 1 << METAL_VERTEX_STREAM_DUMMY;

			result.needsDummyStream = true;
		}
	}
	CalculateHash( result );

	return result;
}

void Tr2VertexLayoutAL::CalculateHash( VertexDescriptor& result ) const
{
	auto hash_combine = []( std::size_t& seed, uint32_t v ) {
		std::hash<uint32_t> hasher;
		seed ^= hasher( v ) + 0x9e3779b9 + ( seed << 6 ) + ( seed >> 2 );
	};

	size_t hashVal = 0;
	unsigned int mask = result.streamMask;
	for( int i = 0; mask && i < METAL_MAX_VERTEX_ATTRIBUTES; ++i )
	{
		auto stream = result.descriptor.attributes[i].bufferIndex;
		unsigned int flag = ( 1 << stream );
		if( mask & flag )
		{
			hash_combine( hashVal, (uint32_t)result.descriptor.attributes[i].bufferIndex );
			hash_combine( hashVal, (uint32_t)result.descriptor.attributes[i].offset );
			hash_combine( hashVal, (uint32_t)result.descriptor.attributes[i].format );
		}
	}

	mask = result.streamMask;
	for( int i = 0; mask && i < METAL_VERTEX_STREAM_BUFFER_COUNT; ++i )
	{
		unsigned int flag = ( 1 << i );
		if( mask & flag )
		{
			hash_combine( hashVal, (uint32_t)result.descriptor.layouts[i].stepFunction );
			hash_combine( hashVal, (uint32_t)result.descriptor.layouts[i].stepRate );

			mask = mask & ~flag;
		}
	}
	result.baseHash = hashVal;
}

// Tr2ShaderPipelineInputAL's operator== leaves out the type and dimension, which the vertex descriptor depends on.
static bool SameInputs( const std::vector<Tr2ShaderPipelineInputAL>& a, const std::vector<Tr2ShaderPipelineInputAL>& b )
{
	return std::equal( a.begin(), a.end(), b.begin(), b.end(), []( const Tr2ShaderPipelineInputAL& x, const Tr2ShaderPipelineInputAL& y ) {
		return x.usage == y.usage && x.usageIndex == y.usageIndex && x.registerIndex == y.registerIndex &&
			   x.usedMask == y.usedMask && x.type == y.type && x.dimension == y.dimension;
	} );
}

Tr2VertexLayoutAL::VertexDescriptor Tr2VertexLayoutAL::GetVertexDescriptor( const TrinityALImpl::Tr2ShaderProgramAL& program ) const
{
	const auto& inputs = program.GetInputs();

	std::lock_guard<std::mutex> lock( m_vertexDescriptorsMutex );
	for( const auto& existing : m_vertexDescriptors )
	{
		if( SameInputs( existing.vertexShaderInputs, inputs ) )
		{
			return existing.vertexDescriptor;
		}
	}
	VertexDescriptor created = GenerateVertexDescriptor( inputs );
	m_vertexDescriptors.push_back( { inputs, created } );
	return created;
}
}

#endif
