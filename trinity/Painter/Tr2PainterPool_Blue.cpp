// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterPool.h"

BLUE_DEFINE( Tr2PainterPool );

const Be::ClassInfo* Tr2PainterPool::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2PainterPool, "The process-wide store behind every Tr2Painter: one structured buffer (the PainterData shader variable) holding units (each a node of a painter's tree or a stain brick slot), painter tables and the frame's impacts. The bricks are a cache of the painters' strokes, written by a compute pass" )
		MAP_PROPERTY_READONLY( "maxStainTime", GetMaxStainTime, "The longest a stain lasts, in seconds (default 600); brushes' stainTime is capped at it. Set it with SetStainTimes" )
		MAP_PROPERTY_READONLY( "stainFadeTime", GetStainFadeTime, "How long a stain takes to fade out before it expires, in seconds (default 30). Set it with SetStainTimes" )
		MAP_PROPERTY_READONLY( "texelPixels", GetTexelPixels, "How many pixels a stain texel may span where a painter's owner is nearest the camera (default 1): each painter takes the coarsest level whose texel spans no more, so larger values take fewer bricks. Set it with SetTexelPixels" )
		MAP_PROPERTY_READONLY( "fadeOutPixels", GetFadeOutPixels, "The size on screen, in pixels, at or below which space objects fade their paint out fully, so their painters give up their room (0 for none): the largest that leaves the painters bigger on screen wanting no more than 3/4 of the units. Worked out at each update from the sizes the owners last reported; owners use it above the scene's low detail threshold" )
		MAP_METHOD_AND_WRAP(
			"Update",
			Update,
			"Forgets expired paint, paints shown painters' strokes into the bricks, uploads what changed and runs the Splat pass. Space scenes do this every frame with sim time; call it yourself only without a scene (tests, tools).\n"
			":param now: current time in seconds; new paint is stamped with it" )
		MAP_METHOD_AND_WRAP(
			"SetCapacities",
			SetCapacities,
			"Sets the capacities. Returns False, and logs an error, while any painter holds a table, for 0 units, or when the buffer would need more than 2^27 words; True once set.\n"
			":param units: units of 66 words (264 B), each a stain brick slot or a node of the painters' trees, taken from one pool: a brick's slot holds a palette of 3 stains, and per texel a 2-bit index into it and a 2-bit distance to its edge; a node is a page that holds 4^3 bricks, or a node above them in painters too large for one top-level table (default 61440)\n"
			":param tableWords: words for every painter's header (10 words), its top-level table of at most 512 entries, and an entry of 13 words for each mesh that samples it (default 262144)\n"
			":param impactWords: words for the impacts drawn a frame across all painters, 12 words each, and for each drawing painter its cell grid of 516 words and the grid's index list, a word per cell an impact reaches (default 131072)" )
		MAP_METHOD_AND_WRAP(
			"SetStainTimes",
			SetStainTimes,
			"Sets how long stains last at most and how long they fade out for. Stains are stored on a clock of 256 steps of maxStainTime / 120 each and last at most 120 of them, so stain times are counted in whole steps. Returns False, and logs an error, unless maxStainTime is above 0 and fadeTime 0 or above, both finite, or when maxStainTime changes while any painter holds bricks; True once set.\n"
			":param maxStainTime: the longest a stain lasts, in seconds (default 600)\n"
			":param fadeTime: seconds a stain fades out over before it expires (default 30); 0 for none" )
		MAP_METHOD_AND_WRAP(
			"SetTexelPixels",
			SetTexelPixels,
			"Sets texelPixels: how many pixels a stain texel may span where a painter's owner is nearest the camera. Painters move to the level it asks for at their next update. Returns False, and logs an error, unless it is above 0 and finite; True once set.\n"
			":param texelPixels: pixels a stain texel may span (default 1)" )
		MAP_METHOD_AND_WRAP(
			"GetStats",
			GetStats,
			"Returns a dict of used and capacity counts (unitsCapacity and unitsUsed, of which stainBricksUsed and nodesUsed; tableWords and impactWords), dropped-painter counts (painters whose bricks went to a painter bigger on screen) and the bricks they held, strokes kept, waiting to go into the bricks, and waiting for room, fadeOutPixels rounded down, impacts drawn last frame, the buffer size in bytes (0 while it doesn't exist), segments queued for the next Splat, and running totals: segments, jobs (bricks the Splat pass painted), bytes uploaded (bytesUploadedTotal), palette merges (a stain sharing the entry of its type in a brick whose palette is full) and palette evictions (a brick's soonest-expiring stain lost to a new type, as its palette is full), frames, and CPU time in microseconds of paint calls and of the per-frame update. The same times and counts, per frame, and what the pool holds are also blue statistics under Trinity/Painter/" )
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
