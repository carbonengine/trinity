// Copyright © 2013 CCP ehf.

#pragma once
#ifndef Tr2RenderContext_H
#define Tr2RenderContext_H

// The engine uses the AL render context classes directly. These are macros rather than
// type aliases because external headers (e.g. Blue's ITr2DebugRenderer2.h) forward
// declare "class Tr2RenderContext;", which would conflict with an alias.
#define Tr2RenderContext Tr2RenderContextAL
#define Tr2PrimaryRenderContext Tr2PrimaryRenderContextAL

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


// Helper function to access the main thread primary rendering context from anywhere in the code.
// If you're tempted to use this, then...
// - make sure you don't have access to a renderContext from higher up the callstack, and if you
//   do, pass it down until you can use that one;
// - use the USE_MAIN_THREAD_RENDER_CONTEXT() macro instead, so it clearly indicates a problem spot and
//   the fact that your code will not be multi-threaded-rendering-ready;
Tr2PrimaryRenderContext& Tr2RenderContext_GetMainThreadRenderContext();

// Destroys the main thread render context together with its engine-side state
void Tr2RenderContext_DestroyMainThreadRenderContext();

// This macro defines a renderContext variable that points to GetMainThreadRenderContext; see that
// function for details.
// The name 'renderContext' is intentionally looking like a local, not the global that it really points at,
// to make it easy to upgrade the code later on to take a Tr2RenderContext& renderContext by parameter.
#define USE_MAIN_THREAD_RENDER_CONTEXT() Tr2PrimaryRenderContext& renderContext = Tr2RenderContext_GetMainThreadRenderContext();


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
