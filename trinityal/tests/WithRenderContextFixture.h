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
		device = new Tr2DeviceAL();
		renderContext = &device->GetRenderContext();
	}

	void TearDown()
	{
		renderContext = nullptr;
		delete device;
	}

	static bool MachineHasGfxAdapter()
	{
		unsigned count = 0;
		Tr2VideoAdapterInfo::GetAdapterCount( count );
		return count > 0;
	}

	Tr2DeviceAL* device;
	/** The render context of the device */
	Tr2RenderContextAL* renderContext;
};

#endif