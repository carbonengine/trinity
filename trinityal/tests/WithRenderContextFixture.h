// Copyright © 2023 CCP ehf.

#pragma once
#ifndef WithRenderContextFixture_H
#define WithRenderContextFixture_H

#include "WithWindowFixture.h"

struct WithRenderContext : public WithWindow
{
public:
	void SetUp()
	{
		primaryContext = new Tr2DeviceAL();
		renderContext = &primaryContext->GetRenderContext();
	}

	void TearDown()
	{
		renderContext = nullptr;
		delete primaryContext;
	}

	static bool MachineHasGfxAdapter()
	{
		unsigned count = 0;
		Tr2VideoAdapterInfo::GetAdapterCount( count );
		return count > 0;
	}

	Tr2DeviceAL* primaryContext;
	/** The render context of primaryContext */
	Tr2RenderContextAL* renderContext;
};

#endif