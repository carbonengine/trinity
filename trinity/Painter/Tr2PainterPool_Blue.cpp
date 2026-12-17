// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterPool.h"

BLUE_DEFINE( Tr2PainterPool );

const Be::ClassInfo* Tr2PainterPool::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2PainterPool, "The process-wide store behind every Tr2Painter: one structured buffer (the PainterData shader variable) holding units (each a node of a painter's tree or a stain brick slot), painter tables and the frame's impacts. The bricks are a cache of the painters' strokes, written by a compute pass" )
		MAP_PROPERTY_READONLY( "maxStainTime", GetMaxStainTime, "The longest a stain lasts, in seconds (default 600); brushes' stainTime is capped at it. Set it with SetStainTimes" )
		MAP_PROPERTY_READONLY( "stainFadeTime", GetStainFadeTime, "How long a stain takes to fade out before it expires, in seconds (default 30). Set it with SetStainTimes" )
		MAP_PROPERTY_READONLY( "texelPixels", GetTexelPixels, "How many pixels a stain texel may span where a painter's owner is nearest the camera (default 1): each painter takes the coarsest level whose texel spans no more, or a coarser one where that one's bricks don't fit, so larger values take fewer bricks. Set it with SetTexelPixels" )
		MAP_PROPERTY_READONLY( "fadeOutPixels", GetFadeOutPixels, "The size on screen, in pixels, at or below which owners fade their paint out fully, so their painters give up their room (0 for none): the size of the biggest painter that, even at the coarsest level, doesn't fit in what those bigger on screen leave of 3/4 of the units. Worked out at each update from the sizes the owners last reported; owners use it above the scene's low detail threshold" )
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
			":param tableWords: words for every painter's header (10 words), its top-level table of at most 512 entries, and the entry of 13 words its mesh samples it through (default 262144)\n"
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
			"Sets texelPixels: how many pixels a stain texel may span where a painter's owner is nearest the camera. Painters move to the level it asks for, or a coarser one that fits, at their next update. Returns False, and logs an error, unless it is above 0 and finite; True once set.\n"
			":param texelPixels: pixels a stain texel may span (default 1)" )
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
