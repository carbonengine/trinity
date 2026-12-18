// Copyright © 2023 CCP ehf.

#pragma once

#if ( TRINITY_PLATFORM == TRINITY_METAL )

#include "Tr2RenderContextMetal.h"


class Tr2PrimaryRenderContextAL
{
private:
	// Declared first: constructed before and destroyed after everything else
	Tr2RenderContextAL m_renderContext;

public:
	Tr2PrimaryRenderContextAL();
	~Tr2PrimaryRenderContextAL();

	/** The render context that records the primary context's commands */
	Tr2RenderContextAL& GetRenderContext()
	{
		return m_renderContext;
	}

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
	friend class Tr2RenderContextAL;
	/** Creates the Metal context; called when this becomes the primary render context */
	void SetAsPrimary();

	TrinityALImpl::MetalContext* m_metalContext;
	Tr2CapsAL m_caps;
	Tr2UpscalingTechniqueAL* m_upscalingTechnique;

	Tr2PrimaryRenderContextAL( const Tr2PrimaryRenderContextAL& ) /* = delete */;
	Tr2PrimaryRenderContextAL& operator=( const Tr2PrimaryRenderContextAL& ) /* = delete */;
};

#endif
