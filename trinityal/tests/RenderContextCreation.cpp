// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "WithRenderContextFixture.h"
#include "RenderWindow.h"

struct RenderContextCreation : public WithRenderContext
{
};

#define ENSURE_ADAPTER_OR_SKIP                                             \
	if( !MachineHasGfxAdapter() )                                          \
	{                                                                      \
		GTEST_SKIP() << "Test Skipped as no adapters present on machine."; \
	}

namespace
{

// Clears the back buffer of a swap chain, presents it and ends the frame
void RenderFrame( Tr2SwapChainAL& swapChain, uint32_t color, Tr2DeviceAL& device )
{
	auto& renderContext = device.GetRenderContext();
	ASSERT_HRESULT_SUCCEEDED( renderContext.BeginScene() );
	ASSERT_HRESULT_SUCCEEDED( renderContext.SetRenderTarget( swapChain.GetBackBuffer() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, color, 1.0f ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext.EndScene() );
	ASSERT_HRESULT_SUCCEEDED( swapChain.Present( renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( device.EndFrame() );
}

}

TEST_F( RenderContextCreation, RenderContextStartsAsInvalid )
{
	EXPECT_FALSE( device->IsValid() );
}

TEST_F( RenderContextCreation, CanCreateRenderContext )
{
	ENSURE_ADAPTER_OR_SKIP
	ASSERT_HRESULT_SUCCEEDED( device->CreateDevice( 0, Tr2DeviceDescAL() ) );
}

TEST_F( RenderContextCreation, RenderContextIsValidAfterCreation )
{
	ENSURE_ADAPTER_OR_SKIP
	ASSERT_HRESULT_SUCCEEDED( device->CreateDevice( 0, Tr2DeviceDescAL() ) );
	EXPECT_TRUE( device->IsValid() );
}

TEST_F( RenderContextCreation, RenderContextIsInvalidAfterDestroy )
{
	ENSURE_ADAPTER_OR_SKIP
	ASSERT_HRESULT_SUCCEEDED( device->CreateDevice( 0, Tr2DeviceDescAL() ) );
	device->Destroy();
	EXPECT_FALSE( device->IsValid() );
}

TEST_F( RenderContextCreation, RenderContextCanRecreateTheDevice )
{
	ENSURE_ADAPTER_OR_SKIP
	ASSERT_HRESULT_SUCCEEDED( device->CreateDevice( 0, Tr2DeviceDescAL() ) );
	ASSERT_HRESULT_SUCCEEDED( device->CreateDevice( 0, Tr2DeviceDescAL() ) );
	EXPECT_TRUE( device->IsValid() );
}

TEST_F( RenderContextCreation, CanRecreateTheDeviceWithFramesInFlight )
{
	ENSURE_ADAPTER_OR_SKIP

	uint8_t vsCode[] = {
#include INCLUDE_SHADER_CODE( PositionOnly.vs )
	};
	uint8_t psCode[] = {
#include INCLUDE_SHADER_CODE( ConstantColor.ps )
	};
	const float vertices[] = { -1.f, -1.f, 0.5f, -1.f, 3.f, 0.5f, 3.f, -1.f, 0.5f };
	const uint32_t vbStride = 3 * sizeof( float );

	for( uint32_t framesInFlight : { 2u, 3u, 1u, 3u, 2u } )
	{
		Tr2DeviceDescAL deviceDesc;
		deviceDesc.maxFramesInFlight = framesInFlight;
		ASSERT_HRESULT_SUCCEEDED( device->CreateDevice( 0, deviceDesc ) );
		{
			auto input = Tr2ShaderSignatureAL().Add( Tr2VertexDefinition::POSITION, 0, 0, Tr2ShaderPipelineInputAL::FLOAT, 3 );
			Tr2ShaderAL shaders[2];
			ASSERT_HRESULT_SUCCEEDED( shaders[0].Create( Tr2RenderContextEnum::VERTEX_SHADER, vsCode, input, "", *device ) );
			ASSERT_HRESULT_SUCCEEDED( shaders[1].Create( Tr2RenderContextEnum::PIXEL_SHADER, psCode, Tr2ShaderSignatureAL(), "", *device ) );
			Tr2ShaderProgramAL program;
			ASSERT_HRESULT_SUCCEEDED( program.Create( shaders, 2, *device ) );

			Tr2VertexDefinition definition;
			definition.Add( Tr2VertexDefinition::FLOAT32_3, Tr2VertexDefinition::POSITION );
			Tr2VertexLayoutAL vertexLayout;
			ASSERT_HRESULT_SUCCEEDED( vertexLayout.Create( definition, *device ) );
			Tr2BufferAL vb;
			ASSERT_HRESULT_SUCCEEDED( vb.Create( vbStride, 3, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, vertices, *device ) );
			Tr2TextureAL rt;
			ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( 64, 64, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2GpuUsage::RENDER_TARGET, *device ) );

			for( uint32_t i = 0; i < 5; ++i )
			{
				ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
				ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt ) );
				ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000, 1.0f ) );
				ASSERT_HRESULT_SUCCEEDED( renderContext->SetStreamSource( 0, vb, 0, vbStride ) );
				ASSERT_HRESULT_SUCCEEDED( renderContext->SetVertexLayout( vertexLayout ) );
				ASSERT_HRESULT_SUCCEEDED( renderContext->SetShaderProgram( program ) );
				ASSERT_HRESULT_SUCCEEDED( renderContext->SetTopology( Tr2RenderContextEnum::TOP_TRIANGLES ) );
				ASSERT_HRESULT_SUCCEEDED( renderContext->DrawPrimitive( 0, 1 ) );
				ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
				ASSERT_HRESULT_SUCCEEDED( device->EndFrame() );
			}
		}
		device->Destroy();
		EXPECT_FALSE( device->IsValid() );
	}
}

TEST_F( RenderContextCreation, HeadlessDeviceCanEndFrames )
{
	ENSURE_ADAPTER_OR_SKIP
	ASSERT_HRESULT_SUCCEEDED( device->CreateDevice( 0, Tr2DeviceDescAL() ) );
	for( int i = 0; i < 5; ++i )
	{
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		ASSERT_HRESULT_SUCCEEDED( device->EndFrame() );
	}
}

TEST_F( RenderContextCreation, HeadlessDeviceCanRenderToTextureAndReadBack )
{
	ENSURE_ADAPTER_OR_SKIP
#if TRINITY_PLATFORM == TRINITY_STUB
	GTEST_SKIP() << "Stub platform does not render";
#endif
	ASSERT_HRESULT_SUCCEEDED( device->CreateDevice( 0, Tr2DeviceDescAL() ) );

	Tr2TextureAL rt;
	ASSERT_HRESULT_SUCCEEDED( rt.Create( Tr2BitmapDimensions( 16, 8, 1, Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM ), Tr2GpuUsage::RENDER_TARGET, Tr2CpuUsage::READ, *device ) );

	ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( rt ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff204060, 1.0f ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( Tr2TextureAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
	ASSERT_HRESULT_SUCCEEDED( device->EndFrame() );

	const void* data = nullptr;
	uint32_t pitch = 0;
	ASSERT_HRESULT_SUCCEEDED( rt.MapForReading( Tr2TextureSubresource( 0 ), data, pitch, *renderContext ) );
	auto pixel = static_cast<const uint8_t*>( data );
	EXPECT_EQ( 0x60, pixel[0] );
	EXPECT_EQ( 0x40, pixel[1] );
	EXPECT_EQ( 0x20, pixel[2] );
	EXPECT_EQ( 0xff, pixel[3] );
	rt.UnmapForReading( *renderContext );
}

TEST_F( RenderContextCreation, ClearWithNothingBoundFails )
{
	ENSURE_ADAPTER_OR_SKIP
	ASSERT_HRESULT_SUCCEEDED( device->CreateDevice( 0, Tr2DeviceDescAL() ) );
	ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( Tr2TextureAL() ) );
	EXPECT_EQ( E_INVALIDCALL, HRESULT( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0, 1.0f ) ) );
}

TEST_F( RenderContextCreation, SwapChainBackBufferHasRequestedDimensions )
{
	ENSURE_ADAPTER_OR_SKIP
	ASSERT_HRESULT_SUCCEEDED( device->CreateDevice( 0, Tr2DeviceDescAL() ) );

	Tr2SwapChainDescAL desc;
	desc.width = 320;
	desc.height = 200;
	Tr2SwapChainAL swapChain;
	ASSERT_HRESULT_SUCCEEDED( swapChain.Create( WithWindow::GetWindowHandle(), desc, *device ) );
	EXPECT_TRUE( swapChain.GetBackBuffer().IsValid() );
	EXPECT_EQ( 320u, swapChain.GetBackBuffer().GetWidth() );
	EXPECT_EQ( 200u, swapChain.GetBackBuffer().GetHeight() );
}

TEST_F( RenderContextCreation, SwapChainBackBufferHasNewDimensionsAfterResize )
{
	ENSURE_ADAPTER_OR_SKIP
	ASSERT_HRESULT_SUCCEEDED( device->CreateDevice( 0, Tr2DeviceDescAL() ) );

	Tr2SwapChainDescAL desc;
	desc.width = 320;
	desc.height = 200;
	Tr2SwapChainAL swapChain;
	ASSERT_HRESULT_SUCCEEDED( swapChain.Create( WithWindow::GetWindowHandle(), desc, *device ) );
	RenderFrame( swapChain, 0xff00ff00, *device );

	ASSERT_HRESULT_SUCCEEDED( swapChain.Resize( 370, 250 ) );
	EXPECT_TRUE( swapChain.GetBackBuffer().IsValid() );
	EXPECT_EQ( 370u, swapChain.GetWidth() );
	EXPECT_EQ( 250u, swapChain.GetHeight() );
	EXPECT_EQ( 370u, swapChain.GetBackBuffer().GetWidth() );
	EXPECT_EQ( 250u, swapChain.GetBackBuffer().GetHeight() );
	RenderFrame( swapChain, 0xff0000ff, *device );
}

TEST_F( RenderContextCreation, TwoSwapChainsWithDifferentBufferCountsCanPresent )
{
	ENSURE_ADAPTER_OR_SKIP
	ASSERT_HRESULT_SUCCEEDED( device->CreateDevice( 0, Tr2DeviceDescAL() ) );
	if( !device->GetCaps().SupportsStandaloneSwapChain() )
	{
		GTEST_SKIP() << "Platform does not support standalone swap chains";
	}

	RenderWindow window1;
	RenderWindow window2;

	Tr2SwapChainDescAL desc1;
	desc1.bufferCount = 2;
	Tr2SwapChainAL swapChain1;
	ASSERT_HRESULT_SUCCEEDED( swapChain1.Create( window1, desc1, *device ) );

	Tr2SwapChainDescAL desc2;
	desc2.bufferCount = 3;
	Tr2SwapChainAL swapChain2;
	ASSERT_HRESULT_SUCCEEDED( swapChain2.Create( window2, desc2, *device ) );

	for( uint32_t i = 0; i < 7; ++i )
	{
		ASSERT_HRESULT_SUCCEEDED( renderContext->BeginScene() );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( swapChain1.GetBackBuffer() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( i * 30 ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->SetRenderTarget( swapChain2.GetBackBuffer() ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->Clear( Tr2RenderContextEnum::CLEARFLAGS_TARGET, 0xff000000 | ( ( i * 30 ) << 8 ), 1.0f ) );
		ASSERT_HRESULT_SUCCEEDED( renderContext->EndScene() );
		ASSERT_HRESULT_SUCCEEDED( swapChain1.Present( *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( swapChain2.Present( *renderContext ) );
		ASSERT_HRESULT_SUCCEEDED( device->EndFrame() );
	}
}

struct FramesInFlightAndBufferCount : public WithRenderContext, public ::testing::WithParamInterface<std::tuple<uint32_t, uint32_t>>
{
};

TEST_P( FramesInFlightAndBufferCount, CanPresentFrames )
{
	ENSURE_ADAPTER_OR_SKIP
	Tr2DeviceDescAL deviceDesc;
	deviceDesc.maxFramesInFlight = std::get<0>( GetParam() );
	ASSERT_HRESULT_SUCCEEDED( device->CreateDevice( 0, deviceDesc ) );

	Tr2SwapChainDescAL desc;
	desc.bufferCount = std::get<1>( GetParam() );
	Tr2SwapChainAL swapChain;
	ASSERT_HRESULT_SUCCEEDED( swapChain.Create( WithWindow::GetWindowHandle(), desc, *device ) );

	for( uint32_t i = 0; i < 8; ++i )
	{
		RenderFrame( swapChain, 0xff000000 | ( i * 30 ) << 16, *device );
	}
}

INSTANTIATE_TEST_SUITE_P( RenderContextCreation, FramesInFlightAndBufferCount, ::testing::Combine( ::testing::Values( 1u, 2u, 3u ), ::testing::Values( 2u, 3u ) ) );

#if TRINITY_PLATFORM == TRINITY_DIRECTX11

TEST_F( RenderContextCreation, CanCreateBC7TexturesWithSoftwareContext )
{
	Tr2DeviceDescAL deviceDesc;
	deviceDesc.software = true;
	ASSERT_HRESULT_SUCCEEDED( device->CreateDevice( 0, deviceDesc ) );

	Tr2TextureAL tex;
	ASSERT_HRESULT_SUCCEEDED( tex.Create( Tr2BitmapDimensions( 64, 64, 1, Tr2RenderContextEnum::PIXEL_FORMAT_BC7_UNORM ), Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE, nullptr, *device ) );
}

#endif
