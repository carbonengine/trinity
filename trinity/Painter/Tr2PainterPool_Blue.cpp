// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterPool.h"
#include "Painter/Tr2Brush.h"
#include "Painter/Tr2BrushStroke.h"

BLUE_DEFINE( Tr2PainterPool );

const Be::ClassInfo* Tr2PainterPool::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2PainterPool, "The process-wide store behind every Tr2Painter: one structured buffer (the PainterData shader variable) holding the nodes of the painters' trees, stain brick slots, painter tables and the frame's impacts. The bricks are a cache of the painters' strokes, written by a compute pass" )
		MAP_PROPERTY_READONLY( "maxStainTime", GetMaxStainTime, "The longest a stain lasts, in seconds (default 600); brushes' stainTime is capped at it. Set it with SetStainTimes" )
		MAP_PROPERTY_READONLY( "stainFadeTime", GetStainFadeTime, "How long a stain takes to fade out before it expires, in seconds (default 30). Set it with SetStainTimes" )
		MAP_PROPERTY_READONLY( "texelPixels", GetTexelPixels, "How many pixels a stain texel may span where a painter's owner is nearest the camera (default 1): each painter takes the coarsest level whose texel spans no more, so larger values take fewer bricks. Set it with SetTexelPixels" )
		MAP_METHOD_AND_WRAP(
			"Update",
			Update,
			"Forgets expired paint, paints shown painters' strokes into the bricks, uploads what changed and runs the Splat pass. Space scenes do this every frame with sim time; call it yourself only without a scene (tests, tools).\n"
			":param now: current time in seconds; new paint is stamped with it" )
		MAP_METHOD_AND_WRAP_OPTIONAL_ARGS(
			"PaintRay",
			PaintRay,
			1,
			"Paints a brush stroke, in world space, where its beam first meets a Tr2Painter's surface, stamped with the current time minus its age. The surface is the opaque areas of the owner's mesh and of its paintable child meshes (EveChildMesh.paintable), or the painter's bounds box when there are none (or there is no owner), as of the owner's last update; surfaces met from behind paint nothing but still block the beam. The start and end rays are cast, and their hits are painted as a segment when they are on one painter and close: within the brush's smallest radius of each other, or no further apart than twice the gap between the two rays at the start hit's distance, as on a surface the beam sweeps. Otherwise each hit is painted as a point, so a stroke should move little: one a frame, say. Painters whose bounds aren't valid, or whose owner's meshes are loading, are skipped. Each painter keeps the impacts and its stain's strokes in its owner's object space; the strokes go into the bricks at the next update. Returns how many painters kept an impact or a stroke. Raises ValueError when the stroke or brush is None, the stroke's positions aren't finite or its directions are zero or not finite, the brush's brushType or stainType is outside 0 to 255, or the age isn't finite.\n"
			":param stroke: the Tr2BrushStroke, in world space\n"
			":param brush: the Tr2Brush\n"
			":param age: seconds since the stroke was painted (default 0); negative ages count as 0" )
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
