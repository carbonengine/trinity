// Copyright © 2023 CCP ehf.

#include "StdAfx.h"

#if ( TRINITY_PLATFORM == TRINITY_METAL )

#include "Tr2PrimaryRenderContextMetal.h"
#include "ALLog.h"
#include "Tr2AdapterStructures.h"
#include "upscaling/Tr2UpscalingALMetal.h"

#include "MetalContext.h"
#include "MetalUtils.h"


Tr2PrimaryRenderContextAL::Tr2PrimaryRenderContextAL() :
	m_metalContext( nullptr ),
	m_caps(),
	m_upscalingTechnique( nullptr )
{
}

Tr2PrimaryRenderContextAL::~Tr2PrimaryRenderContextAL()
{
	if( m_upscalingTechnique )
	{
		m_upscalingTechnique->ReleaseResources();
		delete m_upscalingTechnique;
		m_upscalingTechnique = nullptr;
	}

	// The render context's resources might still use the Metal context
	m_renderContext.ReleaseState();

	delete m_metalContext;
	m_metalContext = nullptr;
}

void Tr2PrimaryRenderContextAL::SetAsPrimary()
{
	m_metalContext = new TrinityALImpl::MetalContext;
	m_renderContext.AttachToMetalContext( m_metalContext );
}

void Tr2PrimaryRenderContextAL::Destroy()
{
	m_renderContext.Destroy();
}

bool Tr2PrimaryRenderContextAL::IsValid()
{
	return m_renderContext.IsValid();
}

ALResult Tr2PrimaryRenderContextAL::CreateDevice( uint32_t, const Tr2DeviceDescAL& desc )
{
	m_renderContext.m_isValid = true;
	m_renderContext.m_workQueue = m_metalContext->GetPrimaryWorkQueue();
	METAL_LOG( @"Creating device" );

	const uint32_t defaultFramesInFlight = 2;
	m_renderContext.m_workQueue->SetMaxFramesInFlight( desc.maxFramesInFlight ? std::min( std::max( desc.maxFramesInFlight, 1u ), 3u ) : defaultFramesInFlight );

	if( @available( macOS 11.0, * ) )
	{
		auto device = m_metalContext->GetDevice();
		bool isAppleSilicon = [device supportsFamily:MTLGPUFamilyMac2] && [device supportsFamily:MTLGPUFamilyApple7];
		bool raytracingAvailable = device.supportsRaytracing && isAppleSilicon;
		m_caps.m_supportsRaytracing = raytracingAvailable;
		if( m_caps.m_supportsRaytracing )
		{
			CCP_LOGNOTICE( "Device supports raytracing" );
		}
		else
		{
			CCP_LOGNOTICE( "Device does not support raytracing" );
		}
	}
	return S_OK;
}

ALResult Tr2PrimaryRenderContextAL::EndFrame()
{
	m_metalContext->EndFrame();

	m_renderContext.ResetRenderTargets();

	return S_OK;
}

const Tr2CapsAL& Tr2PrimaryRenderContextAL::GetCaps() const
{
	return m_caps;
}

bool Tr2PrimaryRenderContextAL::SupportsBindlessTextures() const
{
	if( @available( macOS 13.0, * ) )
	{
		if( !m_metalContext || !m_metalContext->GetDevice() )
		{
			return false;
		}
		return m_metalContext->GetDevice().argumentBuffersSupport == MTLArgumentBuffersTier2;
	}
	return false;
}

uint64_t Tr2PrimaryRenderContextAL::GetRecordingFrameNumber() const
{
	return m_metalContext->GetRecordingFrameNumber();
}

uint64_t Tr2PrimaryRenderContextAL::GetRenderedFrameNumber() const
{
	return m_metalContext->GetRenderedFrameNumber();
}

Tr2UpscalingAL::Result Tr2PrimaryRenderContextAL::EnableUpscaling( Tr2UpscalingAL::Technique tech,
															Tr2UpscalingAL::Setting setting,
															bool frameGeneration,
															uint32_t adapter )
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
	auto supportedTechnique = std::find( TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES.begin(),
										 TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES.end(),
										 tech );
	if( supportedTechnique == TrinityALImpl::AVAILABLE_UPSCALING_TECHNIQUES.end() )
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

Tr2UpscalingContextAL* Tr2PrimaryRenderContextAL::GetUpscalingContext( uint32_t upscalingContextID ) const
{
	if( m_upscalingTechnique == nullptr )
	{
		return nullptr;
	}

	return m_upscalingTechnique->GetContext( upscalingContextID );
}

Tr2UpscalingContextAL* Tr2PrimaryRenderContextAL::CreateUpscalingContext( Tr2UpscalingAL::UpscalingContextParams params,
																   uint32_t existingContext )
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

std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>>
	Tr2PrimaryRenderContextAL::GetSupportedUpscalingTechniques( uint32_t adapter )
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

			supportedTechniques.push_back(
				{ technique, allSettings, m_upscalingTechnique->SupportsFrameGeneration() } );
			continue;
		}

		auto tech = TrinityALImpl::CreateUpscalingTechnique(
			m_renderContext, technique, Tr2UpscalingAL::Setting::NATIVE, false, adapter );
		if( tech )
		{
			uint32_t allSettings = 0;

			for( auto& setting : tech->GetAvailableSettings() )
			{
				allSettings |= setting;
			}

			supportedTechniques.push_back( { technique, allSettings, tech->SupportsFrameGeneration() } );
			tech = nullptr;
		}

		if( tech )
		{
			tech = nullptr;
		}
	}
	return supportedTechniques;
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

void Tr2PrimaryRenderContextAL::GetUpscalingSetup( Tr2UpscalingAL::Technique& technique,
											Tr2UpscalingAL::Setting& setting,
											bool& framegeneration,
											bool& temporal ) const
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

void Tr2PrimaryRenderContextAL::MarkFrameEvent( Tr2RenderContextEnum::FrameEvent frameEvent )
{
	if( m_upscalingTechnique == nullptr )
	{
		return;
	}

	return m_upscalingTechnique->MarkFrameEvent( frameEvent );
}

#endif
