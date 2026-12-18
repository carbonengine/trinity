// Copyright © 2023 CCP ehf.

#include "StdAfx.h"

#if ( TRINITY_PLATFORM == TRINITY_STUB )

#include "Tr2PrimaryRenderContextStub.h"


Tr2PrimaryRenderContextAL::Tr2PrimaryRenderContextAL() :
	m_frameNumber( 0 )
{
	Tr2RenderContextAL::SetPrimaryRenderContext( this );
}

Tr2PrimaryRenderContextAL::~Tr2PrimaryRenderContextAL()
{
}

void Tr2PrimaryRenderContextAL::Destroy()
{
	m_renderContext.Destroy();
}

bool Tr2PrimaryRenderContextAL::IsValid()
{
	return m_renderContext.IsValid();
}

ALResult Tr2PrimaryRenderContextAL::CreateDevice( uint32_t, const Tr2DeviceDescAL& )
{
	m_renderContext.m_isValid = true;
	return S_OK;
}

ALResult Tr2PrimaryRenderContextAL::EndFrame()
{
	++m_frameNumber;
	return S_OK;
}

const Tr2CapsAL& Tr2PrimaryRenderContextAL::GetCaps() const
{
	return m_caps;
}

bool Tr2PrimaryRenderContextAL::SupportsBindlessTextures() const
{
	return false;
}

uint64_t Tr2PrimaryRenderContextAL::GetRecordingFrameNumber() const
{
	return m_frameNumber + 1;
}

uint64_t Tr2PrimaryRenderContextAL::GetRenderedFrameNumber() const
{
	return m_frameNumber;
}

Tr2UpscalingAL::Result Tr2PrimaryRenderContextAL::EnableUpscaling( Tr2UpscalingAL::Technique, Tr2UpscalingAL::Setting, bool, uint32_t )
{
	return Tr2UpscalingAL::Result::OK;
}

Tr2UpscalingContextAL* Tr2PrimaryRenderContextAL::GetUpscalingContext( uint32_t )
{
	return nullptr;
}

Tr2UpscalingContextAL* Tr2PrimaryRenderContextAL::CreateUpscalingContext( Tr2UpscalingAL::UpscalingContextParams, uint32_t )
{
	return nullptr;
}

void Tr2PrimaryRenderContextAL::DeleteUpscalingContext( uint32_t )
{
}

Tr2UpscalingAL::UpscalingInfo Tr2PrimaryRenderContextAL::GetUpscalingInfo( uint32_t )
{
	return Tr2UpscalingAL::UpscalingInfo();
}

std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>> Tr2PrimaryRenderContextAL::GetSupportedUpscalingTechniques( uint32_t )
{
	return std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>>();
}

void Tr2PrimaryRenderContextAL::GetUpscalingSetup( Tr2UpscalingAL::Technique& technique, Tr2UpscalingAL::Setting& setting, bool& framegeneration, bool& temporal )
{
	technique = Tr2UpscalingAL::Technique::NONE;
	setting = Tr2UpscalingAL::Setting::NATIVE;
	framegeneration = false;
	temporal = false;
}

void Tr2PrimaryRenderContextAL::MarkFrameEvent( Tr2RenderContextEnum::FrameEvent )
{
}

#endif
