// Copyright © 2023 CCP ehf.

#pragma once
#ifndef WithValidRenderContextFixture_H
#define WithValidRenderContextFixture_H

#include "WithWindowFixture.h"

#define ENSURE_GPU_OR_SKIP                                                 \
	if( !MachineHasGfxAdapter() )                                          \
	{                                                                      \
		GTEST_SKIP() << "Test Skipped as no adapters present on machine."; \
	}

struct WithValidRenderContext : public WithWindow
{
public:
	WithValidRenderContext();

	static void SetUpTestCase();
	static void TearDownTestCase();

	static bool MachineHasGfxAdapter();
	static void MakeScreenShot( const char* outFilePath );
	void MakeTestScreenShot();

	/** Binds the swap chain back buffer as render target 0 with a full viewport */
	static ALResult BindBackBuffer();
	/** Presents the swap chain, ends the frame and binds the back buffer again */
	static ALResult PresentFrame();
	static Tr2TextureAL GetBackBuffer();

	static Tr2SwapChainDescAL swapChainDesc;
	static Tr2SwapChainAL swapChain;
	static Tr2PrimaryRenderContextAL* primaryContext;
	/** The render context of primaryContext */
	static Tr2RenderContextAL* renderContext;

private:
	bool m_madeScreenshot;
};

#endif