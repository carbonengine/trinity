// Copyright © 2024 CCP ehf.

#include "StdAfx.h"

#include "WithValidRenderContextFixture.h"

#include "../metal/Tr2RtTopLevelAccelerationStructureALMetal.h"

#if TRINITY_PLATFORM_SUPPORTS_RAY_TRACING

struct Raytracing : public WithValidRenderContext
{
};
namespace
{
struct Vector3
{
	float x, y, z;

	Vector3()
	{
	}

	Vector3( float x_, float y_, float z_ ) :
		x( x_ ),
		y( y_ ),
		z( z_ )
	{
	}
};

struct Vector4
{
	float x, y, z, w;
};

Vector3 cubeVertices[] = {
	Vector3( -1, -1, 1 ),
	Vector3( 1, -1, 1 ),
	Vector3( 1, 1, 1 ),
	Vector3( -1, 1, 1 ),
	Vector3( -1, -1, -1 ),
	Vector3( 1, -1, -1 ),
	Vector3( 1, 1, -1 ),
	Vector3( -1, 1, -1 ),
};

uint16_t cubeIndices[] = {
	0,
	1,
	2,
	2,
	3,
	0,
	1,
	5,
	6,
	6,
	2,
	1,
	7,
	6,
	5,
	5,
	4,
	7,
	4,
	0,
	3,
	3,
	7,
	4,
	4,
	5,
	1,
	1,
	0,
	4,
	3,
	2,
	6,
	6,
	7,
	3
};
}

TEST_F( Raytracing, BLASIsInvalidBeforeCreation )
{
	Tr2RtBottomLevelAccelerationStructureAL blas;
	EXPECT_FALSE( blas.IsValid() );
}

TEST_F( Raytracing, BLASIsValidAfterCreation )
{
	if( !primaryContext->GetCaps().SupportsRaytracing() )
	{
		GTEST_SKIP() << "Raytracing not supported on this device";
	}

	Tr2BufferAL vb, ib;
	// UNSURE ABOUT CPUUSAGE AND HOW TO NAVIGATE THAT ONE, need to have leave it like this for now because of possible metal bug w. buffers
#if TRINITY_PLATFORM == TRINITY_METAL
	ASSERT_HRESULT_SUCCEEDED( vb.Create( sizeof( Vector3 ), 8, Tr2GpuUsage::VERTEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE_OFTEN, cubeVertices, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( cubeIndices ) / sizeof( cubeIndices[0] ), Tr2GpuUsage::INDEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE_OFTEN, cubeIndices, *renderContext ) );

#else
	ASSERT_HRESULT_SUCCEEDED( vb.Create( sizeof( Vector3 ), 8, Tr2GpuUsage::VERTEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeVertices, *primaryContext ) );
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( cubeIndices ) / sizeof( cubeIndices[0] ), Tr2GpuUsage::INDEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeIndices, *primaryContext ) );
#endif

	Tr2RtBottomLevelAccelerationStructureAL blas;
	ASSERT_HRESULT_SUCCEEDED( blas.Create( { Tr2RtPositionStreamAL( vb ), Tr2RtIndicesStreamAL( ib ) }, Tr2RtBlasGeometryFlags::OPAQUE_GEOMETRY, Tr2RtBuildFlags::PREFER_FAST_TRACE, *primaryContext ) );

	ASSERT_TRUE( blas.IsValid() );
}

TEST_F( Raytracing, BLASIsValidAfterUpdate )
{
	if( !primaryContext->GetCaps().SupportsRaytracing() )
	{
		GTEST_SKIP() << "Raytracing not supported on this device";
	}

	Tr2BufferAL vb, ib;
	// UNSURE ABOUT CPUUSAGE AND HOW TO NAVIGATE THAT ONE, need to have leave it like this for now because of possible metal bug w. buffers
#if TRINITY_PLATFORM == TRINITY_METAL
	ASSERT_HRESULT_SUCCEEDED( vb.Create( sizeof( Vector3 ), 8, Tr2GpuUsage::VERTEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE_OFTEN, cubeVertices, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( cubeIndices ) / sizeof( cubeIndices[0] ), Tr2GpuUsage::INDEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE_OFTEN, cubeIndices, *renderContext ) );

#else
	ASSERT_HRESULT_SUCCEEDED( vb.Create( sizeof( Vector3 ), 8, Tr2GpuUsage::VERTEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeVertices, *primaryContext ) );
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( cubeIndices ) / sizeof( cubeIndices[0] ), Tr2GpuUsage::INDEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeIndices, *primaryContext ) );
#endif

	Tr2RtBottomLevelAccelerationStructureAL blas;
	ASSERT_HRESULT_SUCCEEDED( blas.Create( { Tr2RtPositionStreamAL( vb ), Tr2RtIndicesStreamAL( ib ) }, Tr2RtBlasGeometryFlags::OPAQUE_GEOMETRY, Tr2RtBuildFlags::ALLOW_UPDATE, *primaryContext ) );

	ASSERT_HRESULT_SUCCEEDED( blas.Update( { Tr2RtPositionStreamAL( vb ), Tr2RtIndicesStreamAL( ib ) }, *renderContext ) );

	ASSERT_TRUE( blas.IsValid() );
}


TEST_F( Raytracing, TLASIsInvalidBeforeCreation )
{
	Tr2RtTopLevelAccelerationStructureAL tlas;
	ASSERT_FALSE( tlas.IsValid() );
}

TEST_F( Raytracing, TLASIsValidAfterCreation )
{
	if( !primaryContext->GetCaps().SupportsRaytracing() )
	{
		GTEST_SKIP() << "Raytracing not supported on this device";
	}

	Tr2BufferAL vb, ib;
	// UNSURE ABOUT CPUUSAGE AND HOW TO NAVIGATE THAT ONE, need to have leave it like this for now because of possible metal bug w. buffers
#if TRINITY_PLATFORM == TRINITY_METAL
	ASSERT_HRESULT_SUCCEEDED( vb.Create( sizeof( Vector3 ), 8, Tr2GpuUsage::VERTEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE_OFTEN, cubeVertices, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( cubeIndices ) / sizeof( cubeIndices[0] ), Tr2GpuUsage::INDEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE_OFTEN, cubeIndices, *renderContext ) );

#else
	ASSERT_HRESULT_SUCCEEDED( vb.Create( sizeof( Vector3 ), 8, Tr2GpuUsage::VERTEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeVertices, *primaryContext ) );
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( cubeIndices ) / sizeof( cubeIndices[0] ), Tr2GpuUsage::INDEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeIndices, *primaryContext ) );
#endif

	Tr2RtBottomLevelAccelerationStructureAL blas;
	ASSERT_HRESULT_SUCCEEDED( blas.Create( { Tr2RtPositionStreamAL( vb ), Tr2RtIndicesStreamAL( ib ) }, Tr2RtBlasGeometryFlags::OPAQUE_GEOMETRY, Tr2RtBuildFlags::PREFER_FAST_TRACE, *primaryContext ) );

	Tr2RtInstanceAL instance;
	instance.blas = blas.TrinityALImpl_GetObject();
	memset( instance.transform, 0, sizeof( instance.transform ) );
	instance.transform[0][0] = 1;
	instance.transform[1][1] = 1;
	instance.transform[2][2] = 1;
	instance.materialIndex = 0;

	Tr2RtTopLevelAccelerationStructureAL tlas;
	ASSERT_HRESULT_SUCCEEDED( tlas.Create( 1, &instance, Tr2RtBuildFlags::PREFER_FAST_TRACE, *primaryContext ) );

	ASSERT_TRUE( tlas.IsValid() );
}

TEST_F( Raytracing, CanCreateStateObject )
{
	if( !primaryContext->GetCaps().SupportsRaytracing() )
	{
		GTEST_SKIP() << "Raytracing not supported on this device";
	}

	uint8_t rayGenCode[] = {
#include INCLUDE_SHADER_CODE( RayGen.rs )
	};

	uint8_t missCode[] = {
#include INCLUDE_SHADER_CODE( Miss.rs )
	};

	uint8_t closestHitCode[] = {
#include INCLUDE_SHADER_CODE( ClosestHit.rs )
	};

	Tr2ShaderSignatureAL signature;
	signature.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 );
	signature.Add( Tr2ShaderRegisterAL::UAV_TEXTURE2D, 0 );
	signature.Add( Tr2ShaderRegisterAL::SRV_BUFFER, 1 );

	Tr2RtPipelineStateDescriptionAL stateDesc;
	stateDesc.AddShader( L"RayGen_12", Tr2ShaderBytecodeAL( rayGenCode ), L"RayGen", 4 * sizeof( float ) );
	stateDesc.AddShader( L"Miss_5", Tr2ShaderBytecodeAL( missCode ), L"Miss", 4 * sizeof( float ) );
	stateDesc.AddShader( L"ClosestHit_76", Tr2ShaderBytecodeAL( closestHitCode ), L"ClosestHit", 4 * sizeof( float ) );
	stateDesc.AddHitGroup( L"HitGroup", nullptr, L"ClosestHit_76", nullptr );
	stateDesc.AddGlobalSignature( signature );

	Tr2RtPipelineStateAL state;
	ASSERT_HRESULT_SUCCEEDED( state.CreateRtPipelineState( stateDesc, renderContext->GetPrimaryRenderContext() ) );
}

TEST_F( Raytracing, CanCreateShaderTable )
{
	if( !primaryContext->GetCaps().SupportsRaytracing() )
	{
		GTEST_SKIP() << "Raytracing not supported on this device";
	}

	uint8_t rayGenCode[] = {
#include INCLUDE_SHADER_CODE( RayGen.rs )
	};

	uint8_t missCode[] = {
#include INCLUDE_SHADER_CODE( Miss.rs )
	};

	uint8_t closestHitCode[] = {
#include INCLUDE_SHADER_CODE( ClosestHit.rs )
	};

	Tr2ShaderSignatureAL signature;
	signature.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 );
	signature.Add( Tr2ShaderRegisterAL::UAV_TEXTURE2D, 0 );
	signature.Add( Tr2ShaderRegisterAL::SRV_BUFFER, 1 );

	Tr2RtPipelineStateDescriptionAL stateDesc;
	stateDesc.AddShader( L"RayGen_12", Tr2ShaderBytecodeAL( rayGenCode ), L"RayGen", 4 * sizeof( float ) );
	stateDesc.AddShader( L"Miss_5", Tr2ShaderBytecodeAL( missCode ), L"Miss", 4 * sizeof( float ) );
	stateDesc.AddShader( L"ClosestHit_76", Tr2ShaderBytecodeAL( closestHitCode ), L"ClosestHit", 4 * sizeof( float ) );
	stateDesc.AddHitGroup( L"HitGroup", nullptr, L"ClosestHit_76", nullptr );
	stateDesc.AddGlobalSignature( signature );

	Tr2RtPipelineStateAL state;
	ASSERT_HRESULT_SUCCEEDED( state.CreateRtPipelineState( stateDesc, renderContext->GetPrimaryRenderContext() ) );

	Tr2RtShaderTableDescriptionAL shaderTableDesc;
	shaderTableDesc.AddRayGenShader( L"RayGen_12" );
	shaderTableDesc.AddMissShader( L"Miss_5" );
	shaderTableDesc.AddHitGroup( L"HitGroup" );

	Tr2RtShaderTableAL shaderTable;
	ASSERT_HRESULT_SUCCEEDED( shaderTable.Create( shaderTableDesc, state, *primaryContext ) );
}

TEST_F( Raytracing, ShaderTableCreationFailsWithInvalidShaderName )
{
	if( !primaryContext->GetCaps().SupportsRaytracing() )
	{
		GTEST_SKIP() << "Raytracing not supported on this device";
	}

	uint8_t rayGenCode[] = {
#include INCLUDE_SHADER_CODE( RayGen.rs )
	};

	uint8_t missCode[] = {
#include INCLUDE_SHADER_CODE( Miss.rs )
	};

	uint8_t closestHitCode[] = {
#include INCLUDE_SHADER_CODE( ClosestHit.rs )
	};

	Tr2ShaderSignatureAL signature;
	signature.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 );
	signature.Add( Tr2ShaderRegisterAL::UAV_TEXTURE2D, 0 );
	signature.Add( Tr2ShaderRegisterAL::SRV_BUFFER, 1 );

	Tr2RtPipelineStateDescriptionAL stateDesc;
	stateDesc.AddShader( L"RayGen_12", Tr2ShaderBytecodeAL( rayGenCode ), L"RayGen", 4 * sizeof( float ) );
	stateDesc.AddShader( L"Miss_5", Tr2ShaderBytecodeAL( missCode ), L"Miss", 4 * sizeof( float ) );
	stateDesc.AddShader( L"ClosestHit_76", Tr2ShaderBytecodeAL( closestHitCode ), L"ClosestHit", 4 * sizeof( float ) );
	stateDesc.AddHitGroup( L"HitGroup", nullptr, L"ClosestHit_76", nullptr );
	stateDesc.AddGlobalSignature( signature );


	Tr2RtPipelineStateAL state;
	ASSERT_HRESULT_SUCCEEDED( state.CreateRtPipelineState( stateDesc, renderContext->GetPrimaryRenderContext() ) );

	Tr2RtShaderTableDescriptionAL shaderTableDesc;
	shaderTableDesc.AddRayGenShader( L"Blah" );

	Tr2RtShaderTableAL shaderTable;

	// metal behaves differently because past the pipeline state we don't really care about the raygen shader
#if TRINITY_PLATFORM == TRINITY_METAL
	ASSERT_HRESULT_SUCCEEDED( shaderTable.Create( shaderTableDesc, state, *renderContext ) );
#else
	ASSERT_HRESULT_FAILED( shaderTable.Create( shaderTableDesc, state, *primaryContext ) );
#endif
}

/************* renderer *************/

struct QuadRenderer
{
	ALResult Create( const Tr2TextureAL& texture, Tr2PrimaryRenderContextAL* renderContext )
	{
		Tr2ShaderAL vs;
		CR_RETURN_HR( CreateTexCoordAndPositionVS( vs, *renderContext ) );
		Tr2ShaderAL ps;
		CR_RETURN_HR( CreateSampleTextureFromTexCoordPS( ps, *renderContext ) );

		Tr2ShaderAL shaders2[] = { vs, ps };
		CR_RETURN_HR( m_shaderProgram.Create( shaders2, 2, *renderContext ) );


		Tr2VertexDefinition definition;
		definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
		definition.Add( Tr2VertexDefinition::FLOAT32_2, Tr2VertexDefinition::TEXCOORD );

		CR_RETURN_HR( m_vertexLayout.Create( definition, *renderContext ) );

		const float hw = 0.8f;

		float quad[] = {
			-hw,
			-hw,
			0,
			0,
			1,
			-hw,
			hw,
			0,
			0,
			0,
			hw,
			-hw,
			0,
			1,
			1,

			hw,
			-hw,
			0,
			1,
			1,
			-hw,
			hw,
			0,
			0,
			0,
			hw,
			hw,
			0,
			1,
			0,
		};
		CR_RETURN_HR( m_quadVb.Create( VB_STRIDE, sizeof( quad ) / VB_STRIDE, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, quad, *renderContext ) );

		CR_RETURN_HR( m_sampler.Create(
			Tr2SamplerDescription(
				Tr2RenderContextEnum::TF_POINT,
				Tr2RenderContextEnum::TA_WRAP,
				1,
				0.0f,
				0.0f ),
			*renderContext ) );

		m_texture = texture;
		return S_OK;
	}

	ALResult Render( Tr2RenderContextAL* renderContext )
	{
		CR_RETURN_HR( renderContext->SetVertexLayout( m_vertexLayout ) );
		CR_RETURN_HR( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
		CR_RETURN_HR( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ZENABLE, 0 ) );
		CR_RETURN_HR( renderContext->SetRenderState( Tr2RenderContextEnum::RS_ALPHABLENDENABLE, 0 ) );
		CR_RETURN_HR( renderContext->SetRenderState( Tr2RenderContextEnum::RS_CULLMODE, Tr2RenderContextEnum::CULLMODE_NONE ) );
		CR_RETURN_HR( renderContext->SetStreamSource( 0, m_quadVb, 0, VB_STRIDE ) );
		CR_RETURN_HR( renderContext->SetShaderProgram( m_shaderProgram ) );
		CR_RETURN_HR( renderContext->SetSrv( Tr2RenderContextEnum::PIXEL_SHADER, 0, m_texture ) );
		CR_RETURN_HR( renderContext->SetSampler( Tr2RenderContextEnum::PIXEL_SHADER, 0, m_sampler ) );
		CR_RETURN_HR( renderContext->DrawPrimitive( 0, 2 ) );
		return S_OK;
	}

	ALResult CreateTexCoordAndPositionVS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
	{
		uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( TexCoordAndPosition.vs )
		};

		Tr2ShaderSignatureAL signature;
		signature.Add( Tr2VertexDefinition::TEXCOORD, 0, 0, Tr2ShaderPipelineInputAL::FLOAT, 2 );
		signature.Add( Tr2VertexDefinition::POSITION, 0, 1, Tr2ShaderPipelineInputAL::FLOAT, 3 );

		return shader.Create( Tr2RenderContextEnum::VERTEX_SHADER, bytecode, signature, "", renderContext );
	}

	ALResult CreateSampleTextureFromTexCoordPS( Tr2ShaderAL& shader, Tr2PrimaryRenderContextAL& renderContext )
	{
		uint8_t bytecode[] = {
#include INCLUDE_SHADER_CODE( SampleTextureFromTexCoord.ps )
		};

		Tr2ShaderSignatureAL signature;
		signature.Add( Tr2ShaderRegisterAL::SRV_TEXTURE2D, 0 );
		signature.Add( Tr2ShaderRegisterAL::SAMPLER, 0 );

		return shader.Create( Tr2RenderContextEnum::PIXEL_SHADER, bytecode, signature, "", renderContext );
	}

	Tr2ShaderProgramAL m_shaderProgram;
	Tr2TextureAL m_texture;
	Tr2SamplerStateAL m_sampler;
	Tr2BufferAL m_quadVb;
	Tr2VertexLayoutAL m_vertexLayout;
	static const uint32_t VB_STRIDE = 5 * sizeof( float );
};


struct RayGenData
{
	float viewMatrix[4][4];
	float viewOrigin[3];
	float tanHalfFOV;
	float width;
	float height;
};


void Rotate( float* vector, float angle )
{
	float sa = sin( angle );
	float ca = cos( angle );

	float x = vector[0];
	float z = vector[2];
	vector[0] = x * ca - z * sa;
	vector[2] = x * sa + z * ca;
}

void Transpose( float viewMatrix[4][4] )
{
	std::swap( viewMatrix[0][1], viewMatrix[1][0] );
	std::swap( viewMatrix[0][2], viewMatrix[2][0] );
	std::swap( viewMatrix[0][3], viewMatrix[3][0] );

	std::swap( viewMatrix[1][2], viewMatrix[2][1] );
	std::swap( viewMatrix[1][3], viewMatrix[3][1] );

	std::swap( viewMatrix[2][3], viewMatrix[3][2] );
}

/************* render test *************/

TEST_F( Raytracing, TraceRays )
{
	if( !primaryContext->GetCaps().SupportsRaytracing() )
	{
		GTEST_SKIP() << "Raytracing not supported on this device";
	}

	uint8_t rayGenCode[] = {
#include INCLUDE_SHADER_CODE( RayGen.rs )
	};
	uint8_t missCode[] = {
#include INCLUDE_SHADER_CODE( Miss.rs )
	};
	uint8_t closestHitCode[] = {
#include INCLUDE_SHADER_CODE( ClosestHit.rs )
	};

	const uint32_t PAYLOAD_SIZE = 4 * sizeof( float );

	Tr2ShaderSignatureAL signature;
	signature.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 ); //uniforms
	signature.Add( Tr2ShaderRegisterAL::UAV_TEXTURE2D, 0 ); // RTOutput
	signature.Add( Tr2ShaderRegisterAL::SRV_BUFFER, 1 ); // accelStruct, set as 1 because of metal compute buffer binding (4+1)

	Tr2RtPipelineStateDescriptionAL stateDesc;
	stateDesc.AddShader( L"RayGen_12", Tr2ShaderBytecodeAL( rayGenCode ), L"RayGen", PAYLOAD_SIZE );
	stateDesc.AddShader( L"Miss_5", Tr2ShaderBytecodeAL( missCode ), L"Miss", PAYLOAD_SIZE );
	stateDesc.AddShader( L"ClosestHit_76", Tr2ShaderBytecodeAL( closestHitCode ), L"ClosestHit", PAYLOAD_SIZE );
	stateDesc.AddHitGroup( L"HitGroup", nullptr, L"ClosestHit_76", nullptr );
	stateDesc.AddGlobalSignature( signature );

	Tr2RtPipelineStateAL state;
	ASSERT_HRESULT_SUCCEEDED( state.CreateRtPipelineState( stateDesc, renderContext->GetPrimaryRenderContext() ) );

	Tr2RtShaderTableDescriptionAL shaderTableDesc;
	shaderTableDesc.AddRayGenShader( L"RayGen_12" );
	shaderTableDesc.AddMissShader( L"Miss_5" );
	shaderTableDesc.AddHitGroup( L"HitGroup" );

	Tr2RtShaderTableAL shaderTable;
	ASSERT_HRESULT_SUCCEEDED( shaderTable.Create( shaderTableDesc, state, *primaryContext ) );

	const uint32_t WIDTH = 512;
	const uint32_t HEIGHT = 512;

	Tr2ConstantBufferAL cb;
	cb.Create( 6 * 4 * sizeof( float ), *primaryContext );

	// create output texture for shader
	Tr2TextureAL resultTex;
	ASSERT_HRESULT_SUCCEEDED( resultTex.Create( Tr2BitmapDimensions( WIDTH, HEIGHT, 1, Tr2RenderContextEnum::PIXEL_FORMAT_R8G8B8A8_UNORM ), Tr2GpuUsage::UNORDERED_ACCESS | Tr2GpuUsage::SHADER_RESOURCE, *primaryContext ) );

	Tr2BufferAL vb, ib;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( sizeof( Vector3 ), 8, Tr2GpuUsage::VERTEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeVertices, *primaryContext ) );
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( cubeIndices ) / sizeof( cubeIndices[0] ), Tr2GpuUsage::INDEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeIndices, *primaryContext ) );

	Tr2RtBottomLevelAccelerationStructureAL blas;
	ASSERT_HRESULT_SUCCEEDED( blas.Create( { Tr2RtPositionStreamAL( vb ), Tr2RtIndicesStreamAL( ib ) }, Tr2RtBlasGeometryFlags::OPAQUE_GEOMETRY, Tr2RtBuildFlags::PREFER_FAST_TRACE, *primaryContext ) );

	Tr2RtInstanceAL instance;
	instance.blas = blas.TrinityALImpl_GetObject();
	memset( instance.transform, 0, sizeof( instance.transform ) );
	instance.transform[0][0] = 1;
	instance.transform[1][1] = 1;
	instance.transform[2][2] = 1;
	instance.materialIndex = 0;

	Tr2RtTopLevelAccelerationStructureAL tlas;
	ASSERT_HRESULT_SUCCEEDED( tlas.Create( 1, &instance, Tr2RtBuildFlags::PREFER_FAST_TRACE, *primaryContext ) );

	QuadRenderer quadRenderer;
	ASSERT_HRESULT_SUCCEEDED( quadRenderer.Create( resultTex, primaryContext ) );

	uint32_t g = 127;
	uint32_t offset = 4;
	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 8 ), 1.0f ) );

		float angle = float( g - 127 ) * 0.01f;

		RayGenData* cbData;
		ASSERT_HRESULT_SUCCEEDED( cb.Lock( (void**)&cbData, *renderContext ) );
		memset( cbData, 0, cb.GetSize() );
		cbData->viewMatrix[0][0] = 1;
		cbData->viewMatrix[1][1] = 1;
		cbData->viewMatrix[2][2] = 1;
		cbData->viewMatrix[3][3] = 1;
		cbData->viewOrigin[2] = -3;
		Rotate( cbData->viewMatrix[0], angle );
		Rotate( cbData->viewMatrix[2], angle );
		Rotate( cbData->viewOrigin, angle );
		Transpose( cbData->viewMatrix );
		cbData->tanHalfFOV = 1;
		cbData->width = float( WIDTH );
		cbData->height = float( HEIGHT );
		cb.Unlock( *renderContext );

		float clearColor[] = { 0, 0, float( g & 0xff ) / 255.f, 0 };
		ASSERT_HRESULT_SUCCEEDED( renderContext->ClearUav( resultTex, 0, clearColor ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRtPipelineState( state, L"RayGen_12" ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, Tr2RenderContextEnum::COMPUTE_SHADER, 0 ) );
		// We need to insert a UAV barrier before using the acceleration structures in a raytracing
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::COMPUTE_SHADER, 1, tlas.GetBuffer() ) ); // accelerationStructure
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( Tr2RenderContextEnum::COMPUTE_SHADER, 0, resultTex ) ); // RTOutput

		// mac specific
		renderContext->UseAccelerationStructure( tlas );

		ASSERT_HRESULT_SUCCEEDED( renderContext->DispatchRays( state, shaderTable, L"RayGen_12", WIDTH, HEIGHT, 1 ) );

		ASSERT_HRESULT_SUCCEEDED( quadRenderer.Render( renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( WithValidRenderContext::PresentFrame() );
		g++;
	};

	RunLoop( frame );
}

TEST_F( Raytracing, CanUpdateBlas )
{
	if( !primaryContext->GetCaps().SupportsRaytracing() )
	{
		GTEST_SKIP() << "Raytracing not supported on this device";
	}

	uint8_t rayGenCode[] = {
#include INCLUDE_SHADER_CODE( RayGen.rs )
	};
	uint8_t missCode[] = {
#include INCLUDE_SHADER_CODE( Miss.rs )
	};
	uint8_t closestHitCode[] = {
#include INCLUDE_SHADER_CODE( ClosestHit.rs )
	};

	const uint32_t PAYLOAD_SIZE = 4 * sizeof( float );

	Tr2ShaderSignatureAL signature;
	signature.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 ); //uniforms
	signature.Add( Tr2ShaderRegisterAL::UAV_TEXTURE2D, 0 ); // RTOutput
	signature.Add( Tr2ShaderRegisterAL::SRV_BUFFER, 1 ); // accelStruct, set as 1 because of metal compute buffer binding (4+1)

	Tr2RtPipelineStateDescriptionAL stateDesc;
	stateDesc.AddShader( L"RayGen_12", Tr2ShaderBytecodeAL( rayGenCode ), L"RayGen", PAYLOAD_SIZE );
	stateDesc.AddShader( L"Miss_5", Tr2ShaderBytecodeAL( missCode ), L"Miss", PAYLOAD_SIZE );
	stateDesc.AddShader( L"ClosestHit_76", Tr2ShaderBytecodeAL( closestHitCode ), L"ClosestHit", PAYLOAD_SIZE );
	stateDesc.AddHitGroup( L"HitGroup", nullptr, L"ClosestHit_76", nullptr );
	stateDesc.AddGlobalSignature( signature );

	Tr2RtPipelineStateAL state;
	ASSERT_HRESULT_SUCCEEDED( state.CreateRtPipelineState( stateDesc, renderContext->GetPrimaryRenderContext() ) );

	Tr2RtShaderTableDescriptionAL shaderTableDesc;
	shaderTableDesc.AddRayGenShader( L"RayGen_12" );
	shaderTableDesc.AddMissShader( L"Miss_5" );
	shaderTableDesc.AddHitGroup( L"HitGroup" );

	Tr2RtShaderTableAL shaderTable;
	ASSERT_HRESULT_SUCCEEDED( shaderTable.Create( shaderTableDesc, state, *primaryContext ) );

	const uint32_t WIDTH = 512;
	const uint32_t HEIGHT = 512;

	Tr2ConstantBufferAL cb;
	cb.Create( 6 * 4 * sizeof( float ), *primaryContext );

	// create output texture for shader
	Tr2TextureAL resultTex;
	ASSERT_HRESULT_SUCCEEDED( resultTex.Create( Tr2BitmapDimensions( WIDTH, HEIGHT, 1, Tr2RenderContextEnum::PIXEL_FORMAT_R8G8B8A8_UNORM ), Tr2GpuUsage::UNORDERED_ACCESS | Tr2GpuUsage::SHADER_RESOURCE, *primaryContext ) );

	Tr2BufferAL vb, ib;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( sizeof( Vector3 ), 8, Tr2GpuUsage::VERTEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE, cubeVertices, *primaryContext ) );
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( cubeIndices ) / sizeof( cubeIndices[0] ), Tr2GpuUsage::INDEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeIndices, *primaryContext ) );

	Tr2RtBottomLevelAccelerationStructureAL blas;
	ASSERT_HRESULT_SUCCEEDED( blas.Create( { Tr2RtPositionStreamAL( vb ), Tr2RtIndicesStreamAL( ib ) }, Tr2RtBlasGeometryFlags::OPAQUE_GEOMETRY, Tr2RtBuildFlags::ALLOW_UPDATE, *primaryContext ) );

	Tr2RtInstanceAL instance;
	instance.blas = blas.TrinityALImpl_GetObject();
	memset( instance.transform, 0, sizeof( instance.transform ) );
	instance.transform[0][0] = 1;
	instance.transform[1][1] = 1;
	instance.transform[2][2] = 1;
	instance.materialIndex = 0;

	Tr2RtTopLevelAccelerationStructureAL tlas;
	ASSERT_HRESULT_SUCCEEDED( tlas.Create( 1, &instance, Tr2RtBuildFlags::PREFER_FAST_TRACE, *primaryContext ) );

	QuadRenderer quadRenderer;
	ASSERT_HRESULT_SUCCEEDED( quadRenderer.Create( resultTex, primaryContext ) );

	uint32_t g = 127;
	uint32_t offset = 4;
	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 0 ), 1.0f ) );

		float angle = 0.2f; //float( g - 127 ) * 0.01f;

		RayGenData* cbData;
		ASSERT_HRESULT_SUCCEEDED( cb.Lock( (void**)&cbData, *renderContext ) );
		memset( cbData, 0, cb.GetSize() );
		cbData->viewMatrix[0][0] = 1;
		cbData->viewMatrix[1][1] = 1;
		cbData->viewMatrix[2][2] = 1;
		cbData->viewMatrix[3][3] = 1;
		cbData->viewOrigin[2] = -3;
		Rotate( cbData->viewMatrix[0], angle );
		Rotate( cbData->viewMatrix[2], angle );
		Rotate( cbData->viewOrigin, angle );
		Transpose( cbData->viewMatrix );
		cbData->tanHalfFOV = 1;
		cbData->width = float( WIDTH );
		cbData->height = float( HEIGHT );
		cb.Unlock( *renderContext );

		float dx = sin( g / 100.f ) * 0.1f;
		float dy = cos( g / 100.f ) * 0.1f;
		Vector3 animatedCube[] = {
			Vector3( -1, -1, 1 ),
			Vector3( 1, -1, 1 ),
			Vector3( 1 + dx, 1, 1 + dy ),
			Vector3( -1 + dx, 1, 1 + dy ),
			Vector3( -1, -1, -1 ),
			Vector3( 1, -1, -1 ),
			Vector3( 1 + dx, 1, -1 + dy ),
			Vector3( -1 + dx, 1, -1 + dy ),
		};

		ASSERT_HRESULT_SUCCEEDED( vb.UpdateBuffer( 0, sizeof( animatedCube ), animatedCube, *renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( blas.Update( { Tr2RtPositionStreamAL( vb ), Tr2RtIndicesStreamAL( ib ) }, *renderContext ) );

		float clearColor[] = { 0, 0, float( g & 0xff ) / 255.f, 0 };
		ASSERT_HRESULT_SUCCEEDED( renderContext->ClearUav( resultTex, 0, clearColor ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRtPipelineState( state, L"RayGen_12" ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, Tr2RenderContextEnum::COMPUTE_SHADER, 0 ) );
		// We need to insert a UAV barrier before using the acceleration structures in a raytracing
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::COMPUTE_SHADER, 1, tlas.GetBuffer() ) ); // accelerationStructure
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( Tr2RenderContextEnum::COMPUTE_SHADER, 0, resultTex ) ); // RTOutput

		// mac specific
		renderContext->UseAccelerationStructure( tlas );

		ASSERT_HRESULT_SUCCEEDED( renderContext->DispatchRays( state, shaderTable, L"RayGen_12", WIDTH, HEIGHT, 1 ) );

		ASSERT_HRESULT_SUCCEEDED( quadRenderer.Render( renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( WithValidRenderContext::PresentFrame() );
		g++;
	};

	RunLoop( frame );
}

TEST_F( Raytracing, CanUseLocalConstants )
{
	if( !primaryContext->GetCaps().SupportsRaytracing() )
	{
		GTEST_SKIP() << "Raytracing not supported on this device";
	}

	uint8_t rayGenCode[] = {
#include INCLUDE_SHADER_CODE( RayGen.rs )
	};

	uint8_t missCode[] = {
#include INCLUDE_SHADER_CODE( Miss.rs )
	};

	uint8_t closestHitCode[] = {
#include INCLUDE_SHADER_CODE( ClosestHitWithMaterial.rs )
	};

	Tr2ShaderSignatureAL globalSignature;
	globalSignature.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 ); //uniforms
	globalSignature.Add( Tr2ShaderRegisterAL::UAV_TEXTURE2D, 0 ); //RTOutput
	globalSignature.Add( Tr2ShaderRegisterAL::SRV_BUFFER, 1 ); //AccelStruct

	Tr2ShaderSignatureAL localSignature;
	localSignature.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 1 );

	const uint32_t PAYLOAD_SIZE = 4 * sizeof( float );

	Tr2RtPipelineStateDescriptionAL stateDesc;
	stateDesc.AddShader( L"RayGen_12", Tr2ShaderBytecodeAL( rayGenCode ), L"RayGen", PAYLOAD_SIZE );
	stateDesc.AddShader( L"Miss_5", Tr2ShaderBytecodeAL( missCode ), L"Miss", PAYLOAD_SIZE );
	stateDesc.AddShader( L"ClosestHit_76", Tr2ShaderBytecodeAL( closestHitCode ), L"ClosestHit", PAYLOAD_SIZE );
	stateDesc.AddHitGroup( L"HitGroup", nullptr, L"ClosestHit_76", nullptr, localSignature );
	stateDesc.AddGlobalSignature( globalSignature );

	Tr2RtPipelineStateAL state;
	ASSERT_HRESULT_SUCCEEDED( state.CreateRtPipelineState( stateDesc, renderContext->GetPrimaryRenderContext() ) );

	float* materialData;

	Tr2ConstantBufferAL cb1;
	cb1.Create( 4 * 4, *primaryContext );
	cb1.Lock( (void**)&materialData, *renderContext );
	materialData[0] = 1;
	materialData[1] = 0;
	materialData[2] = 1;
	materialData[3] = 1;
	cb1.Unlock( *renderContext );

	Tr2ConstantBufferAL cb2;
	cb2.Create( 4 * 4, *primaryContext );
	cb2.Lock( (void**)&materialData, *renderContext );
	materialData[0] = 1;
	materialData[1] = 1;
	materialData[2] = 0;
	materialData[3] = 1;
	cb2.Unlock( *renderContext );


	Tr2RtShaderTableDescriptionAL shaderTableDesc;
	shaderTableDesc.AddRayGenShader( L"RayGen_12" );
	shaderTableDesc.AddMissShader( L"Miss_5" );
	shaderTableDesc.AddHitGroup( L"HitGroup", Tr2RtLocalMaterialDescriptionAL().SetConstants( 1, cb1 ) );
	shaderTableDesc.AddHitGroup( L"HitGroup", Tr2RtLocalMaterialDescriptionAL().SetConstants( 1, cb2 ) );

	const uint32_t WIDTH = 512;
	const uint32_t HEIGHT = 512;

	Tr2ConstantBufferAL cb;
	cb.Create( 6 * 4 * sizeof( float ), *primaryContext );

	Tr2TextureAL result;
	result.Create( Tr2BitmapDimensions( WIDTH, HEIGHT, 1, Tr2RenderContextEnum::PIXEL_FORMAT_R32G32B32A32_FLOAT ), Tr2GpuUsage::UNORDERED_ACCESS | Tr2GpuUsage::SHADER_RESOURCE, *primaryContext );

	Tr2BufferAL vb, ib;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( sizeof( Vector3 ), 8, Tr2GpuUsage::VERTEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeVertices, *primaryContext ) );
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( cubeIndices ) / sizeof( cubeIndices[0] ), Tr2GpuUsage::INDEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeIndices, *primaryContext ) );

	Tr2RtBottomLevelAccelerationStructureAL blas;
	ASSERT_HRESULT_SUCCEEDED( blas.Create( { Tr2RtPositionStreamAL( vb ), Tr2RtIndicesStreamAL( ib ) }, Tr2RtBlasGeometryFlags::OPAQUE_GEOMETRY, Tr2RtBuildFlags::PREFER_FAST_TRACE, *primaryContext ) );

	Tr2RtInstanceAL instances[2];
	instances[0].blas = blas.TrinityALImpl_GetObject();
	memset( instances[0].transform, 0, sizeof( instances[0].transform ) );
	instances[0].transform[0][0] = 0.5f;
	instances[0].transform[1][1] = 0.5f;
	instances[0].transform[2][2] = 0.5f;
	instances[0].transform[0][3] = -0.6f;
	instances[0].materialIndex = 0;

	instances[1].blas = blas.TrinityALImpl_GetObject();
	memset( instances[1].transform, 0, sizeof( instances[1].transform ) );
	instances[1].transform[0][0] = 0.5f;
	instances[1].transform[1][1] = 0.5f;
	instances[1].transform[2][2] = 0.5f;
	instances[1].transform[0][3] = 0.6f;
	instances[1].materialIndex = 1;


	Tr2RtTopLevelAccelerationStructureAL tlas;
	ASSERT_HRESULT_SUCCEEDED( tlas.Create( 2, instances, Tr2RtBuildFlags::PREFER_FAST_TRACE, *primaryContext ) );

	QuadRenderer quadRenderer;
	ASSERT_HRESULT_SUCCEEDED( quadRenderer.Create( result, primaryContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 8 ), 1.0f ) );

		Tr2RtShaderTableAL shaderTable;
		ASSERT_HRESULT_SUCCEEDED( shaderTable.Create( shaderTableDesc, state, *primaryContext ) );

		float angle = float( g - 127 ) * 0.01f;

		RayGenData* cbData;
		ASSERT_HRESULT_SUCCEEDED( cb.Lock( (void**)&cbData, *renderContext ) );
		memset( cbData, 0, cb.GetSize() );
		cbData->viewMatrix[0][0] = 1;
		cbData->viewMatrix[1][1] = 1;
		cbData->viewMatrix[2][2] = 1;
		cbData->viewMatrix[3][3] = 1;
		cbData->viewOrigin[2] = -3;
		Rotate( cbData->viewMatrix[0], angle );
		Rotate( cbData->viewMatrix[2], angle );
		Rotate( cbData->viewOrigin, angle );
		Transpose( cbData->viewMatrix );
		cbData->tanHalfFOV = 1;
		cbData->width = float( WIDTH );
		cbData->height = float( HEIGHT );
		cb.Unlock( *renderContext );

		float clearColor[] = { 0, float( g & 0xff ) / 255.f, 0, 0 };
		ASSERT_HRESULT_SUCCEEDED( renderContext->ClearUav( result, 0, clearColor ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRtPipelineState( state, L"RayGen_12" ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, Tr2RenderContextEnum::COMPUTE_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::COMPUTE_SHADER, 1, tlas.GetBuffer() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( Tr2RenderContextEnum::COMPUTE_SHADER, 0, result ) );

		renderContext->UseAccelerationStructure( tlas );

		ASSERT_HRESULT_SUCCEEDED( renderContext->DispatchRays( state, shaderTable, L"RayGen_12", WIDTH, HEIGHT, 1 ) );

		ASSERT_HRESULT_SUCCEEDED( quadRenderer.Render( renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( WithValidRenderContext::PresentFrame() );
		g++;
	};

	RunLoop( frame );
}

// RayGen adds ViewMat[0].x (1) to green and the miss shader writes red, so on screen
// a yellow hit is (1,2,0), a magenta hit (1,1,1) and a miss (1,1,0)
const float YELLOW_HIT[] = { 1, 2, 0 };
const float MAGENTA_HIT[] = { 1, 1, 1 };

void ExpectHitColumns( Tr2TextureAL& result, uint32_t width, uint32_t height, const float* leftExpected, const float* rightExpected, Tr2RenderContextAL& renderContext )
{
	const float miss[] = { 1, 1, 0 };

	const void* data;
	uint32_t pitch;
	ASSERT_HRESULT_SUCCEEDED( result.MapForReading( Tr2TextureSubresource( 0 ), data, pitch, renderContext ) );
	ON_BLOCK_EXIT( [&] { result.UnmapForReading( renderContext ); } );

	const float* row = reinterpret_cast<const float*>( static_cast<const uint8_t*>( data ) + ( height / 2 ) * pitch );
	uint32_t leftHits = 0, rightHits = 0;
	for( uint32_t x = 0; x < width; ++x )
	{
		const float* pixel = row + x * 4;
		if( pixel[0] == miss[0] && pixel[1] == miss[1] && pixel[2] == miss[2] )
		{
			continue;
		}
		const float* expected = x < width / 2 ? leftExpected : rightExpected;
		ASSERT_EQ( expected[0], pixel[0] ) << "at x=" << x;
		ASSERT_EQ( expected[1], pixel[1] ) << "at x=" << x;
		ASSERT_EQ( expected[2], pixel[2] ) << "at x=" << x;
		( x < width / 2 ? leftHits : rightHits )++;
	}
	EXPECT_GT( leftHits, 0u );
	EXPECT_GT( rightHits, 0u );
}

TEST_F( Raytracing, CanUpdateShaderTable )
{
	if( !primaryContext->GetCaps().SupportsRaytracing() )
	{
		GTEST_SKIP() << "Raytracing not supported on this device";
	}

	uint8_t rayGenCode[] = {
#include INCLUDE_SHADER_CODE( RayGen.rs )
	};

	uint8_t missCode[] = {
#include INCLUDE_SHADER_CODE( Miss.rs )
	};

	uint8_t closestHitCode[] = {
#include INCLUDE_SHADER_CODE( ClosestHitWithMaterial.rs )
	};

	Tr2ShaderSignatureAL globalSignature;
	globalSignature.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 ); //uniforms
	globalSignature.Add( Tr2ShaderRegisterAL::UAV_TEXTURE2D, 0 ); //RTOutput
	globalSignature.Add( Tr2ShaderRegisterAL::SRV_BUFFER, 1 ); //AccelStruct

	Tr2ShaderSignatureAL localSignature;
	localSignature.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 1 );

	const uint32_t PAYLOAD_SIZE = 4 * sizeof( float );

	Tr2RtPipelineStateDescriptionAL stateDesc;
	stateDesc.AddShader( L"RayGen_12", Tr2ShaderBytecodeAL( rayGenCode ), L"RayGen", PAYLOAD_SIZE );
	stateDesc.AddShader( L"Miss_5", Tr2ShaderBytecodeAL( missCode ), L"Miss", PAYLOAD_SIZE );
	stateDesc.AddShader( L"ClosestHit_76", Tr2ShaderBytecodeAL( closestHitCode ), L"ClosestHit", PAYLOAD_SIZE );
	stateDesc.AddHitGroup( L"HitGroup", nullptr, L"ClosestHit_76", nullptr, localSignature );
	stateDesc.AddGlobalSignature( globalSignature );

	Tr2RtPipelineStateAL state;
	ASSERT_HRESULT_SUCCEEDED( state.CreateRtPipelineState( stateDesc, renderContext->GetPrimaryRenderContext() ) );

	const float magenta[] = { 1, 0, 1, 1 };
	const float yellow[] = { 1, 1, 0, 1 };

	float* materialData;

	Tr2ConstantBufferAL cbMagenta;
	cbMagenta.Create( 4 * 4, *primaryContext );
	cbMagenta.Lock( (void**)&materialData, *renderContext );
	memcpy( materialData, magenta, sizeof( magenta ) );
	cbMagenta.Unlock( *renderContext );

	Tr2ConstantBufferAL cbYellow;
	cbYellow.Create( 4 * 4, *primaryContext );
	cbYellow.Lock( (void**)&materialData, *renderContext );
	memcpy( materialData, yellow, sizeof( yellow ) );
	cbYellow.Unlock( *renderContext );

	const uint32_t WIDTH = 512;
	const uint32_t HEIGHT = 512;

	Tr2ConstantBufferAL cb;
	cb.Create( 6 * 4 * sizeof( float ), *primaryContext );

	Tr2TextureAL result;
	ASSERT_HRESULT_SUCCEEDED( result.Create( Tr2BitmapDimensions( WIDTH, HEIGHT, 1, Tr2RenderContextEnum::PIXEL_FORMAT_R32G32B32A32_FLOAT ), Tr2GpuUsage::UNORDERED_ACCESS | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::READ, *primaryContext ) );

	Tr2BufferAL vb, ib;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( sizeof( Vector3 ), 8, Tr2GpuUsage::VERTEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeVertices, *primaryContext ) );
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( cubeIndices ) / sizeof( cubeIndices[0] ), Tr2GpuUsage::INDEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeIndices, *primaryContext ) );

	Tr2RtBottomLevelAccelerationStructureAL blas;
	ASSERT_HRESULT_SUCCEEDED( blas.Create( { Tr2RtPositionStreamAL( vb ), Tr2RtIndicesStreamAL( ib ) }, Tr2RtBlasGeometryFlags::OPAQUE_GEOMETRY, Tr2RtBuildFlags::PREFER_FAST_TRACE, *primaryContext ) );

	Tr2RtInstanceAL instances[2];
	instances[0].blas = blas.TrinityALImpl_GetObject();
	memset( instances[0].transform, 0, sizeof( instances[0].transform ) );
	instances[0].transform[0][0] = 0.5f;
	instances[0].transform[1][1] = 0.5f;
	instances[0].transform[2][2] = 0.5f;
	instances[0].transform[0][3] = -0.6f;
	instances[0].materialIndex = 0;

	instances[1].blas = blas.TrinityALImpl_GetObject();
	memset( instances[1].transform, 0, sizeof( instances[1].transform ) );
	instances[1].transform[0][0] = 0.5f;
	instances[1].transform[1][1] = 0.5f;
	instances[1].transform[2][2] = 0.5f;
	instances[1].transform[0][3] = 0.6f;
	instances[1].materialIndex = 1;

	Tr2RtTopLevelAccelerationStructureAL tlas;
	ASSERT_HRESULT_SUCCEEDED( tlas.Create( 2, instances, Tr2RtBuildFlags::PREFER_FAST_TRACE, *primaryContext ) );

	// One table kept alive across more than a full back-buffer cycle: the materials swap every frame
	// and the record count grows past the initial buffer capacity half way through
	const uint32_t FRAMES = 8;
	const uint32_t GROW_FROM_FRAME = 4;
	const size_t EXTRA_HIT_GROUPS = 4096;

	Tr2RtShaderTableAL shaderTable;
	Tr2RtShaderTableDescriptionAL shaderTableDesc;

	for( uint32_t frame = 0; frame < FRAMES; ++frame )
	{
		const bool swapped = ( frame & 1 ) != 0;
		auto& leftMaterial = swapped ? cbYellow : cbMagenta;
		auto& rightMaterial = swapped ? cbMagenta : cbYellow;

		shaderTableDesc.Clear();
		shaderTableDesc.AddRayGenShader( L"RayGen_12" );
		shaderTableDesc.AddMissShader( L"Miss_5" );
		shaderTableDesc.AddHitGroup( L"HitGroup", Tr2RtLocalMaterialDescriptionAL().SetConstants( 1, leftMaterial ) );
		shaderTableDesc.AddHitGroup( L"HitGroup", Tr2RtLocalMaterialDescriptionAL().SetConstants( 1, rightMaterial ) );
		if( frame >= GROW_FROM_FRAME )
		{
			for( size_t i = 0; i < EXTRA_HIT_GROUPS; ++i )
			{
				shaderTableDesc.AddHitGroup( L"HitGroup", Tr2RtLocalMaterialDescriptionAL().SetConstants( 1, cbMagenta ) );
			}
		}

		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000, 1.0f ) );

		if( frame == 0 )
		{
			ASSERT_HRESULT_FAILED( shaderTable.Update( shaderTableDesc, state, *primaryContext ) );
			ASSERT_FALSE( shaderTable.IsValid() );
			ASSERT_HRESULT_SUCCEEDED( shaderTable.Create( shaderTableDesc, state, *primaryContext ) );
		}
		else
		{
			ASSERT_HRESULT_SUCCEEDED( shaderTable.Update( shaderTableDesc, state, *primaryContext ) );
		}
		ASSERT_TRUE( shaderTable.IsValid() );

		RayGenData* cbData;
		ASSERT_HRESULT_SUCCEEDED( cb.Lock( (void**)&cbData, *renderContext ) );
		memset( cbData, 0, cb.GetSize() );
		cbData->viewMatrix[0][0] = 1;
		cbData->viewMatrix[1][1] = 1;
		cbData->viewMatrix[2][2] = 1;
		cbData->viewMatrix[3][3] = 1;
		cbData->viewOrigin[2] = -3;
		cbData->tanHalfFOV = 1;
		cbData->width = float( WIDTH );
		cbData->height = float( HEIGHT );
		cb.Unlock( *renderContext );

		const float clearColor[] = { 0, 0, 0, 0 };
		ASSERT_HRESULT_SUCCEEDED( renderContext->ClearUav( result, 0, clearColor ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRtPipelineState( state, L"RayGen_12" ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, Tr2RenderContextEnum::COMPUTE_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::COMPUTE_SHADER, 1, tlas.GetBuffer() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( Tr2RenderContextEnum::COMPUTE_SHADER, 0, result ) );

		renderContext->UseAccelerationStructure( tlas );

		ASSERT_HRESULT_SUCCEEDED( renderContext->DispatchRays( state, shaderTable, L"RayGen_12", WIDTH, HEIGHT, 1 ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		ASSERT_HRESULT_SUCCEEDED( WithValidRenderContext::PresentFrame() );
	}

	// Last frame was swapped: left cube yellow, right cube magenta
	ExpectHitColumns( result, WIDTH, HEIGHT, YELLOW_HIT, MAGENTA_HIT, *renderContext );
}

TEST_F( Raytracing, CanRebuildShaderTableWithinFrame )
{
	if( !primaryContext->GetCaps().SupportsRaytracing() )
	{
		GTEST_SKIP() << "Raytracing not supported on this device";
	}

	uint8_t rayGenCode[] = {
#include INCLUDE_SHADER_CODE( RayGen.rs )
	};

	uint8_t missCode[] = {
#include INCLUDE_SHADER_CODE( Miss.rs )
	};

	uint8_t closestHitCode[] = {
#include INCLUDE_SHADER_CODE( ClosestHitWithMaterial.rs )
	};

	Tr2ShaderSignatureAL globalSignature;
	globalSignature.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 ); //uniforms
	globalSignature.Add( Tr2ShaderRegisterAL::UAV_TEXTURE2D, 0 ); //RTOutput
	globalSignature.Add( Tr2ShaderRegisterAL::SRV_BUFFER, 1 ); //AccelStruct

	Tr2ShaderSignatureAL localSignature;
	localSignature.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 1 );

	const uint32_t PAYLOAD_SIZE = 4 * sizeof( float );

	Tr2RtPipelineStateDescriptionAL stateDesc;
	stateDesc.AddShader( L"RayGen_12", Tr2ShaderBytecodeAL( rayGenCode ), L"RayGen", PAYLOAD_SIZE );
	stateDesc.AddShader( L"Miss_5", Tr2ShaderBytecodeAL( missCode ), L"Miss", PAYLOAD_SIZE );
	stateDesc.AddShader( L"ClosestHit_76", Tr2ShaderBytecodeAL( closestHitCode ), L"ClosestHit", PAYLOAD_SIZE );
	stateDesc.AddHitGroup( L"HitGroup", nullptr, L"ClosestHit_76", nullptr, localSignature );
	stateDesc.AddGlobalSignature( globalSignature );

	Tr2RtPipelineStateAL state;
	ASSERT_HRESULT_SUCCEEDED( state.CreateRtPipelineState( stateDesc, renderContext->GetPrimaryRenderContext() ) );

	const float magenta[] = { 1, 0, 1, 1 };
	const float yellow[] = { 1, 1, 0, 1 };

	float* materialData;

	Tr2ConstantBufferAL cbMagenta;
	cbMagenta.Create( 4 * 4, *primaryContext );
	cbMagenta.Lock( (void**)&materialData, *renderContext );
	memcpy( materialData, magenta, sizeof( magenta ) );
	cbMagenta.Unlock( *renderContext );

	Tr2ConstantBufferAL cbYellow;
	cbYellow.Create( 4 * 4, *primaryContext );
	cbYellow.Lock( (void**)&materialData, *renderContext );
	memcpy( materialData, yellow, sizeof( yellow ) );
	cbYellow.Unlock( *renderContext );

	const uint32_t WIDTH = 512;
	const uint32_t HEIGHT = 512;

	Tr2ConstantBufferAL cb;
	cb.Create( 6 * 4 * sizeof( float ), *primaryContext );

	Tr2TextureAL first, second;
	ASSERT_HRESULT_SUCCEEDED( first.Create( Tr2BitmapDimensions( WIDTH, HEIGHT, 1, Tr2RenderContextEnum::PIXEL_FORMAT_R32G32B32A32_FLOAT ), Tr2GpuUsage::UNORDERED_ACCESS | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::READ, *primaryContext ) );
	ASSERT_HRESULT_SUCCEEDED( second.Create( Tr2BitmapDimensions( WIDTH, HEIGHT, 1, Tr2RenderContextEnum::PIXEL_FORMAT_R32G32B32A32_FLOAT ), Tr2GpuUsage::UNORDERED_ACCESS | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::READ, *primaryContext ) );

	Tr2BufferAL vb, ib;
	ASSERT_HRESULT_SUCCEEDED( vb.Create( sizeof( Vector3 ), 8, Tr2GpuUsage::VERTEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeVertices, *primaryContext ) );
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( cubeIndices ) / sizeof( cubeIndices[0] ), Tr2GpuUsage::INDEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeIndices, *primaryContext ) );

	Tr2RtBottomLevelAccelerationStructureAL blas;
	ASSERT_HRESULT_SUCCEEDED( blas.Create( { Tr2RtPositionStreamAL( vb ), Tr2RtIndicesStreamAL( ib ) }, Tr2RtBlasGeometryFlags::OPAQUE_GEOMETRY, Tr2RtBuildFlags::PREFER_FAST_TRACE, *primaryContext ) );

	Tr2RtInstanceAL instances[2];
	instances[0].blas = blas.TrinityALImpl_GetObject();
	memset( instances[0].transform, 0, sizeof( instances[0].transform ) );
	instances[0].transform[0][0] = 0.5f;
	instances[0].transform[1][1] = 0.5f;
	instances[0].transform[2][2] = 0.5f;
	instances[0].transform[0][3] = -0.6f;
	instances[0].materialIndex = 0;

	instances[1].blas = blas.TrinityALImpl_GetObject();
	memset( instances[1].transform, 0, sizeof( instances[1].transform ) );
	instances[1].transform[0][0] = 0.5f;
	instances[1].transform[1][1] = 0.5f;
	instances[1].transform[2][2] = 0.5f;
	instances[1].transform[0][3] = 0.6f;
	instances[1].materialIndex = 1;

	Tr2RtTopLevelAccelerationStructureAL tlas;
	ASSERT_HRESULT_SUCCEEDED( tlas.Create( 2, instances, Tr2RtBuildFlags::PREFER_FAST_TRACE, *primaryContext ) );

	// One table rebuilt twice per frame with the materials swapped in between, each build dispatched
	// before the next: the first dispatch must still read its own records when the GPU gets to it
	Tr2RtShaderTableAL shaderTable;
	Tr2RtShaderTableDescriptionAL shaderTableDesc;

	auto describe = [&]( Tr2ConstantBufferAL& leftMaterial, Tr2ConstantBufferAL& rightMaterial ) {
		shaderTableDesc.Clear();
		shaderTableDesc.AddRayGenShader( L"RayGen_12" );
		shaderTableDesc.AddMissShader( L"Miss_5" );
		shaderTableDesc.AddHitGroup( L"HitGroup", Tr2RtLocalMaterialDescriptionAL().SetConstants( 1, leftMaterial ) );
		shaderTableDesc.AddHitGroup( L"HitGroup", Tr2RtLocalMaterialDescriptionAL().SetConstants( 1, rightMaterial ) );
	};

	auto trace = [&]( Tr2TextureAL& target ) {
		const float clearColor[] = { 0, 0, 0, 0 };
		ASSERT_HRESULT_SUCCEEDED( renderContext->ClearUav( target, 0, clearColor ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRtPipelineState( state, L"RayGen_12" ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, Tr2RenderContextEnum::COMPUTE_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::COMPUTE_SHADER, 1, tlas.GetBuffer() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( Tr2RenderContextEnum::COMPUTE_SHADER, 0, target ) );

		renderContext->UseAccelerationStructure( tlas );

		ASSERT_HRESULT_SUCCEEDED( renderContext->DispatchRays( state, shaderTable, L"RayGen_12", WIDTH, HEIGHT, 1 ) );
	};

	const uint32_t FRAMES = 4;
	for( uint32_t frame = 0; frame < FRAMES; ++frame )
	{
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000, 1.0f ) );

		RayGenData* cbData;
		ASSERT_HRESULT_SUCCEEDED( cb.Lock( (void**)&cbData, *renderContext ) );
		memset( cbData, 0, cb.GetSize() );
		cbData->viewMatrix[0][0] = 1;
		cbData->viewMatrix[1][1] = 1;
		cbData->viewMatrix[2][2] = 1;
		cbData->viewMatrix[3][3] = 1;
		cbData->viewOrigin[2] = -3;
		cbData->tanHalfFOV = 1;
		cbData->width = float( WIDTH );
		cbData->height = float( HEIGHT );
		cb.Unlock( *renderContext );

		describe( cbMagenta, cbYellow );
		if( frame == 0 )
		{
			ASSERT_HRESULT_SUCCEEDED( shaderTable.Create( shaderTableDesc, state, *primaryContext ) );
		}
		else
		{
			ASSERT_HRESULT_SUCCEEDED( shaderTable.Update( shaderTableDesc, state, *primaryContext ) );
		}
		trace( first );

		describe( cbYellow, cbMagenta );
		ASSERT_HRESULT_SUCCEEDED( shaderTable.Update( shaderTableDesc, state, *primaryContext ) );
		trace( second );

		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		ASSERT_HRESULT_SUCCEEDED( WithValidRenderContext::PresentFrame() );
	}

	ExpectHitColumns( first, WIDTH, HEIGHT, MAGENTA_HIT, YELLOW_HIT, *renderContext );
	ExpectHitColumns( second, WIDTH, HEIGHT, YELLOW_HIT, MAGENTA_HIT, *renderContext );
}

#if TRINITY_PLATFORM == TRINITY_METAL

struct PerObjectData
{
	Vector4 material;
	Vector4 clipData;
};


TEST_F( Raytracing, CanUsePerObjectData )
{
	uint8_t rayGenCode[] = {
#include INCLUDE_SHADER_CODE( RayGen.rs )
	};

	uint8_t missCode[] = {
#include INCLUDE_SHADER_CODE( Miss.rs )
	};

	uint8_t closestHitCode[] = {
#include INCLUDE_SHADER_CODE( ClosestHitWithMaterial.rs )
	};

	Tr2ShaderSignatureAL globalSignature;
	globalSignature.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 0 ); //uniforms
	globalSignature.Add( Tr2ShaderRegisterAL::UAV_TEXTURE2D, 0 ); //RTOutput
	globalSignature.Add( Tr2ShaderRegisterAL::SRV_BUFFER, 1 ); //AccelStruct

	Tr2ShaderSignatureAL localSignature;
	localSignature.Add( Tr2ShaderRegisterAL::CONSTANT_BUFFER, 1 );

	const uint32_t PAYLOAD_SIZE = 4 * sizeof( float );

	Tr2RtPipelineStateDescriptionAL stateDesc;
	stateDesc.AddShader( L"RayGen_12", Tr2ShaderBytecodeAL( rayGenCode ), L"RayGen", PAYLOAD_SIZE );
	stateDesc.AddShader( L"Miss_5", Tr2ShaderBytecodeAL( missCode ), L"Miss", PAYLOAD_SIZE );
	stateDesc.AddShader( L"ClosestHit_76", Tr2ShaderBytecodeAL( closestHitCode ), L"ClosestHitWithPerObjData", PAYLOAD_SIZE );
	stateDesc.AddHitGroup( L"HitGroup", nullptr, L"ClosestHit_76", nullptr, localSignature );
	stateDesc.AddGlobalSignature( globalSignature );

	Tr2RtPipelineStateAL state;
	ASSERT_HRESULT_SUCCEEDED( state.CreateRtPipelineState( stateDesc, *renderContext ) );

	PerObjectData* materialData;

	Tr2ConstantBufferAL cb1;
	cb1.Create( sizeof( PerObjectData ), *renderContext );
	cb1.Lock( (void**)&materialData, *renderContext );
	materialData->material.x = 1;
	materialData->material.y = 0;
	materialData->material.z = 1;
	materialData->material.w = 1;

	materialData->clipData.x = 1;
	materialData->clipData.y = 1;
	materialData->clipData.z = 1;
	materialData->clipData.w = 1;
	cb1.Unlock( *renderContext );

	Tr2ConstantBufferAL cb2;
	cb2.Create( sizeof( PerObjectData ), *renderContext );
	cb2.Lock( (void**)&materialData, *renderContext );
	materialData->material.x = 1;
	materialData->material.y = 1;
	materialData->material.z = 0;
	materialData->material.w = 1;

	materialData->clipData.x = 0;
	materialData->clipData.y = 0;
	materialData->clipData.z = 0;
	materialData->clipData.w = 1;
	cb2.Unlock( *renderContext );

	Tr2RtShaderTableDescriptionAL shaderTableDesc;
	shaderTableDesc.AddRayGenShader( L"RayGen_12" );
	shaderTableDesc.AddMissShader( L"Miss_5" );
	shaderTableDesc.AddHitGroup( L"HitGroup", Tr2RtLocalMaterialDescriptionAL().SetConstants( 1, cb1 ) );
	shaderTableDesc.AddHitGroup( L"HitGroup", Tr2RtLocalMaterialDescriptionAL().SetConstants( 1, cb2 ) );

	const uint32_t WIDTH = 512;
	const uint32_t HEIGHT = 512;

	Tr2ConstantBufferAL cb;
	cb.Create( 6 * 4 * sizeof( float ), *renderContext );

	Tr2TextureAL result;
	result.Create( Tr2BitmapDimensions( WIDTH, HEIGHT, 1, Tr2RenderContextEnum::PIXEL_FORMAT_R32G32B32A32_FLOAT ), Tr2GpuUsage::UNORDERED_ACCESS | Tr2GpuUsage::SHADER_RESOURCE, *renderContext );

	Tr2BufferAL vb, ib;
	// UNSURE ABOUT CPUUSAGE AND HOW TO NAVIGATE THAT ONE, need to have leave it like this for now because of possible metal bug w. buffers
#if TRINITY_PLATFORM == TRINITY_METAL
	ASSERT_HRESULT_SUCCEEDED( vb.Create( sizeof( Vector3 ), 8, Tr2GpuUsage::VERTEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE_OFTEN, cubeVertices, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( cubeIndices ) / sizeof( cubeIndices[0] ), Tr2GpuUsage::INDEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE_OFTEN, cubeIndices, *renderContext ) );

#else
	ASSERT_HRESULT_SUCCEEDED( vb.Create( sizeof( Vector3 ), 8, Tr2GpuUsage::VERTEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeVertices, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( ib.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R16_UINT, sizeof( cubeIndices ) / sizeof( cubeIndices[0] ), Tr2GpuUsage::INDEX_BUFFER | Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::NONE, cubeIndices, *renderContext ) );
#endif

	Tr2RtBottomLevelAccelerationStructureAL blas;
	ASSERT_HRESULT_SUCCEEDED( blas.Create( { Tr2RtPositionStreamAL( vb ), Tr2RtIndicesStreamAL( ib ) }, Tr2RtBlasGeometryFlags::OPAQUE_GEOMETRY, Tr2RtBuildFlags::PREFER_FAST_TRACE, *renderContext ) );

	Tr2RtInstanceAL instances[2];
	instances[0].blas = blas;
	memset( instances[0].transform, 0, sizeof( instances[0].transform ) );
	instances[0].transform[0][0] = 0.5f;
	instances[0].transform[1][1] = 0.5f;
	instances[0].transform[2][2] = 0.5f;
	instances[0].transform[0][3] = -0.6f;
	instances[0].materialIndex = 0;

	instances[1].blas = blas;
	memset( instances[1].transform, 0, sizeof( instances[1].transform ) );
	instances[1].transform[0][0] = 0.5f;
	instances[1].transform[1][1] = 0.5f;
	instances[1].transform[2][2] = 0.5f;
	instances[1].transform[0][3] = 0.6f;
	instances[1].materialIndex = 1;


	Tr2RtTopLevelAccelerationStructureAL tlas;
	ASSERT_HRESULT_SUCCEEDED( tlas.Create( 2, instances, Tr2RtBuildFlags::PREFER_FAST_TRACE, *renderContext ) );

	QuadRenderer quadRenderer;
	ASSERT_HRESULT_SUCCEEDED( quadRenderer.Create( result, renderContext ) );

	uint32_t g = 127;

	auto frame = [&] {
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( g & 0xff ) << 8 ), 1.0f ) );

		Tr2RtShaderTableAL shaderTable;
		ASSERT_HRESULT_SUCCEEDED( shaderTable.Create( shaderTableDesc, state, *renderContext ) );

		float angle = float( g - 127 ) * 0.01f;

		RayGenData* cbData;
		ASSERT_HRESULT_SUCCEEDED( cb.Lock( (void**)&cbData, *renderContext ) );
		memset( cbData, 0, cb.GetSize() );
		cbData->viewMatrix[0][0] = 1;
		cbData->viewMatrix[1][1] = 1;
		cbData->viewMatrix[2][2] = 1;
		cbData->viewMatrix[3][3] = 1;
		cbData->viewOrigin[2] = -3;
		//Rotate( cbData->viewMatrix[0], angle );
		//Rotate( cbData->viewMatrix[2], angle );
		//Rotate( cbData->viewOrigin, angle );
		Transpose( cbData->viewMatrix );
		cbData->tanHalfFOV = 1;
		cbData->width = float( WIDTH );
		cbData->height = float( HEIGHT );
		cb.Unlock( *renderContext );

		float clearColor[] = { 0, float( g & 0xff ) / 255.f, 0, 0 };
		ASSERT_HRESULT_SUCCEEDED( renderContext->ClearUav( result, 0, clearColor ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRtPipelineState( state, L"RayGen_12" ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetConstants( cb, Tr2RenderContextEnum::COMPUTE_SHADER, 0 ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetSrv( Tr2RenderContextEnum::COMPUTE_SHADER, 1, tlas.GetBuffer() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetUav( Tr2RenderContextEnum::COMPUTE_SHADER, 0, result ) );

		renderContext->UseAccelerationStructure( tlas );

		ASSERT_HRESULT_SUCCEEDED( renderContext->DispatchRays( state, shaderTable, L"RayGen_12", WIDTH, HEIGHT, 1 ) );

		ASSERT_HRESULT_SUCCEEDED( quadRenderer.Render( renderContext ) );

		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		MakeTestScreenShot();
		ASSERT_HRESULT_SUCCEEDED( WithValidRenderContext::PresentFrame() );
		g++;
	};

	RunLoop( frame );
}


#endif

#endif
