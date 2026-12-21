// Copyright © 2013 CCP ehf.

#pragma once
#ifndef Tr2RenderContext_H
#define Tr2RenderContext_H

// The engine uses the AL render context class directly. This is a macro rather than a
// type alias because external headers (e.g. Blue's ITr2DebugRenderer2.h) forward
// declare "class Tr2RenderContext;", which would conflict with an alias.
#define Tr2RenderContext Tr2RenderContextAL

#include "Shader/Tr2EffectStateManager.h"
#include "Shader/Tr2EffectDescription.h"

BLUE_DECLARE( Tr2VariableStore );
BLUE_DECLARE( Tr2RenderTarget );
struct Tr2RenderBatch;


// --------------------------------------------------------------------------------------
// Engine-side state of the main thread render context. There is only one render context,
// so the state is global; the render context parameters are there to keep the call sites
// in the shape they will have once the state is gone.
// --------------------------------------------------------------------------------------

Tr2EffectStateManager& GetEffectStateManager( Tr2RenderContext& renderContext );
Tr2ConstantBufferAL* GetPerObjectConstantBuffer( Tr2RenderContext& renderContext, int buffer );

void RenderBatches( Tr2RenderContext& renderContext, ITriRenderBatchAccumulator* batches, const BlueSharedString& techniqueName = DEFAULT_TECHNIQUE );
void RenderBatchesWithOverride( Tr2RenderContext& renderContext, ITriRenderBatchAccumulator* batches, Tr2Material* overrideEffect, const BlueSharedString& techniqueName = DEFAULT_TECHNIQUE );
void RenderBatchesForPicking( Tr2RenderContext& renderContext, ITriRenderBatchAccumulator* batches, const BlueSharedString& techniqueName );

// Render batches from an accumulator that was not set up for sorting by effect,
// so they are rendered in whatever order they were added to the accumulator.
// This is usually used for rendering transparent objects where the application
// sorted by object.
void RenderBatchesInOrder( Tr2RenderContext& renderContext, ITriRenderBatchAccumulator* batches, const BlueSharedString& techniqueName = DEFAULT_TECHNIQUE );

// Render batches from an accumulator that was set up for sorting by effect.
// This is normally used for opaque or additive batches. State settings can
// be minimized by taking advantage of sorting that has been done.
void RenderBatchesSortedByEffect( Tr2RenderContext& renderContext, ITriRenderBatchAccumulator* batches, const BlueSharedString& techniqueName = DEFAULT_TECHNIQUE );

bool TechniqueInBatch( const std::vector<Tr2RenderBatch>& batches, const BlueSharedString& techniqueName = DEFAULT_TECHNIQUE );


// --------------------------------------------------------------------------------------
// Description:
//   What scripts get from TriDevice.GetRenderContext(): the deprecated back buffer
//   queries that used to be exposed on the render context.
// --------------------------------------------------------------------------------------
BLUE_CLASS( Tr2PythonRenderContext ) :
	public IRoot
{
public:
	EXPOSE_TO_BLUE();

	/** Deprecated script shims: the back buffer of TriDevice.mainSwapChain, None/UNKNOWN when there is none */
	Tr2RenderTargetPtr GetDefaultBackBufferDeprecated();
	Tr2RenderContextEnum::PixelFormat GetBackBufferFormatDeprecated();
};
TYPEDEF_BLUECLASS( Tr2PythonRenderContext );


// Creates the global device object (without a GPU device; TriDevice creates that) together with its
// engine-side state. Called once, from InitializeTrinity(), on the main thread before any other
// thread can use the global. The object is never freed and never replaced.
void CreateGlobalTr2DeviceAL();

// Global accessor for the engine's device.
// The returned object has a stable address for the lifetime of the process, so any thread may call
// this and hold on to the reference. The GPU device inside it is destroyed and recreated in place
// (DestroyGlobalTr2DeviceAL(), then Tr2DeviceAL::CreateDevice()) when TriDevice recreates or loses
// the device; other threads must not use the device while that happens.
// If you're tempted to use this, then...
// - make sure you don't have access to a Tr2DeviceAL& (or a render context, via GetDevice()) from
//   higher up the callstack, and if you do, pass it down and use that one;
// - otherwise use the USE_DEVICE() macro instead, so it clearly marks a spot that still reaches for
//   the global. Going on to use device.GetRenderContext() there ties the code to the main thread's
//   immediate render context, so it is not multi-threaded-rendering-ready.
Tr2DeviceAL& GetGlobalTr2DeviceAL();

// Destroys the GPU device inside the global device object, and the engine-side GPU resources that
// belong to it. The object itself stays, so references to it remain valid; the device is recreated
// in place with Tr2DeviceAL::CreateDevice().
void DestroyGlobalTr2DeviceAL();

// Defines a local 'device' variable that refers to GetGlobalTr2DeviceAL(); see that function for details.
#define USE_DEVICE() Tr2DeviceAL& device = GetGlobalTr2DeviceAL()


extern const Be::VarChooser Tr2RenderContextEnum_ConstantType_Chooser[];
extern const Be::VarChooser Tr2RenderContextEnum_ClearFlags_Chooser[];
extern const Be::VarChooser Tr2RenderContextEnum_DepthStencilFormat_Chooser[];
extern const Be::VarChooser Tr2RenderContextEnum_TextureType_Chooser[];
extern const Be::VarChooser Tr2RenderContextEnum_PixelFormat_Chooser[];
extern const Be::VarChooser Tr2RenderContextEnum_ScanlineOrdering_Chooser[];
extern const Be::VarChooser Tr2RenderContextEnum_DisplayScaling_Chooser[];
extern const Be::VarChooser Tr2RenderContextEnum_SwapEffect_Chooser[];
extern const Be::VarChooser Tr2RenderContextEnum_PresentInterval_Chooser[];

extern bool g_renderContextIsBeingDestroyed;

#endif
