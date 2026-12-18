// Copyright © 2023 CCP ehf.

#include "StdAfx.h"

#if ( TRINITY_PLATFORM == TRINITY_DIRECTX11 )

#include "Tr2PrimaryRenderContextDx11.h"
#include "Tr2AdapterStructures.h"
#include "Tr2VideoAdapterInfoALDx11.h"
#include "Tr2BufferALDx11.h"
#include "Tr2TextureALDx11.h"

#include "ALLog.h"


using namespace Tr2RenderContextEnum;

bool g_gatherPipelineStatistics = false;
extern bool g_requestDeviceDebugLayer;

CCP_STATS_DECLARE( dx11IAVertices, "Trinity/AL/Pipeline/IAVertices", false, CST_COUNTER_HIGH, "Number of vertices read by input assembler" );
CCP_STATS_DECLARE( dx11IAPrimitives, "Trinity/AL/Pipeline/IAPrimitives", false, CST_COUNTER_HIGH, "Number of primitives read by input assembler" );
CCP_STATS_DECLARE( dx11VSInvocations, "Trinity/AL/Pipeline/VSInvocations", false, CST_COUNTER_HIGH, "Number of times a vertex shader was invoked" );
CCP_STATS_DECLARE( dx11GSInvocations, "Trinity/AL/Pipeline/GSInvocations", false, CST_COUNTER_HIGH, "Number of times a geometry shader was invoked" );
CCP_STATS_DECLARE( dx11GSPrimitives, "Trinity/AL/Pipeline/GSPrimitives", false, CST_COUNTER_HIGH, "Number of primitives output by a geometry shader" );
CCP_STATS_DECLARE( dx11CInvocations, "Trinity/AL/Pipeline/CInvocations", false, CST_COUNTER_HIGH, "Number of primitives that were sent to the rasterizer" );
CCP_STATS_DECLARE( dx11CPrimitives, "Trinity/AL/Pipeline/CPrimitives", false, CST_COUNTER_HIGH, "Number of primitives that were rendered" );
CCP_STATS_DECLARE( dx11PSInvocations, "Trinity/AL/Pipeline/PSInvocations", false, CST_COUNTER_HIGH, "Number of times a pixel shader was invoked" );
CCP_STATS_DECLARE( dx11HSInvocations, "Trinity/AL/Pipeline/HSInvocations", false, CST_COUNTER_HIGH, "Number of times a hull shader was invoked" );
CCP_STATS_DECLARE( dx11DSInvocations, "Trinity/AL/Pipeline/DSInvocations", false, CST_COUNTER_HIGH, "Number of times a domain shader was invoked" );
CCP_STATS_DECLARE( gpuFrameTime, "Trinity/AL/GpuFrameTime", false, CST_TIME, "Time spent on GPU processing a frame" );

namespace Tr2RenderContextImpl
{
struct NullContext;
extern NullContext s_nullContext;
}

extern bool g_requestDebugMarkers;

Tr2PrimaryRenderContextAL::Tr2PrimaryRenderContextAL() :
	m_usingEXDevice( false ),
	m_softwareAdapter( false ),
	m_recodingFrame( 1 ),
	m_renderedFrame( 0 ),
	m_adapterVendorId( 0 ),
	m_deviceStatisticsQueryEmpty( false ),
	m_upscalingTechnique( nullptr )
{
	m_renderContext.m_owner = this;
	m_renderContext.m_context.Attach( (ID3D11DeviceContext*)&Tr2RenderContextImpl::s_nullContext );
}

Tr2PrimaryRenderContextAL::~Tr2PrimaryRenderContextAL()
{
	if( m_upscalingTechnique )
	{
		delete m_upscalingTechnique;
		m_upscalingTechnique = nullptr;
	}
	Destroy();
}

void Tr2PrimaryRenderContextAL::Destroy()
{
	if( m_upscalingTechnique )
	{
		m_upscalingTechnique->ReleaseResources();
	}

	m_samplerStateFactory.Clear();

	m_memory.Reset();

	m_frameFences.clear();
	m_pendingPresents.clear();

	m_usingEXDevice = false;
	m_softwareAdapter = false;
	m_deviceStatistics = nullptr;

	m_d3dDevice11 = nullptr;
	m_renderContext.m_context.Attach( (ID3D11DeviceContext*)&Tr2RenderContextImpl::s_nullContext );
	m_renderContext.m_annotation = nullptr;

	m_zeroVertexBuffer = Tr2BufferAL();

	m_adapterVendorId = 0;

	m_recodingFrame = 0;
	m_renderedFrame = 0;
}

ALResult Tr2PrimaryRenderContextAL::CreateDevice( uint32_t adapter, const Tr2DeviceDescAL& desc )
{
	Destroy();

	uint32_t dwFlags = 0;

	if( g_requestDeviceDebugLayer )
	{
		dwFlags |= D3D11_CREATE_DEVICE_DEBUG;
	}

	const D3D_FEATURE_LEVEL levelWanted = D3D_FEATURE_LEVEL_11_0;
	D3D_FEATURE_LEVEL levelSupported;
	CComPtr<IDXGIAdapter1> adapterPtr;

	m_softwareAdapter = desc.software;

	if( !desc.software )
	{

		CComPtr<IDXGIOutput> output;
		if( FAILED( Tr2VideoAdapterInfo::GetVideoAdapterDX11( adapter, &adapterPtr, &output ) ) )
		{
			m_softwareAdapter = false;
			return E_FAIL;
		}

		m_adapterVendorId = 0;
		DXGI_ADAPTER_DESC1 desc1;
		if( SUCCEEDED( adapterPtr->GetDesc1( &desc1 ) ) )
		{
			CCP_AL_LOG( "DX11 creating device for adapter %s", (LPCTSTR)CW2A( desc1.Description ) );
			m_adapterVendorId = uint32_t( desc1.VendorId );

			if( desc1.Flags & DXGI_ADAPTER_FLAG_SOFTWARE )
			{
				m_softwareAdapter = true;
			}
		}
	}


	m_renderContext.m_context.Release();
	m_renderContext.m_annotation = nullptr;

	D3D_DRIVER_TYPE driverType = D3D_DRIVER_TYPE_UNKNOWN;
	if( desc.software )
	{
		CCP_AL_LOG( "D3D Creating WARP Device" );
		// can't NULL the adapter
		driverType = D3D_DRIVER_TYPE_WARP;
	}

	CCP_AL_LOG( "DX11: driverType: %i", driverType );

	auto createDevice = [&]() {
		return D3D11CreateDevice(
			desc.software ? NULL : adapterPtr,
			driverType,
			0,
			dwFlags,
			&levelWanted,
			1,
			D3D11_SDK_VERSION,
			&m_d3dDevice11,
			&levelSupported,
			&m_renderContext.m_context );
	};

	HRESULT HR = createDevice();

	if( SUCCEEDED( HR ) )
	{
		if( m_upscalingTechnique )
		{
			m_upscalingTechnique->AttachToDevice( m_d3dDevice11 );
		}
		CCP_AL_LOG( "DX11: device created succesfully" );
	}
	else
	{
		m_d3dDevice11 = nullptr;
		m_renderContext.m_context.Attach( (ID3D11DeviceContext*)&Tr2RenderContextImpl::s_nullContext );

		if( g_requestDeviceDebugLayer )
		{
			// Try once again without DEVICE_DEBUG flag for people without DirectX SDK
			dwFlags &= ~D3D11_CREATE_DEVICE_DEBUG;

			HR = createDevice();

			if( SUCCEEDED( HR ) )
			{
				CCP_AL_LOGWARN( "DX11: Created device without DEVICE_DEBUG flag, no error logging will be available" );
				if( m_upscalingTechnique )
				{
					m_upscalingTechnique->AttachToDevice( m_d3dDevice11 );
				}
			}
			else
			{
				CCP_AL_LOG( "DX11: device creation failed, error 0x%08x", HR );
			}
		}
		else
		{
			CCP_AL_LOG( "DX11: device creation failed, error 0x%08x", HR );
		}
	}

	if( !m_d3dDevice11 || !m_renderContext.m_context )
	{
		CCP_AL_LOGERR( "Failed to D3D11CreateDevice" );
		m_d3dDevice11 = nullptr;
		m_softwareAdapter = false;
		m_renderContext.m_context.Attach( (ID3D11DeviceContext*)&Tr2RenderContextImpl::s_nullContext );
		return E_FAIL;
	}

	float zeroData[4] = { 0.f, 0.f, 0.f, 0.f };
	HR = m_zeroVertexBuffer.Create( 4 * sizeof( float ), 1, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, zeroData, *this );
	if( FAILED( HR ) )
	{
		CCP_AL_LOGERR( "Failed to create zero vertex buffer, %d", HR );
		return HR;
	}

	uint32_t zero = 0;
	m_renderContext.m_context->IASetVertexBuffers( VERTEX_BUFFER_ZERO_STREAM_RESERVED,
								   1,
								   &m_zeroVertexBuffer.m_buffer->m_buffer,
								   &zero,
								   &zero );

	if( dwFlags & D3D11_CREATE_DEVICE_DEBUG )
	{
		// Only allow D3D11 errors to be logged
		CComQIPtr<ID3D11InfoQueue> queue( m_d3dDevice11 );
		if( queue )
		{
			D3D11_MESSAGE_SEVERITY severity[] = {
				D3D11_MESSAGE_SEVERITY_CORRUPTION,
				D3D11_MESSAGE_SEVERITY_ERROR,
			};

			D3D11_INFO_QUEUE_FILTER filter;
			memset( &filter, 0, sizeof( filter ) );
			filter.AllowList.NumSeverities = 2;
			filter.AllowList.pSeverityList = severity;
			queue->PushRetrievalFilter( &filter );
		}
	}

	m_renderContext.m_secondaryDevice11 = m_d3dDevice11;
	if( g_requestDebugMarkers )
	{
		m_renderContext.m_annotation = CComQIPtr<ID3DUserDefinedAnnotation>( m_renderContext.m_context );
	}
	m_renderContext.m_boundDepthStencil = Tr2TextureAL();

	m_frameTimer.Create( *this );

	return S_OK;
}

ALResult Tr2PrimaryRenderContextAL::EndFrame()
{
	m_frameTimer.End( m_renderContext );
	auto frameTime = m_frameTimer.GetTime( m_renderContext );
	if( frameTime > 0 )
	{
#if CCP_STATS_ENABLED
		g_ccpStatistics_gpuFrameTime.Set( frameTime );
#endif
	}

	if( g_gatherPipelineStatistics )
	{
		if( !m_deviceStatistics )
		{
			D3D11_QUERY_DESC queryDesc;
			queryDesc.Query = D3D11_QUERY_PIPELINE_STATISTICS;
			queryDesc.MiscFlags = 0;
			m_d3dDevice11->CreateQuery( &queryDesc, &m_deviceStatistics );
			m_renderContext.m_context->Begin( m_deviceStatistics );
			m_deviceStatisticsQueryEmpty = false;
		}
		else
		{
			if( !m_deviceStatisticsQueryEmpty )
			{
				m_renderContext.m_context->End( m_deviceStatistics );
				m_deviceStatisticsQueryEmpty = true;
			}

			D3D11_QUERY_DATA_PIPELINE_STATISTICS GPUProbeStats;
			if( m_deviceStatisticsQueryEmpty &&
				m_renderContext.m_context->GetData( m_deviceStatistics, &GPUProbeStats, sizeof( GPUProbeStats ), 0 ) == S_OK )
			{
				CCP_STATS_SET( dx11IAVertices, GPUProbeStats.IAVertices );
				CCP_STATS_SET( dx11IAPrimitives, GPUProbeStats.IAPrimitives );
				CCP_STATS_SET( dx11VSInvocations, GPUProbeStats.VSInvocations );
				CCP_STATS_SET( dx11GSInvocations, GPUProbeStats.GSInvocations );
				CCP_STATS_SET( dx11GSPrimitives, GPUProbeStats.GSPrimitives );
				CCP_STATS_SET( dx11CInvocations, GPUProbeStats.CInvocations );
				CCP_STATS_SET( dx11CPrimitives, GPUProbeStats.CPrimitives );
				CCP_STATS_SET( dx11PSInvocations, GPUProbeStats.PSInvocations );
				CCP_STATS_SET( dx11HSInvocations, GPUProbeStats.HSInvocations );
				CCP_STATS_SET( dx11DSInvocations, GPUProbeStats.DSInvocations );

				m_renderContext.m_context->Begin( m_deviceStatistics );
				m_deviceStatisticsQueryEmpty = false;
			}
		}
	}

	{
		bool foundFence = false;
		for( auto& fence : m_frameFences )
		{
			if( !fence.recordedFrame )
			{
				m_renderContext.m_context->End( fence.query );
				fence.recordedFrame = m_recodingFrame;
				foundFence = true;
				break;
			}
		}
		if( !foundFence )
		{
			FrameFence fence;
			fence.recordedFrame = m_recodingFrame;

			D3D11_QUERY_DESC desc;
			desc.Query = D3D11_QUERY_EVENT;
			desc.MiscFlags = 0;
			m_d3dDevice11->CreateQuery( &desc, &fence.query );
			m_renderContext.m_context->End( fence.query );

			m_frameFences.push_back( fence );
		}
	}

	if( m_pendingPresents.empty() )
	{
		m_renderContext.m_context->Flush();
	}
	ExecutePendingPresents();

	++m_recodingFrame;

	for( auto& fence : m_frameFences )
	{
		if( fence.recordedFrame )
		{
			HRESULT hr = m_renderContext.m_context->GetData( fence.query, nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH );
			if( hr != S_FALSE )
			{
				m_renderedFrame = std::max( m_renderedFrame, fence.recordedFrame );
				fence.recordedFrame = 0;
			}
		}
	}

	CComQIPtr<ID3D11InfoQueue> queue( m_d3dDevice11 );
	if( queue )
	{
		static std::vector<char> buffer;
		UINT64 count = queue->GetNumStoredMessagesAllowedByRetrievalFilter();
		for( UINT64 i = 0; i < count; ++i )
		{
			SIZE_T messageLength;
			if( SUCCEEDED( queue->GetMessage( i, nullptr, &messageLength ) ) )
			{
				if( buffer.size() < messageLength )
				{
					buffer.resize( messageLength );
				}
				D3D11_MESSAGE* message = (D3D11_MESSAGE*)&buffer[0];
				if( SUCCEEDED( queue->GetMessage( i, message, &messageLength ) ) )
				{
					switch( message->Severity )
					{
					case D3D11_MESSAGE_SEVERITY_CORRUPTION:
					case D3D11_MESSAGE_SEVERITY_ERROR:
						CCP_AL_LOGERR( "%s", message->pDescription );
						break;
					case D3D11_MESSAGE_SEVERITY_WARNING:
						CCP_AL_LOGWARN( "%s", message->pDescription );
						break;
					case D3D11_MESSAGE_SEVERITY_INFO:
						CCP_AL_LOGWARN( "%s", message->pDescription );
						break;
					}
				}
			}
		}
		queue->ClearStoredMessages();
	}

	m_frameTimer.Begin( m_renderContext );
	m_renderContext.SetRenderTarget( Tr2TextureAL() );

	return S_OK;
}

void Tr2PrimaryRenderContextAL::ScheduleSwapChainPresentDx11( IDXGISwapChain* swapChain, const Tr2TextureAL& backBuffer, uint32_t presentInterval )
{
	for( auto& pending : m_pendingPresents )
	{
		if( pending.swapChain == swapChain )
		{
			pending.presentInterval = presentInterval;
			return;
		}
	}
	m_pendingPresents.push_back( { swapChain, backBuffer, presentInterval } );
}

Tr2RenderContextAL& Tr2PrimaryRenderContextAL::GetRenderContext()
{
	return m_renderContext;
}

void Tr2PrimaryRenderContextAL::ExecutePendingPresents()
{
	for( auto& pending : m_pendingPresents )
	{
		// swap chains scheduled for presenting might have been destroyed since
		if( !pending.backBuffer.IsValid() )
		{
			continue;
		}
		HRESULT hr = pending.swapChain->Present( pending.presentInterval, 0 );
		if( FAILED( hr ) )
		{
			CCP_AL_LOGERR( "Tr2SwapChainAL::Present failed (0x%08x)", hr );
		}
	}
	m_pendingPresents.clear();
}

bool Tr2PrimaryRenderContextAL::IsValid()
{
	return m_d3dDevice11 != nullptr && m_renderContext.m_context.p != (ID3D11DeviceContext*)&Tr2RenderContextImpl::s_nullContext;
}

const Tr2CapsAL& Tr2PrimaryRenderContextAL::GetCaps() const
{
	return m_caps;
}


Tr2UpscalingAL::Result Tr2PrimaryRenderContextAL::EnableUpscaling( Tr2UpscalingAL::Technique tech, Tr2UpscalingAL::Setting setting, bool frameGeneration, uint32_t adapter )
{
	if( m_upscalingTechnique )
	{
		delete m_upscalingTechnique;
		m_upscalingTechnique = nullptr;
	}

	if( tech == Tr2UpscalingAL::Technique::NONE )
	{
		return Tr2UpscalingAL::Result::OK;
	}

	// find the technique
	auto supportedTechnique = std::find( std::begin( TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES ), std::end( TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES ), tech );
	if( supportedTechnique == std::end( TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES ) )
	{
		return Tr2UpscalingAL::Result::TECHNIQUE_NOT_SUPPORTED;
	}

	m_upscalingTechnique = TrinityALImpl::CreateUpscalingTechnique( m_renderContext, tech, setting, frameGeneration, adapter );
	if( m_upscalingTechnique == nullptr )
	{
		return Tr2UpscalingAL::Result::TECHNIQUE_NOT_SUPPORTED;
	}

	return Tr2UpscalingAL::Result::OK;
}

Tr2UpscalingContextAL* Tr2PrimaryRenderContextAL::GetUpscalingContext( uint32_t upscalingContextId ) const
{
	if( m_upscalingTechnique == nullptr )
	{
		return nullptr;
	}

	return m_upscalingTechnique->GetContext( upscalingContextId );
}

Tr2UpscalingContextAL* Tr2PrimaryRenderContextAL::CreateUpscalingContext( Tr2UpscalingAL::UpscalingContextParams params, uint32_t existingContext )
{
	if( m_upscalingTechnique == nullptr )
	{
		return nullptr;
	}

	return m_upscalingTechnique->CreateContext( params, existingContext );
}


void Tr2PrimaryRenderContextAL::DeleteUpscalingContext( uint32_t contextID )
{
	if( m_upscalingTechnique == nullptr )
	{
		return;
	}

	return m_upscalingTechnique->DeleteContext( contextID );
}


void Tr2PrimaryRenderContextAL::GetUpscalingSetup( Tr2UpscalingAL::Technique& technique, Tr2UpscalingAL::Setting& setting, bool& framegeneration, bool& temporal ) const
{
	if( m_upscalingTechnique )
	{
		m_upscalingTechnique->GetState( technique, setting, framegeneration );
		temporal = m_upscalingTechnique->IsTemporal();
		return;
	}
	technique = Tr2UpscalingAL::Technique::NONE;
	setting = Tr2UpscalingAL::Setting::NATIVE;
	framegeneration = false;
	temporal = false;
}

Tr2UpscalingAL::UpscalingInfo Tr2PrimaryRenderContextAL::GetUpscalingInfo( uint32_t upscalingContextID ) const
{
	auto context = GetUpscalingContext( upscalingContextID );
	Tr2UpscalingAL::UpscalingInfo info = Tr2UpscalingAL::UpscalingInfo();

	if( context != nullptr )
	{
		info.temporal = m_upscalingTechnique->IsTemporal();
		info.upscalingAmount = context->GetUpscalingAmount();
		info.mipLevelBias = context->GetMipLevelBias( info.temporal );
		info.hasSharpening = context->HasSharpening();
		context->GetJitter( info.jitterX, info.jitterY );
		context->GetRenderDimensions( info.renderWidth, info.renderHeight );
		context->GetDisplayDimensions( info.displayWidth, info.displayHeight );
		m_upscalingTechnique->GetState( info.technique, info.setting, info.frameGeneration );
	}
	return info;
}

void Tr2PrimaryRenderContextAL::MarkFrameEvent( Tr2RenderContextEnum::FrameEvent frameEvent )
{
	if( m_upscalingTechnique )
	{
		m_upscalingTechnique->MarkFrameEvent( frameEvent );
	}
}

std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>> Tr2PrimaryRenderContextAL::GetSupportedUpscalingTechniques( uint32_t adapter )
{

	Tr2UpscalingAL::Technique activeTechnique = Tr2UpscalingAL::Technique::NONE;
	if( m_upscalingTechnique )
	{
		Tr2UpscalingAL::Setting setting;
		bool framegeneration;
		m_upscalingTechnique->GetState( activeTechnique, setting, framegeneration );
	}

	std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>> supportedTechniques;
	for( auto& technique : TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES )
	{
		if( technique == activeTechnique && m_upscalingTechnique )
		{
			uint32_t allSettings = 0;

			for( auto& setting : m_upscalingTechnique->GetAvailableSettings() )
			{
				allSettings |= setting;
			}

			supportedTechniques.push_back( { technique, allSettings, m_upscalingTechnique->SupportsFrameGeneration() } );
			continue;
		}

		auto tech = TrinityALImpl::CreateUpscalingTechnique( m_renderContext, technique, Tr2UpscalingAL::Setting::NATIVE, false, adapter );
		if( tech )
		{
			uint32_t allSettings = 0;

			for( auto& setting : tech->GetAvailableSettings() )
			{
				allSettings |= setting;
			}

			supportedTechniques.push_back( { technique, allSettings, tech->SupportsFrameGeneration() } );
		}
		if( tech )
		{
			delete tech;
			tech = nullptr;
		}
	}
	return supportedTechniques;
}

bool Tr2PrimaryRenderContextAL::SupportsBindlessTextures() const
{
	return false;
}

uint64_t Tr2PrimaryRenderContextAL::GetRecordingFrameNumber() const
{
	return m_recodingFrame;
}

uint64_t Tr2PrimaryRenderContextAL::GetRenderedFrameNumber() const
{
	return m_renderedFrame;
}


#endif //DX11?
