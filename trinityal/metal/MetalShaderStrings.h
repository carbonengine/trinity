// Copyright © 2020 CCP ehf.

#pragma once
#if TRINITY_PLATFORM == TRINITY_METAL

static const char* sBlitShaderSource = R"(
	#include <metal_stdlib>
	#include <simd/simd.h>

	using namespace metal;


	enum BlitPresentVertexInputIndex
	{
		BlitPresentInputIndexVertices = 0,
	};

	enum BlitPresentFragmentInputIndex
	{
		BlitPresentFragmentInputIndexTexture  = 0,
	};

	struct BlitPresentVertex
	{
		// Positions in pixel space (i.e. a value of 100 indicates 100 pixels from the origin/center)
		float2 position;

		// 2D texture coordinate
		float2 texCoord;
	};

	// Vertex shader outputs and per-fragment inputs.
	struct BlitPresentData
	{
		float4 clipSpacePosition [[position]];
		float2 texCoord;
	};

	vertex
	BlitPresentData blitPresentVertexShader(
		uint vertexID [[ vertex_id ]],
		constant BlitPresentVertex *vertexArray [[ buffer(BlitPresentInputIndexVertices) ]])
	{
		BlitPresentData out;
		out.clipSpacePosition.xy = vertexArray[vertexID].position.xy;
		out.clipSpacePosition.z = 0.0;
		out.clipSpacePosition.w = 1.0;
		out.texCoord = vertexArray[vertexID].texCoord;

		return out;
	}

	fragment float4 blitPresentFragmentShader(
		BlitPresentData  in [[stage_in]],
		texture2d<half> colorScaleTexture [[ texture(BlitPresentFragmentInputIndexTexture) ]])
	{
		constexpr sampler textureSamplerLinear(mag_filter::linear,
												min_filter::linear,
												mip_filter::linear);

		return float4(colorScaleTexture.sample(textureSamplerLinear, in.texCoord));
	}
)";

static const char* sClearShaderSource = R"(
	#include <metal_stdlib>
	using namespace metal;

	kernel void ClearFloatBuffer(
		constant float* values [[ buffer(0) ]],
		constant uint* length [[ buffer(1) ]],
		device float* buffer [[ buffer(2) ]],
		uint3 globalIdx [[ thread_position_in_grid ]])
	{
		if (globalIdx.x < *length)
		{
			buffer[globalIdx.x] = values[0];
		}
	}

	kernel void ClearUIntBuffer(
		constant uint* values [[ buffer(0) ]],
		constant uint* length [[ buffer(1) ]],
		device uint* buffer [[ buffer(2) ]],
		uint3 globalIdx [[ thread_position_in_grid ]])
	{
		if (globalIdx.x < *length)
		{
			buffer[globalIdx.x] = values[0];
		}
	}

	kernel void ClearFloatTexture2D(
		constant float* values [[ buffer(0) ]],
		texture2d<float, access::write> texture [[ texture(0) ]],
		uint3 globalIdx [[ thread_position_in_grid ]])
	{
		if (globalIdx.x < texture.get_width() && globalIdx.y < texture.get_height())
		{
			texture.write(float4(values[0], values[1], values[2], values[3]), globalIdx.xy);
		}
	}

	kernel void ClearFloatTexture2DArray(
		constant float* values [[ buffer(0) ]],
		texture2d_array<float, access::write> texture [[ texture(0) ]],
		uint3 globalIdx [[ thread_position_in_grid ]])
	{
		if (globalIdx.x < texture.get_width() && globalIdx.y < texture.get_height() && globalIdx.z < texture.get_array_size())
		{
			texture.write(float4(values[0], values[1], values[2], values[3]), globalIdx.xy, globalIdx.z);
		}
	}

	kernel void ClearFloatTexture3D(
		constant float* values [[ buffer(0) ]],
		texture3d<float, access::write> texture [[ texture(0) ]],
		uint3 globalIdx [[ thread_position_in_grid ]])
	{
		if (globalIdx.x < texture.get_width() && globalIdx.y < texture.get_height() && globalIdx.z < texture.get_depth())
		{
			texture.write(float4(values[0], values[1], values[2], values[3]), globalIdx);
		}
	}

	kernel void ClearUIntTexture2D(
		constant uint* values [[ buffer(0) ]],
		texture2d<uint, access::write> texture [[ texture(0) ]],
		uint3 globalIdx [[ thread_position_in_grid ]])
	{
		if (globalIdx.x < texture.get_width() && globalIdx.y < texture.get_height())
		{
			texture.write(uint4(values[0], values[1], values[2], values[3]), globalIdx.xy);
		}
	}

	kernel void ClearUIntTexture2DArray(
		constant uint* values [[ buffer(0) ]],
		texture2d_array<uint, access::write> texture [[ texture(0) ]],
		uint3 globalIdx [[ thread_position_in_grid ]])
	{
		if (globalIdx.x < texture.get_width() && globalIdx.y < texture.get_height() && globalIdx.z < texture.get_array_size())
		{
			texture.write(uint4(values[0], values[1], values[2], values[3]), globalIdx.xy, globalIdx.z);
		}
	}

	kernel void ClearUIntTexture3D(
		constant uint* values [[ buffer(0) ]],
		texture3d<uint, access::write> texture [[ texture(0) ]],
		uint3 globalIdx [[ thread_position_in_grid ]])
	{
		if (globalIdx.x < texture.get_width() && globalIdx.y < texture.get_height() && globalIdx.z < texture.get_depth())
		{
			texture.write(uint4(values[0], values[1], values[2], values[3]), globalIdx);
		}
	}
)";

#endif
