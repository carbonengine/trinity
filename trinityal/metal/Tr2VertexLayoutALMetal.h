// Copyright © 2023 CCP ehf.

#pragma once

#if ( TRINITY_PLATFORM == TRINITY_METAL )

#include "../include/Tr2VertexLayoutAL.h"
#include "../include/Tr2ShaderAL.h"
#include "../Tr2VertexDefinition.h"
#include "Tr2ShaderProgramALMetal.h"
#include "MetalContext.h"

#include <mutex>
#include <vector>

namespace TrinityALImpl
{
class Tr2VertexLayoutAL : public Tr2DeviceResourceAL<Tr2VertexLayoutAL>
{
public:
	Tr2VertexLayoutAL();
	~Tr2VertexLayoutAL();

	ALResult Create( const Tr2VertexDefinition& definition, Tr2RenderContextAL& renderContext );
	bool IsValid() const;
	void Destroy();

	Tr2ALMemoryType GetMemoryClass() const
	{
		return AL_MEMORY_MANAGED;
	}
	void Describe( Tr2DeviceResourceDescriptionAL& description ) const;
	ALResult SetName( const char* name );

	struct VertexDescriptor
	{
		// Shared by every draw with the same vertex inputs: copy it before changing it.
		MTLVertexDescriptor* descriptor = nil;
		uint8_t streamMask = 0;
		bool needsDummyStream = false;
		size_t baseHash = 0;
	};

	// The vertex descriptor of this vertex layout for the program's vertex inputs, created on first use. Any thread.
	VertexDescriptor GetVertexDescriptor( const TrinityALImpl::Tr2ShaderProgramAL& program ) const;

private:
	Tr2VertexLayoutAL( const Tr2VertexLayoutAL& ) = delete;
	Tr2VertexLayoutAL& operator=( const Tr2VertexLayoutAL& ) = delete;

	struct Item
	{
		Tr2VertexDefinition::UsageCode m_usage;
		unsigned m_usageIndex;
		unsigned m_offset;
		unsigned m_stream;

		MTLVertexFormat m_format;
		MTLVertexStepFunction m_stepFunction;
		unsigned m_stepRate;
	};

	VertexDescriptor GenerateVertexDescriptor( const std::vector<Tr2ShaderPipelineInputAL>& shaderInputs ) const;
	void CalculateHash( VertexDescriptor& result ) const;

	std::vector<Item> m_items;
	Tr2RenderContextAL* m_renderContext;

	struct VertexDescriptorForInputs
	{
		std::vector<Tr2ShaderPipelineInputAL> vertexShaderInputs;
		VertexDescriptor vertexDescriptor;
	};
	// One vertex descriptor for each set of vertex shader inputs this vertex layout has been used with.
	mutable std::mutex m_vertexDescriptorsMutex;
	mutable std::vector<VertexDescriptorForInputs> m_vertexDescriptors;
	std::string m_name;
};
}

#endif
