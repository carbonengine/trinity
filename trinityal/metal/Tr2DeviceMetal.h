// Copyright © 2023 CCP ehf.

#pragma once

#if ( TRINITY_PLATFORM == TRINITY_METAL )

#include "Tr2RenderContextMetal.h"


class Tr2DeviceAL
{
private:
	// Declared first: constructed before and destroyed after everything else
	Tr2RenderContextAL m_renderContext;

public:
	Tr2DeviceAL();
	~Tr2DeviceAL();

	/** The render context that records the device's commands */
	Tr2RenderContextAL& GetRenderContext()
	{
		return m_renderContext;
	}

	/** Destroys the device. Other GPU resources have to be destroyed before that: they refer to the Metal context, which gets replaced. */
	void Destroy();
	bool IsValid();

	/** Creates the device only; swap chains are created with Tr2SwapChainAL */
	ALResult CreateDevice( uint32_t adapter, const Tr2DeviceDescAL& desc );
	/** Executes the presents recorded by swap chains and advances to the next frame */
	ALResult EndFrame();

	const Tr2CapsAL& GetCaps() const;

	bool SupportsBindlessTextures() const;

	uint64_t GetRecordingFrameNumber() const;
	uint64_t GetRenderedFrameNumber() const;

	TrinityALImpl::MetalContext* GetMetalContext()
	{
		return m_metalContext;
	}

	Tr2UpscalingAL::Result EnableUpscaling( Tr2UpscalingAL::Technique tech,
											Tr2UpscalingAL::Setting setting,
											bool frameGeneration,
											uint32_t adapter );
	Tr2UpscalingContextAL* GetUpscalingContext( uint32_t upscalingContextID ) const;
	Tr2UpscalingContextAL* CreateUpscalingContext( Tr2UpscalingAL::UpscalingContextParams params,
												   uint32_t existingContext = Tr2UpscalingAL::INVALID_CONTEXT_ID );
	void DeleteUpscalingContext( uint32_t contextID );
	Tr2UpscalingAL::UpscalingInfo GetUpscalingInfo( uint32_t upscalingContextID ) const;
	void GetUpscalingSetup( Tr2UpscalingAL::Technique& technique,
							Tr2UpscalingAL::Setting& setting,
							bool& framegeneration,
							bool& temporal ) const;
	std::vector<std::tuple<Tr2UpscalingAL::Technique, uint32_t, bool>>
		GetSupportedUpscalingTechniques( uint32_t adapter );

	void MarkFrameEvent( Tr2RenderContextEnum::FrameEvent frameEvent );

	TrinityALImpl::Tr2SamplerStateALFactory m_samplerStateFactory;

private:
	/** Releases everything that depends on the Metal context, then waits for the GPU and deletes the context */
	void ReleaseMetalContext();

	// Never null: upscaling techniques are created before the device and need the context
	TrinityALImpl::MetalContext* m_metalContext;
	Tr2CapsAL m_caps;
	Tr2UpscalingTechniqueAL* m_upscalingTechnique;

	Tr2DeviceAL( const Tr2DeviceAL& ) /* = delete */;
	Tr2DeviceAL& operator=( const Tr2DeviceAL& ) /* = delete */;
};

#endif
