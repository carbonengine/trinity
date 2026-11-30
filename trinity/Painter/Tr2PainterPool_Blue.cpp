// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterPool.h"
#include "Painter/Tr2Brush.h"

BLUE_DEFINE( Tr2PainterPool );

const Be::ClassInfo* Tr2PainterPool::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2PainterPool, "The process-wide store behind every EveChildPainter: one structured buffer (the PainterData shader variable) holding the nodes of the painters' trees, stain brick slots, painter tables and the frame's impacts. The bricks are a cache of the painters' strokes, written by a compute pass" )
		MAP_PROPERTY_READONLY( "maxStainTime", GetMaxStainTime, "The longest a stain lasts, in seconds (default 600); brushes' stainTime is capped at it. Set it with SetStainTimes" )
		MAP_PROPERTY_READONLY( "stainFadeTime", GetStainFadeTime, "How long a stain takes to fade out before it expires, in seconds (default 30). Set it with SetStainTimes" )
		MAP_PROPERTY_READONLY( "texelPixels", GetTexelPixels, "How many pixels a stain texel may span where a painter's owner is nearest the camera (default 1): each painter takes the coarsest level whose texel spans no more, so larger values take fewer bricks. Set it with SetTexelPixels" )
		MAP_METHOD_AND_WRAP(
			"Update",
			Update,
			"Forgets expired paint, paints shown painters' strokes into the bricks, uploads what changed and runs the Splat pass. Space scenes do this every frame with sim time; call it yourself only without a scene (tests, tools).\n"
			":param now: current time in seconds; new paint is stamped with it" )
		MAP_METHOD_AND_WRAP_OPTIONAL_ARGS(
			"PaintSegment",
			PaintSegment,
			1,
			"Paints one segment, in world space, on every EveChildPainter it reaches, stamped with the current time minus its age. Each painter keeps the segment's impact and its stain's stroke in its owner's object space, as of the owner's last update (world space for a painter without an owner); the strokes go into the bricks at the next update. Painters whose bounds aren't valid are skipped. Returns how many painters kept an impact or a stroke. Raises ValueError when the brush is None, its brushType or stainType is outside 0 to 255, or the points or age aren't finite.\n"
			":param p0: start of the segment, in world space\n"
			":param p1: end of the segment; equal to p0 for a single impact\n"
			":param brush: the Tr2Brush\n"
			":param age: seconds since the segment was painted (default 0); negative ages count as 0" )
		MAP_METHOD_AND_WRAP(
			"SetCapacities",
			SetCapacities,
			"Sets the capacities. Raises RuntimeError while any painter holds a table, and ValueError when the buffer would need more than 2^27 words.\n"
			":param stainBricks: stain brick slots, 136 words each: a palette of 15 stains, and per texel a 4-bit index into it and a 4-bit distance to its edge (default 16384)\n"
			":param nodes: nodes of the painters' trees, 64 words (256 B) each: the pages that hold 4^3 bricks, and the nodes above them in painters too large for one top-level table (default 16384)\n"
			":param tableWords: words for every painter's header (10 words) and top-level table (default 1048576)\n"
			":param impacts: impacts drawn a frame across all painters, 12 words each (default 4096)" )
		MAP_METHOD_AND_WRAP(
			"SetStainTimes",
			SetStainTimes,
			"Sets how long stains last at most and how long they fade out for. Stains are stored on a clock of 120 steps of maxStainTime / 120, so stain times are counted in whole steps. Raises RuntimeError when maxStainTime changes while any painter holds bricks.\n"
			":param maxStainTime: the longest a stain lasts, in seconds (default 600)\n"
			":param fadeTime: seconds a stain fades out over before it expires (default 30); 0 for none" )
		MAP_METHOD_AND_WRAP(
			"SetTexelPixels",
			SetTexelPixels,
			"Sets texelPixels: how many pixels a stain texel may span where a painter's owner is nearest the camera. Painters move to the level it asks for at their next update. Raises ValueError unless it is above 0 and finite.\n"
			":param texelPixels: pixels a stain texel may span (default 1)" )
		MAP_METHOD_AND_WRAP(
			"GetStats",
			GetStats,
			"Returns a dict of used and capacity counts, evicted, dropped-painter and dropped-brick counts, strokes kept and waiting to go into the bricks, impacts drawn last frame, the buffer size in bytes (0 while it doesn't exist), segments queued for the next Splat, and running totals: segments, jobs (bricks the Splat pass painted), bytes uploaded (bytesUploadedTotal), palette merges (a stain sharing the entry of its type in a brick whose palette is full) and palette evictions (a brick's soonest-expiring stain lost to a new type, as its palette is full), frames, and CPU time in microseconds of paint calls and of the per-frame update. The same times and counts, per frame, and what the pool holds are also blue statistics under Trinity/Painter/" )
	EXPOSURE_END()
}

namespace
{
Tr2PainterPool* GetPainterPool()
{
	return &Tr2PainterPool::Get();
}
}

MAP_FUNCTION_AND_WRAP( "GetPainterPool", GetPainterPool, "Returns the process-wide Tr2PainterPool\n:type: Tr2PainterPool" );
