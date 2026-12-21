// Copyright © 2023 CCP ehf.

#include "StdAfx.h"

#if ( TRINITY_PLATFORM == TRINITY_STUB )

#include "Tr2DeviceStub.h"


Tr2DeviceAL::Tr2DeviceAL() :
	m_frameNumber( 0 )
{
	m_renderContext.m_owner = this;
}

Tr2DeviceAL::~Tr2DeviceAL()
{
}

void Tr2DeviceAL::Destroy()
{
	m_renderContext.Destroy();
}

bool Tr2DeviceAL::IsValid()
{
	return m_renderContext.IsValid();
}

ALResult Tr2DeviceAL::CreateDevice( uint32_t, const Tr2DeviceDescAL& )
{
	m_renderContext.m_isValid = true;
	return S_OK;
}

ALResult Tr2DeviceAL::EndFrame()
{
	++m_frameNumber;
	return S_OK;
}

const Tr2CapsAL& Tr2DeviceAL::GetCaps() const
{
	return m_caps;
}

bool Tr2DeviceAL::SupportsBindlessTextures() const
{
	return false;
}

uint64_t Tr2DeviceAL::GetRecordingFrameNumber() const
{
	return m_frameNumber + 1;
}

uint64_t Tr2DeviceAL::GetRenderedFrameNumber() const
{
	return m_frameNumber;
}

Tr2UpscalingAL::Result Tr2DeviceAL::EnableUpscaling( Tr2UpscalingAL::Technique, Tr2UpscalingAL::Setting, bool, uint32_t )
{
	return Tr2UpscalingAL::Result::OK;
}

Tr2UpscalingContextAL* Tr2DeviceAL::GetUpscalingContext( uint32_t )
{
	return nullptr;
}

Tr2UpscalingContextAL* Tr2DeviceAL::CreateUpscalingContext( Tr2UpscalingAL::UpscalingContextParams, uint32_t )
{
	return nullptr;
}

void Tr2DeviceAL::DeleteUpscalingContext( uint32_t )
{
}

Tr2UpscalingAL::UpscalingInfo Tr2DeviceAL::GetUpscalingInfo( uint32_t )
{
	return Tr2UpscalingAL::UpscalingInfo();
}

std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>> Tr2DeviceAL::GetSupportedUpscalingTechniques( uint32_t )
{
	return std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>>();
}

void Tr2DeviceAL::GetUpscalingSetup( Tr2UpscalingAL::Technique& technique, Tr2UpscalingAL::Setting& setting, bool& framegeneration, bool& temporal )
{
	technique = Tr2UpscalingAL::Technique::NONE;
	setting = Tr2UpscalingAL::Setting::NATIVE;
	framegeneration = false;
	temporal = false;
}

void Tr2DeviceAL::MarkFrameEvent( Tr2RenderContextEnum::FrameEvent )
{
}

#endif
