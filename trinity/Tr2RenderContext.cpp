// Copyright © 2013 CCP ehf.

#include "StdAfx.h"
#include "Tr2RenderContext.h"
#include "Tr2VariableStore.h"
#include "Tr2RenderTarget.h"
#include "Tr2PerObjectData.h"
#include "TriRenderBatch.h"
#include "Shader/Tr2Shader.h"
#include "TbbStub.h"
#include "Tr2Renderer.h"
#include "TriSettingsRegistrar.h"
#include "Tr2RingBuffer.h"
#include "Tr2SwapChain.h"
#include "TriDevice.h"

#include "Shader/Tr2Effect.h"
#include <atomic>


bool g_gdrEnabled = true;

TRI_REGISTER_SETTING( "gdrEnabled", g_gdrEnabled );


CCP_STATS_DECLARE( batchCount, "Trinity/batchCount", true, CST_COUNTER_HIGH, "Batches rendered per frame" );
CCP_STATS_DECLARE( batchNormalDraws, "Trinity/batchNormalDraws", true, CST_COUNTER_HIGH, "Normal batch draw calls per frame" );
CCP_STATS_DECLARE( batchIndirectDraws, "Trinity/batchIndirectDraws", true, CST_COUNTER_HIGH, "Draw calls in ExecuteIndirect() per frame" );
CCP_STATS_DECLARE( batchExecuteIndirectCalls, "Trinity/batchExecuteIndirectCalls", true, CST_COUNTER_HIGH, "ExecuteIndirect() batch calls per frame" );

namespace
{

Tr2EnumerableThreadSpecific<Tr2BindlessResourcesAL> s_perThreadUsedTextures;

void UseTextures( ITriRenderBatchAccumulator* batches, const BlueSharedString& techniqueName, Tr2RenderContextAL& renderContext )
{
#if TRINITY_PLATFORM_SUPPORTS_HEAP_VIEW
	TRINITY_STATS_ZONE( __FUNCTION__ );
	Tr2BindlessResourcesAL usedTextures;

	usedTextures.Add( Tr2Renderer::GetFallbackTexture( Tr2EffectResource::TEXTURE_2D, "" ) );
	usedTextures.Add( Tr2Renderer::GetFallbackTexture( Tr2EffectResource::TEXTURE_3D, "" ) );
	usedTextures.Add( Tr2Renderer::GetFallbackTexture( Tr2EffectResource::TEXTURE_CUBE, "" ) );

	auto ProcessBatch = [&techniqueName]( auto& batch, Tr2BindlessResourcesAL& resources ) {
		uint32_t technique;
		if( batch.m_shader->GetTechniqueIndex( techniqueName, technique ) )
		{
			batch.m_material->GetUsedBindlessTextures( technique, resources );
		}
	};
	auto ProcessBatches = [&ProcessBatch, &usedTextures]( auto& batches ) {
		const size_t partitionSize = 500;
		if( batches.size() > partitionSize )
		{
			Tr2ParallelFor( Tr2BlockedRange<size_t>( 0, batches.size(), partitionSize ), [&]( Tr2BlockedRange<size_t> range ) {
				for( auto i = range.begin(); i != range.end(); ++i )
				{
					ProcessBatch( batches[i], s_perThreadUsedTextures.local() );
				}
			} );
			for( auto& threadResources : s_perThreadUsedTextures )
			{
				usedTextures.Add( threadResources );
				threadResources.Clear();
			}
		}
		else
		{
			for( auto& batch : batches )
			{
				ProcessBatch( batch, usedTextures );
			}
		}
	};
	ProcessBatches( batches->GetGdprBatches() );
	ProcessBatches( batches->GetBatches() );
	{
		TRINITY_STATS_ZONE( "renderContext.UseResources" );
		renderContext.UseResources( Tr2UseResourceDestination::RENDER, Tr2GpuUsage::SHADER_RESOURCE, usedTextures );
	}
#endif
}

void SubmitGeometry( const Tr2RenderBatch& batch, Tr2RenderContext& renderContext )
{
	auto& esm = GetEffectStateManager( renderContext );
	renderContext.SetTopology( batch.m_topology );
	esm.ApplyVertexDeclaration( batch.m_vertexDeclaration );
	if( batch.m_vertexStreams[0] )
	{
		esm.ApplyStreamSource( 0, *batch.m_vertexStreams[0], 0, batch.m_stride[0] );
	}
	if( batch.m_vertexStreams[1] )
	{
		esm.ApplyStreamSource( 1, *batch.m_vertexStreams[1], 0, batch.m_stride[1] );
	}
	if( batch.m_indexBuffer )
	{
		esm.ApplyIndexBuffer( *batch.m_indexBuffer, batch.m_indexStride );
		renderContext.DrawIndexedInstanced( batch.m_indexCountPerInstance, batch.m_instanceCount, batch.m_startIndexLocation, batch.m_baseVertexLocation, batch.m_startInstanceLocation );
	}
	else
	{
		renderContext.DrawInstanced( batch.m_indexCountPerInstance, batch.m_instanceCount, batch.m_startIndexLocation, batch.m_startInstanceLocation );
	}
}

}

using namespace Tr2RenderContextEnum;

bool g_renderContextIsBeingDestroyed = false;

namespace
{

// Engine-side state of the main thread render context
struct MainThreadRenderContext
{
	MainThreadRenderContext() :
		esm( device.GetRenderContext() )
	{
		esm.Initialize();
		pickingObjectLowBitsVariable = GlobalStore().RegisterVariable( "pickingObjectLowBits", 0 );
		pickingObjectHighBitsVariable = GlobalStore().RegisterVariable( "pickingObjectHighBits", 0 );
		areaIdVariable = GlobalStore().RegisterVariable( "areaId", 0 );
	}

	Tr2DeviceAL device;
	Tr2EffectStateManager esm;
	Tr2ConstantBufferAL perObjectConstantBuffers[CBUFFER_COUNT];
	TriVariable* pickingObjectLowBitsVariable;
	TriVariable* pickingObjectHighBitsVariable;
	TriVariable* areaIdVariable;
};

// Set once by CreateGlobalTr2DeviceAL() and never changed or freed afterwards, so that any thread can
// read it and hold on to the device. Freeing it at exit would only risk running device teardown after
// the systems it depends on are gone.
std::atomic<MainThreadRenderContext*> s_globalDevice{ nullptr };

MainThreadRenderContext& GetGlobalDeviceState()
{
	MainThreadRenderContext* state = s_globalDevice.load( std::memory_order_acquire );
	CCP_ASSERT_M( state, "The global device is created in InitializeTrinity(); it is used before that" );
	return *state;
}

MainThreadRenderContext& GetMainThreadState( Tr2RenderContext& renderContext )
{
	MainThreadRenderContext& state = GetGlobalDeviceState();
	CCP_ASSERT( &renderContext == &state.device.GetRenderContext() );
	return state;
}

}

Tr2EffectStateManager& GetEffectStateManager( Tr2RenderContext& renderContext )
{
	return GetMainThreadState( renderContext ).esm;
}

Tr2ConstantBufferAL* GetPerObjectConstantBuffer( Tr2RenderContext& renderContext, int buffer )
{
	return &GetMainThreadState( renderContext ).perObjectConstantBuffers[buffer];
}

Tr2RenderTargetPtr Tr2PythonRenderContext::GetDefaultBackBufferDeprecated()
{
	auto swapChain = gTriDev ? gTriDev->GetMainSwapChain() : nullptr;
	auto backBuffer = swapChain ? swapChain->GetBackBuffer() : nullptr;
	if( backBuffer && backBuffer->IsAttached() && backBuffer->GetRenderTarget().IsValid() )
	{
		return backBuffer;
	}
	return Tr2RenderTargetPtr();
}

Tr2RenderContextEnum::PixelFormat Tr2PythonRenderContext::GetBackBufferFormatDeprecated()
{
	auto backBuffer = GetDefaultBackBufferDeprecated();
	return backBuffer ? backBuffer->GetFormat() : Tr2RenderContextEnum::PIXEL_FORMAT_UNKNOWN;
}

void CreateGlobalTr2DeviceAL()
{
	CCP_ASSERT_M( !s_globalDevice.load( std::memory_order_relaxed ), "The global device is created only once" );
	s_globalDevice.store( new MainThreadRenderContext(), std::memory_order_release );
}

void DestroyGlobalTr2DeviceAL()
{
	MainThreadRenderContext& state = GetGlobalDeviceState();

	g_renderContextIsBeingDestroyed = true;

	// These would otherwise outlive the GPU device and look valid after it is recreated.
	// The effect state manager needs nothing here: TriDevice::ReleaseDeviceResources( TRISTORAGE_ALL ),
	// which runs before every call to this function, already resets it.
	for( auto& buffer : state.perObjectConstantBuffers )
	{
		buffer = Tr2ConstantBufferAL();
	}
	state.device.Destroy();

	g_renderContextIsBeingDestroyed = false;
}

Tr2DeviceAL& GetGlobalTr2DeviceAL()
{
	return GetGlobalDeviceState().device;
}

namespace
{
const char* s_passNames[] = {
	"Pass #1",
	"Pass #2",
	"Pass #3",
	"Pass #4",
	"Pass #5",
	"Pass #6",
	"Pass #7",
	"Pass #8",
	"Pass #...",
};

const char* GetPassName( size_t passIndex )
{
	return s_passNames[std::min( passIndex, sizeof( s_passNames ) / sizeof( s_passNames[0] ) )];
}

}

void RenderBatchesInOrder( Tr2RenderContext& renderContext, ITriRenderBatchAccumulator* batches, const BlueSharedString& techniqueName )
{
	Tr2RingBuffer::GetInstance<Float4x3>().PrepareBuffer( renderContext );
	Tr2RingBuffer::GetInstance<Tr2MorphTargetAnimationData>().PrepareBuffer( renderContext );
	Tr2RingBuffer::GetInstance<Tr2ChildBoosterInstanceData>().PrepareBuffer( renderContext );

	D3DPERF_EVENT( L"Tr2RenderContext::RenderBatchesInOrder" );

	TRINITY_STATS_ZONE( "Direct drawing (sorted)" );
#if TRINITY_PLATFORM != TRINITY_METAL
	GPU_REGION( renderContext, "Direct drawing (sorted)" );
#endif

	UseTextures( batches, techniqueName, renderContext );

	Tr2ConstantBufferAL* perObjectConstantBuffers[CBUFFER_COUNT];
	for( uint32_t i = 0; i != CBUFFER_COUNT; ++i )
	{
		perObjectConstantBuffers[i] = GetPerObjectConstantBuffer( renderContext, i );
	}

	auto& esm = GetEffectStateManager( renderContext );
	const Tr2PerObjectData* curPerObjectData = nullptr;
	Tr2Shader* lastShader = nullptr;
	uint32_t technique = 0;
	uint32_t passCount = 0;
	uint32_t shaderMask = 0;

	for( auto& batch : batches->GetBatches() )
	{
		if( batch.m_renderingMode != Tr2EffectStateManager::RM_ANY )
		{
			esm.ApplyStandardStates( batch.m_renderingMode );
		}

		if( batch.m_shader != lastShader )
		{
			if( !batch.m_shader->GetTechniqueIndex( techniqueName, technique ) )
			{
				continue;
			}
			passCount = batch.m_shader->GetPassCount( technique );
			if( passCount == 0 )
			{
				continue;
			}
			shaderMask = batch.m_shader->GetShaderTypeMask( technique );
			lastShader = batch.m_shader;
		}

		const char* effectPath = dynamic_cast<Tr2Effect*>( batch.m_material )->GetEffectPathName();
		TRINITY_STATS_ZONE( effectPath );

#if TRINITY_PLATFORM == TRINITY_DIRECTX12
		GPU_REGION( renderContext, effectPath );
#endif

		if( batch.m_objectData && ( batch.m_objectData != curPerObjectData ) )
		{
			batch.m_objectData->SetPerObjectDataToDevice( perObjectConstantBuffers, shaderMask, renderContext );
			curPerObjectData = batch.m_objectData;
		}

		for( uint32_t passIx = 0; passIx < passCount; ++passIx )
		{
			D3DPERF_EVENT1( L"Pass %i", passIx );

			batch.m_shader->ApplyAllStateForPass( technique, passIx, renderContext );
			batch.m_material->ApplyMaterialDataForPass( technique, passIx, renderContext );

			Tr2GpuProfiler::GetProfiler().Begin( batch.m_material, GetPassName( passIx ), renderContext );
			SubmitGeometry( batch, renderContext );
			Tr2GpuProfiler::GetProfiler().End( renderContext );

			CCP_STATS_INC( batchCount );
			CCP_STATS_INC( batchNormalDraws );
		}
	}
}

bool TechniqueInBatch( const std::vector<Tr2RenderBatch>& batches, const BlueSharedString& techniqueName )
{
	Tr2Shader* prevShader = nullptr;
	for( auto& batch : batches )
	{
		if( batch.m_shader == prevShader )
		{
			continue;
		}
		prevShader = batch.m_shader;
		uint32_t technique;
		if( !batch.m_shader->GetTechniqueIndex( techniqueName, technique ) )
		{
			continue;
		}
		const uint32_t passCount = batch.m_shader->GetPassCount( technique );
		if( passCount == 0 )
		{
			continue;
		}
		return true;
	}
	return false;
}

static void RenderBatchGroup( std::vector<Tr2RenderBatch>::const_iterator startBatch, const BlueSharedString& techniqueName, Tr2ConstantBufferAL** buffers, Tr2RenderContext& renderContext )
{
	auto& esm = GetEffectStateManager( renderContext );

	auto& firstBatch = *startBatch;
	auto endBatch = startBatch + firstBatch.m_groupCount;

	if( firstBatch.m_renderingMode != Tr2EffectStateManager::RM_ANY )
	{
		esm.ApplyStandardStates( firstBatch.m_renderingMode );
	}

	auto currentShader = firstBatch.m_material->GetShaderStateInterface();
	uint32_t technique;
	if( !currentShader->GetTechniqueIndex( techniqueName, technique ) )
	{
		return;
	}
	const uint32_t passCount = currentShader->GetPassCount( technique );
	if( passCount == 0 )
	{
		return;
	}

	const char* effectPath = dynamic_cast<Tr2Effect*>( startBatch->m_material )->GetEffectPathName();
	TRINITY_STATS_ZONE( effectPath );
#if TRINITY_PLATFORM == TRINITY_DIRECTX12
	GPU_REGION( renderContext, effectPath );
#endif

	const auto currentShaderMask = currentShader->GetShaderTypeMask( technique );

	esm.ApplyVertexDeclaration( firstBatch.m_vertexDeclaration );
	if( firstBatch.m_vertexStreams[0] )
	{
		esm.ApplyStreamSource( 0, *firstBatch.m_vertexStreams[0], 0, firstBatch.m_stride[0] );
	}
	if( firstBatch.m_vertexStreams[1] )
	{
		esm.ApplyStreamSource( 1, *firstBatch.m_vertexStreams[1], 0, firstBatch.m_stride[1] );
	}
	if( firstBatch.m_indexBuffer )
	{
		esm.ApplyIndexBuffer( *firstBatch.m_indexBuffer, firstBatch.m_indexStride );
	}

	for( uint32_t passIx = 0; passIx < passCount; ++passIx )
	{
		auto batch = startBatch;

		const auto& passDesc = currentShader->GetEffectDescription().techniques[technique].passes[passIx];

		currentShader->ApplyAllStateForPass( technique, passIx, renderContext );

		for( auto batch = startBatch; batch != endBatch; ++batch )
		{
			batch->m_material->ApplyMaterialDataForPass( technique, passIx, renderContext );
			if( batch->m_objectData )
			{
				batch->m_objectData->SetPerObjectDataToDevice( buffers, currentShaderMask, renderContext );
			}
			renderContext.SetTopology( batch->m_topology );
			Tr2GpuProfiler::GetProfiler().Begin( batch->m_material, GetPassName( passIx ), renderContext );
			if( firstBatch.m_indexBuffer )
			{
				renderContext.DrawIndexedInstanced( batch->m_indexCountPerInstance, batch->m_instanceCount, batch->m_startIndexLocation, batch->m_baseVertexLocation, batch->m_startInstanceLocation );
			}
			else
			{
				renderContext.DrawInstanced( batch->m_indexCountPerInstance, batch->m_instanceCount, batch->m_startIndexLocation, batch->m_startInstanceLocation );
			}
			Tr2GpuProfiler::GetProfiler().End( renderContext );
		}
		CCP_STATS_ADD( batchCount, firstBatch.m_groupCount );
		CCP_STATS_ADD( batchNormalDraws, firstBatch.m_groupCount );
	}
}

static void RenderSortedBatches( const std::vector<Tr2RenderBatch>& batches, const BlueSharedString& techniqueName, Tr2RenderContext& renderContext )
{
	if( batches.empty() )
	{
		return;
	}

	TRINITY_STATS_ZONE( "Direct drawing" );
#if TRINITY_PLATFORM != TRINITY_METAL
	GPU_REGION( renderContext, "Direct drawing" );
#endif

	Tr2ConstantBufferAL* perObjectConstantBuffers[CBUFFER_COUNT];
	for( uint32_t i = 0; i != CBUFFER_COUNT; ++i )
	{
		perObjectConstantBuffers[i] = GetPerObjectConstantBuffer( renderContext, i );
	}

	for( auto firstBatch = batches.begin(); firstBatch != batches.end(); )
	{
		RenderBatchGroup( firstBatch, techniqueName, perObjectConstantBuffers, renderContext );
		firstBatch += firstBatch->m_groupCount;
	}
}

static void RenderGdprBatches( Tr2RenderContext& renderContext, ITriRenderBatchAccumulator* batches, const BlueSharedString& techniqueName )
{

	TRINITY_STATS_ZONE( __FUNCTION__ );

	renderContext.SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES );

	auto& gdprBatches = batches->GetGdprBatches();

#if TRINITY_PLATFORM == TRINITY_DIRECTX12 || TRINITY_PLATFORM == TRINITY_METAL
	if( g_gdrEnabled )
	{
		TRINITY_STATS_ZONE( "Indirect drawing" );
#if TRINITY_PLATFORM != TRINITY_METAL
		GPU_REGION( renderContext, "Indirect drawing" );
#endif

		static Tr2IndirectDrawBuffer s_buffer;
		if( !s_buffer.IsValid() )
		{
			s_buffer.Create( 1024 * 1024 );
			if( !s_buffer.IsValid() )
			{
				return;
			}
		}

		s_buffer.SetFrameNumbers( renderContext.GetDevice().GetRecordingFrameNumber(), renderContext.GetDevice().GetRenderedFrameNumber() );

		struct Bin
		{
			Tr2IndirectDrawBufferWriter writer;
			uint32_t firstIndex;
			uint32_t endIndex;
			uint32_t technique;
			uint32_t pass;
			bool binStart;
		};

		std::vector<Bin> writers;
		writers.reserve( gdprBatches.size() );

		{
			TRINITY_STATS_ZONE( "Prepare" );

			uint32_t size = uint32_t( gdprBatches.size() );
			uint32_t endIndex = 0;
			for( uint32_t firstIndex = 0; firstIndex < size; firstIndex = endIndex )
			{
				auto& firstBatch = gdprBatches[firstIndex];
				endIndex = firstIndex + firstBatch.m_groupCount;

				uint32_t technique;
				if( !firstBatch.m_shader->GetTechniqueIndex( techniqueName, technique ) )
				{
					continue;
				}
				const uint32_t passCount = firstBatch.m_shader->GetPassCount( technique );
				if( passCount == 0 )
				{
					continue;
				}

				for( uint32_t passIx = 0; passIx < passCount; ++passIx )
				{
					const auto& passDesc = firstBatch.m_shader->GetEffectDescription().techniques[technique].passes[passIx];
					const uint32_t MAX_BATCHES = 64;
					for( auto batch = firstIndex; batch < endIndex; batch += MAX_BATCHES )
					{
						Tr2IndirectDrawBufferWriter writer( s_buffer, passDesc.indirectLayout, std::min( MAX_BATCHES, uint32_t( endIndex - batch ) ), renderContext );
						writers.push_back( { writer, batch, std::min( endIndex, batch + MAX_BATCHES ), technique, passIx, batch == firstIndex } );
					}
				}
			}
		}

		{
			TRINITY_STATS_ZONE( "Record All" );

			auto RecordBin = [&]( Bin& bin ) {
				TRINITY_STATS_ZONE( "Record" );
				for( uint32_t k = bin.firstIndex; k < bin.endIndex; ++k )
				{
					auto& batch = gdprBatches[k];
					batch.m_material->ApplyConstantBuffers( bin.technique, bin.pass, bin.writer, renderContext );
					if( batch.m_objectData )
					{
						batch.m_objectData->ApplyConstantBuffers( bin.writer, renderContext );
					}
					else if( bin.writer.HasPerObjectData( Tr2RenderContextEnum::VERTEX_SHADER ) || bin.writer.HasPerObjectData( Tr2RenderContextEnum::PIXEL_SHADER ) )
					{
						// Unwritten per-object root CBV addresses in the indirect args hang the GPU
						static const uint8_t s_zeroPerObjectData[4096] = {};
						bin.writer.SetPerObjectData( Tr2RenderContextEnum::VERTEX_SHADER, s_zeroPerObjectData, sizeof( s_zeroPerObjectData ) );
						bin.writer.SetPerObjectData( Tr2RenderContextEnum::PIXEL_SHADER, s_zeroPerObjectData, sizeof( s_zeroPerObjectData ) );
						static std::atomic<uint32_t> s_missingObjectDataLogs = 0;
						if( s_missingObjectDataLogs.fetch_add( 1 ) < 50 )
						{
							auto* effect = dynamic_cast<Tr2Effect*>( batch.m_material );
							CCP_LOGERR( "GDPR: effect '%s' declares perObjectData but the c++ batch provides no perObjectData; drawing with zeroed perObjectData", effect ? effect->GetEffectPathName() : "<unknown>" );
						}
					}
					bin.writer.DrawIndexed( batch.m_indexCountPerInstance, batch.m_instanceCount, batch.m_startIndexLocation, batch.m_baseVertexLocation, batch.m_startInstanceLocation );
					bin.writer.Next();
				}
			};

			Tr2ParallelDo( begin( writers ), end( writers ), RecordBin );
		}

		s_buffer.CopyArguments();

		{
			TRINITY_STATS_ZONE( "Submit" );

			auto& esm = GetEffectStateManager( renderContext );
			uint32_t drawCalls = 0;
			for( auto& bin : writers )
			{
				auto& firstBatch = gdprBatches[bin.firstIndex];

				const char* effectPath = dynamic_cast<Tr2Effect*>( firstBatch.m_material )->GetEffectPathName();
				TRINITY_STATS_ZONE( effectPath );
#if TRINITY_PLATFORM == TRINITY_DIRECTX12
				GPU_REGION( renderContext, effectPath );
#endif

				if( bin.binStart )
				{
					esm.ApplyVertexDeclaration( firstBatch.m_vertexDeclaration );
					if( firstBatch.m_vertexStreams[0] )
					{
						esm.ApplyStreamSource( 0, *firstBatch.m_vertexStreams[0], 0, firstBatch.m_stride[0] );
					}
					if( firstBatch.m_vertexStreams[1] )
					{
						esm.ApplyStreamSource( 1, *firstBatch.m_vertexStreams[1], 0, firstBatch.m_stride[1] );
					}
					esm.ApplyIndexBuffer( *firstBatch.m_indexBuffer, firstBatch.m_indexStride );

					firstBatch.m_shader->ApplyAllStateForPass( bin.technique, bin.pass, renderContext );
					firstBatch.m_material->ApplyMaterialDataForPass( bin.technique, bin.pass, renderContext );
#if TRINITY_PLATFORM == TRINITY_DIRECTX12
					renderContext.SetAllState();
					renderContext.FlushGraphicsBarriersDx12();
#elif TRINITY_PLATFORM == TRINITY_METAL
					renderContext.CheckDrawResources();
#endif
				}
				s_buffer.Submit( bin.writer );
				drawCalls += bin.endIndex - bin.firstIndex;
			}
			CCP_STATS_ADD( batchExecuteIndirectCalls, writers.size() );
			CCP_STATS_ADD( batchIndirectDraws, drawCalls );
			CCP_STATS_ADD( batchCount, drawCalls );
		}
		return;
	}
#endif

	RenderSortedBatches( gdprBatches, techniqueName, renderContext );
}

void RenderBatchesSortedByEffect( Tr2RenderContext& renderContext, ITriRenderBatchAccumulator* batches, const BlueSharedString& techniqueName )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );
	D3DPERF_EVENT( L"Tr2EffectStateManager::RenderBatchesSortedByEffect" );

	Tr2RingBuffer::GetInstance<Float4x3>().PrepareBuffer( renderContext );
	Tr2RingBuffer::GetInstance<Tr2MorphTargetAnimationData>().PrepareBuffer( renderContext );
	Tr2RingBuffer::GetInstance<Tr2ChildBoosterInstanceData>().PrepareBuffer( renderContext );

	UseTextures( batches, techniqueName, renderContext );

	RenderGdprBatches( renderContext, batches, techniqueName );
	RenderSortedBatches( batches->GetBatches(), techniqueName, renderContext );
}

void RenderBatches( Tr2RenderContext& renderContext, ITriRenderBatchAccumulator* batches, const BlueSharedString& techniqueName )
{
	Tr2RingBuffer::GetInstance<Float4x3>().PrepareBuffer( renderContext );
	Tr2RingBuffer::GetInstance<Tr2MorphTargetAnimationData>().PrepareBuffer( renderContext );
	Tr2RingBuffer::GetInstance<Tr2ChildBoosterInstanceData>().PrepareBuffer( renderContext );

	if( batches->IsChainedByEffect() )
	{
		RenderBatchesSortedByEffect( renderContext, batches, techniqueName );
	}
	else
	{
		RenderBatchesInOrder( renderContext, batches, techniqueName );
	}
}

void RenderBatchesWithOverride( Tr2RenderContext& renderContext, ITriRenderBatchAccumulator* batches, Tr2Material* overrideEffect, const BlueSharedString& techniqueName )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );

	if( !overrideEffect )
	{
		RenderBatches( renderContext, batches, techniqueName );
		return;
	}

	Tr2RingBuffer::GetInstance<Float4x3>().PrepareBuffer( renderContext );
	Tr2RingBuffer::GetInstance<Tr2MorphTargetAnimationData>().PrepareBuffer( renderContext );
	Tr2RingBuffer::GetInstance<Tr2ChildBoosterInstanceData>().PrepareBuffer( renderContext );

	D3DPERF_EVENT( L"RenderBatchesWithOverride" );

	auto overrideShader = overrideEffect->GetShaderStateInterface();
	if( !overrideShader )
	{
		return;
	}

	UseTextures( batches, techniqueName, renderContext );

	Tr2ConstantBufferAL* perObjectConstantBuffers[CBUFFER_COUNT];
	for( uint32_t i = 0; i != CBUFFER_COUNT; ++i )
	{
		perObjectConstantBuffers[i] = GetPerObjectConstantBuffer( renderContext, i );
	}

	auto overrideMaterial = overrideEffect;
	auto& esm = GetEffectStateManager( renderContext );

	auto RenderBatch = [&]( auto& batch ) {
		uint32_t technique;
		if( !batch.m_shader->GetTechniqueIndex( techniqueName, technique ) )
		{
			return;
		}

		esm.ApplyStandardStates( batch.m_renderingMode );

		uint32_t passCount = overrideShader->GetPassCount( technique );
		for( uint32_t passIx = 0; passIx < passCount; ++passIx )
		{
			D3DPERF_EVENT1( L"Pass %i", passIx );

			auto program = batch.m_shader->ApplyShaderOverride( technique, 0, *overrideShader, passIx, renderContext );
			batch.m_material->ApplyMaterialDataForPassWithOverride( technique, 0, program, renderContext );
			overrideShader->ApplyRenderStates( 0, passIx, renderContext );

			if( batch.m_objectData )
			{
				batch.m_objectData->SetPerObjectDataToDevice( perObjectConstantBuffers, overrideShader->GetShaderTypeMask( 0 ), renderContext );
			}

			Tr2GpuProfiler::GetProfiler().Begin( batch.m_material, GetPassName( passIx ), renderContext );

			SubmitGeometry( batch, renderContext );

			Tr2GpuProfiler::GetProfiler().End( renderContext );

			CCP_STATS_INC( batchCount );
		}
	};

	for( auto& batch : batches->GetGdprBatches() )
	{
		RenderBatch( batch );
	}
	for( auto& batch : batches->GetBatches() )
	{
		RenderBatch( batch );
	}
}

void RenderBatchesForPicking( Tr2RenderContext& renderContext, ITriRenderBatchAccumulator* batches, const BlueSharedString& techniqueName )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );
	D3DPERF_EVENT( L"Tr2EffectStateManager::RenderBatchesForPicking" );

	Tr2RingBuffer::GetInstance<Float4x3>().PrepareBuffer( renderContext );
	Tr2RingBuffer::GetInstance<Tr2MorphTargetAnimationData>().PrepareBuffer( renderContext );
	Tr2RingBuffer::GetInstance<Tr2ChildBoosterInstanceData>().PrepareBuffer( renderContext );

	UseTextures( batches, techniqueName, renderContext );

	const Tr2PerObjectData* curPerObjectData = nullptr;

	Tr2ConstantBufferAL* perObjectConstantBuffers[CBUFFER_COUNT];
	for( uint32_t i = 0; i != CBUFFER_COUNT; ++i )
	{
		perObjectConstantBuffers[i] = GetPerObjectConstantBuffer( renderContext, i );
	}

	auto& state = GetMainThreadState( renderContext );
	for( auto& batch : batches->GetBatches() )
	{
		uint32_t technique;
		if( !batch.m_shader->GetTechniqueIndex( techniqueName, technique ) )
		{
			continue;
		}

		if( batch.m_objectData )
		{
			if( batch.m_objectData != curPerObjectData )
			{
				D3DPERF_EVENT( L"Set per-object data to device" );
				batch.m_objectData->SetPerObjectDataToDevice( perObjectConstantBuffers, batch.m_shader->GetShaderTypeMask( technique ), renderContext );
				curPerObjectData = batch.m_objectData;
			}

			uint64_t pickingPointer = batch.m_objectData->GetPickingPointer();

			uint32_t lowBits = (uint32_t)( ( pickingPointer >> 0 ) & 0xFFFFFFFFL );
			uint32_t highBits = (uint32_t)( ( pickingPointer >> 32 ) & 0xFFFFFFFFL );

			if( state.pickingObjectLowBitsVariable )
			{
				state.pickingObjectLowBitsVariable->SetValue( (int)lowBits );
			}
			if( state.pickingObjectHighBitsVariable )
			{
				state.pickingObjectHighBitsVariable->SetValue( (int)highBits );
			}

			uint32_t areaID = batch.m_pickingData;
			if( state.areaIdVariable )
			{
				state.areaIdVariable->SetValue( (int)areaID );
			}
		}

		uint32_t passCount = batch.m_shader->GetPassCount( technique );
		CCP_ASSERT( passCount == 1 );

		batch.m_shader->ApplyAllStateForPass( technique, 0, renderContext );
		batch.m_material->ApplyMaterialDataForPass( technique, 0, renderContext );
		Tr2GpuProfiler::GetProfiler().Begin( batch.m_material, "", renderContext );
		SubmitGeometry( batch, renderContext );
		Tr2GpuProfiler::GetProfiler().End( renderContext );

		CCP_STATS_INC( batchCount );
	}
}
