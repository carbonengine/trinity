// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterPool.h"
#include "Tr2Painter.h"

BLUE_DEFINE( Tr2PainterPool );

#if BLUE_WITH_PYTHON
namespace
{
PyObject* PyDebugGetData( PyObject* self, PyObject* args )
{
	if( !PyArg_ParseTuple( args, "" ) )
	{
		return nullptr;
	}
	auto pool = BluePythonCast<Tr2PainterPool*>( self );
	if( !pool )
	{
		return nullptr;
	}
	std::vector<uint32_t> words;
	if( !pool->DebugReadBuffer( words ) )
	{
		PyErr_SetString( PyExc_RuntimeError, "the paint buffer doesn't exist yet, or couldn't be read" );
		return nullptr;
	}
	return PyVerCompat::ToPyBytes( reinterpret_cast<const char*>( words.data() ), words.size() * sizeof( uint32_t ) );
}
}
#endif

const Be::ClassInfo* Tr2PainterPool::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2PainterPool, "The process-wide store behind every Tr2Painter: one structured buffer (the PainterData shader variable) holding painter tables, pages, brick slots, the alive curves of the brushes whose paint glows and coarse stain blocks, and the per-frame alive upkeep and upload" )
		MAP_PROPERTY_READONLY( "time", GetTime, "Time of the last Update; -inf before the first one" )
		MAP_PROPERTY_READONLY( "buffer", GetBuffer, "The paint buffer (StructuredBuffer<uint>), registered as the PainterData shader variable" )

		MAP_METHOD_AND_WRAP(
			"Update",
			Update,
			"Retires alive bricks that died by the given time, sets the painters' clocks to it, and uploads changed bricks, pages and tables. Space scenes call this every frame with sim time; call it yourself only without a scene (tests, tools).\n"
			":param now: current time in seconds; new paint is stamped with it" )
		MAP_METHOD_AND_WRAP_OPTIONAL_ARGS(
			"SetCapacities",
			SetCapacities,
			1,
			"Sets the capacities in bricks, pages, table words and coarse blocks. Raises RuntimeError while any painter holds paint, and ValueError when the buffer would need more than 2^27 words (which includes a fixed 256 x 513 words of brush curves).\n"
			":param stainBricks: stain brick slots (default 8192)\n"
			":param aliveBricks: alive brick slots (default 1024)\n"
			":param pages: page pool capacity (default 1024)\n"
			":param tableWords: words for every painter's header (8 words) and top-level table (one word per 56^3 texels of its bounds) (default 1048576)\n"
			":param coarseBlocks: coarse stain blocks of 729 words, one per page of a painter with coarseStain on (at most 4095; default 0, so no painter keeps coarse stain)" )
		MAP_METHOD_AND_WRAP(
			"GetStats",
			GetStats,
			"Returns a dict of used and capacity counts per pool (brushesUsed counts brush table entries held by brushes whose paint can still glow; coarseBlocksUsed the coarse stain blocks painters hold), the buffer size in bytes (0 while it doesn't exist), dropped and evicted brick counts, deferredSegments (queued now by painters whose owners don't show their paint) and deferredSegmentsTotal (ever queued), and CPU timings in microseconds.\n"
			"The *LastFrame entries cover the last frame: paint calls since the Update before it (paint, segments), and that Update's own work (update, resolve, upload, bricks and bytes). "
			"Resolve is the alive upkeep: checking live bricks for death (bricksResolved counts them) and refreshing the curves of brushes whose paint glows; alive bricks are uploaded only when paint changes them. Upload is queueing every upload plus the one batched buffer update a frame that sends them. peak* are the largest frames since ResetPeaks. "
			"*Total and framesTotal (pool updates, i.e. frames) only grow, so two calls a stretch of frames apart average over it without looking at every frame.\n"
			"The same timings and counts are blue statistics under Trinity/Painter/" )
		MAP_METHOD_AND_WRAP( "ResetPeaks", ResetPeaks, "Resets peakPaintMicroseconds and peakUpdateMicroseconds" )
#if BLUE_WITH_PYTHON
		MAP_METHOD(
			"DebugGetData",
			PyDebugGetData,
			"Returns the paint buffer's words as bytes (little-endian uint32), read back from the GPU after sending queued uploads: what shaders read. Stalls until the GPU catches up; for debugging only. Raises RuntimeError while the buffer doesn't exist.\n"
			":rtype: bytes" )
#endif
	EXPOSURE_END()
}

namespace
{
Tr2PainterPool* GetPainterPool()
{
	return &Tr2PainterPool::Get();
}

float GetPainterScreenFade( float pixelDiameter, float lowDetailThreshold, float mediumDetailThreshold )
{
	return Tr2Painter::GetScreenFade( pixelDiameter, lowDetailThreshold, mediumDetailThreshold );
}
}

MAP_FUNCTION_AND_WRAP( "GetPainterPool", GetPainterPool, "Returns the process-wide Tr2PainterPool\n:type: Tr2PainterPool" );

MAP_FUNCTION_AND_WRAP(
	"GetPainterScreenFade",
	GetPainterScreenFade,
	"Returns the fade space objects give their painter's paint by their size on screen (PerObjectPS.PainterFade, which shaders multiply the paint by): 0 up to the low detail threshold, rising to 1 over a quarter of the way to the medium one. Where it is 0 they pass painter index 0, so shaders read nothing, and report the paint as not shown.\n"
	":param pixelDiameter: the object's estimated diameter on screen, in pixels\n"
	":param lowDetailThreshold: the scene's low detail threshold, in pixels\n"
	":param mediumDetailThreshold: the scene's medium detail threshold, in pixels" );
