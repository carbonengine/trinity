// Copyright © 2026 CCP ehf.

#pragma once
#ifndef Tr2PipelineStateDescriptionAL_h_
#define Tr2PipelineStateDescriptionAL_h_

#include "include/Tr2ShaderProgramAL.h"
#include "include/Tr2VertexLayoutAL.h"
#include "Tr2RenderContextEnum.h"

#include <functional>
#include <type_traits>

// The state a pipeline state is made from, in Trinity's values, independent of the graphics API.
// Enumerations hold Tr2RenderContextEnum values; floats hold their bits, with -0.0 stored as 0.0.
struct Tr2PipelineStateDescriptionAL
{
	// Parts of the description that a pipeline state either depends on or ignores as a whole. Every pipeline
	// state depends on the program, so it has no bit. Compute pipeline states depend on nothing else.
	enum PipelineStateDependency : uint32_t
	{
		VERTEX_LAYOUT = 1 << 0,
		BLEND = 1 << 1,
		RASTERIZER = 1 << 2,
		DEPTH_STENCIL = 1 << 3,
		TOPOLOGY = 1 << 4,
		ATTACHMENTS = 1 << 5,
		VERTEX_STRIDES = 1 << 6,
		ALL_DEPENDENCIES = ( 1 << 7 ) - 1
	};

	enum TopologyType : uint32_t
	{
		TOPOLOGY_TYPE_UNDEFINED,
		TOPOLOGY_TYPE_POINT,
		TOPOLOGY_TYPE_LINE,
		TOPOLOGY_TYPE_TRIANGLE
	};

	static const uint32_t RENDER_TARGET_COUNT = 8;
	static const uint32_t VERTEX_STREAM_COUNT = 4;

	// Render target 0's blending, used for every render target.
	struct Blend
	{
		uint32_t enable = 0;
		uint32_t srcColor = Tr2RenderContextEnum::BM_ONE;
		uint32_t destColor = Tr2RenderContextEnum::BM_ZERO;
		uint32_t colorOp = Tr2RenderContextEnum::BO_ADD;
		uint32_t srcAlpha = Tr2RenderContextEnum::BM_ONE;
		uint32_t destAlpha = Tr2RenderContextEnum::BM_ZERO;
		uint32_t alphaOp = Tr2RenderContextEnum::BO_ADD;
		uint32_t writeMask = 0xf;
	};

	struct Rasterizer
	{
		uint32_t fillMode = Tr2RenderContextEnum::FM_SOLID;
		uint32_t cullMode = Tr2RenderContextEnum::CULLMODE_CCW;
		uint32_t depthClipEnable = 1;
		uint32_t depthBias = 0;
		uint32_t slopeScaledDepthBias = 0;
	};

	// Front and back faces share the stencil settings.
	struct DepthStencil
	{
		uint32_t depthEnable = 1;
		uint32_t depthWriteEnable = 1;
		uint32_t depthFunc = Tr2RenderContextEnum::CMP_LESS;
		uint32_t stencilEnable = 0;
		uint32_t stencilReadMask = 0xff;
		uint32_t stencilWriteMask = 0xff;
		uint32_t stencilFail = Tr2RenderContextEnum::STENCILOP_KEEP;
		uint32_t stencilDepthFail = Tr2RenderContextEnum::STENCILOP_KEEP;
		uint32_t stencilPass = Tr2RenderContextEnum::STENCILOP_KEEP;
		uint32_t stencilFunc = Tr2RenderContextEnum::CMP_ALWAYS;
	};

	// Render target formats beyond the count are PIXEL_FORMAT_UNKNOWN.
	struct Attachments
	{
		uint32_t renderTargetCount = 0;
		uint32_t renderTargetFormats[RENDER_TARGET_COUNT] = {};
		uint32_t depthStencilFormat = Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN;
		uint32_t samples = 1;
		uint32_t sampleQuality = 0;
	};

	struct VertexStrides
	{
		uint32_t stride[VERTEX_STREAM_COUNT] = {};
	};

	// Keys compare and hash these as bytes: every field is 32 bits, so they have no padding.
	static_assert( std::has_unique_object_representations_v<Blend> &&
					   std::has_unique_object_representations_v<Rasterizer> &&
					   std::has_unique_object_representations_v<DepthStencil> &&
					   std::has_unique_object_representations_v<Attachments> &&
					   std::has_unique_object_representations_v<VertexStrides>,
				   "Pipeline state description parts must have no padding" );

	// The parts of a description that a pipeline state depends on, for finding pipeline states that are already
	// created. Parts not in the dependencies keep their defaults, so they never make two keys differ.
	struct Key
	{
		Tr2ShaderProgramAL program;
		Tr2VertexLayoutAL vertexLayout;
		Blend blend;
		Rasterizer rasterizer;
		DepthStencil depthStencil;
		TopologyType topology = TOPOLOGY_TYPE_UNDEFINED;
		Attachments attachments;
		VertexStrides vertexStrides;

		bool operator==( const Key& other ) const;
		size_t Hash() const;

	private:
		Key( const Tr2PipelineStateDescriptionAL& source, uint32_t dependencies );

		friend struct Tr2PipelineStateDescriptionAL;
	};

	// The key of a pipeline state that depends on `dependencies`, a mask of PipelineStateDependency.
	Key MakeKey( uint32_t dependencies ) const;

	Tr2ShaderProgramAL program;
	Tr2VertexLayoutAL vertexLayout;
	Blend blend;
	Rasterizer rasterizer;
	DepthStencil depthStencil;
	TopologyType topology = TOPOLOGY_TYPE_UNDEFINED;
	Attachments attachments;
	VertexStrides vertexStrides;
};

namespace std
{
template <>
struct hash<Tr2PipelineStateDescriptionAL::Key>
{
	size_t operator()( const Tr2PipelineStateDescriptionAL::Key& key ) const
	{
		return key.Hash();
	}
};
}

#endif
