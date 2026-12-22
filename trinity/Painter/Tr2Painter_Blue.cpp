// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2Painter.h"
#include "Painter/ITr2Paintable.h"

BLUE_DEFINE_INTERFACE( ITr2Paintable );
BLUE_DEFINE( Tr2Painter );

const Be::ClassInfo* Tr2Painter::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2Painter, "Paint that brush strokes leave on its owner, in the owner's object space, written by the GPU. A space object, for its own mesh, or a child mesh has one while its paintable is on, which takes its bounds and metresPerUnit from it unless they are set; its shaders sample the paint with PainterSampleVolume( PerObjectPS.PainterIndex, position, PerObjectPS.PainterFade ) from Carbon/SpaceScene/Painter.fxh. Paint it with PaintSegment, in the root object's object space: the caller finds where paint lands. A Tr2Brush leaves an impact, drawn exactly until it ends, and a stain, kept as a stroke until it expires and painted into bricks at texelSize, however large the bounds. Strokes go into the bricks at the pool's next update while the painter is shown; the bricks are a cache the pool may take for a painter bigger on screen (the smallest first, if at least 1.5 times smaller; hidden painters hold none), and a painter paints its strokes again once there is room. The texel follows the camera: it is texelSize * 2^level, at the coarsest level whose texel spans at most the pool's texelPixels pixels where the owner is nearest, or a coarser one where that one's bricks don't fit (see level); a new level drops the bricks and paints the strokes again" )
		MAP_INTERFACE( Tr2Painter )
		MAP_INTERFACE( IInitialize )
		MAP_INTERFACE( INotify )

		MAP_ATTRIBUTE( "boundsMin", m_boundsMin, "Min corner of the object-space box paint can reach: a segment that misses it leaves this painter no impact or stain. At each pool update the box grows to hold its owner's local bounding box, with a margin, and never shrinks; while it has no volume (the default) it becomes exactly that box. Set it to make the box larger than the owner needs; set an empty box to fit the owner again. Not persisted. Changing it, or its growing, keeps the paint and paints the stains again; an empty box clears all paint", Be::READWRITE | Be::NOTIFY )
		MAP_ATTRIBUTE( "boundsMax", m_boundsMax, "Max corner of the object-space box paint can reach; see boundsMin, which says how it grows. Not persisted. Changing it, or its growing, keeps the paint and paints the stains again", Be::READWRITE | Be::NOTIFY )
		MAP_ATTRIBUTE( "metresPerUnit", m_metresPerUnit, "Converts object units to metres (uniform scale). At 0 (the default), the painter takes its owner's scale, the largest of its world transform's axes, at the pool's first update after the owner's, and keeps it; a painter without an owner needs it set. Changing it keeps the paint the same size on the object and paints the stains again; setting 0 clears all paint", Be::READWRITE | Be::PERSIST | Be::NOTIFY )
		MAP_ATTRIBUTE( "texelSize", m_texelSize, "Metres per stain texel at level 0, the finest (default 1), whatever the bounds' size: larger bounds take more levels of nodes on the way to a brick. Changing it keeps the paint and paints the stains again", Be::READWRITE | Be::PERSIST | Be::NOTIFY )

		MAP_PROPERTY_READONLY( "bufferIndex", GetBufferIndex, "Where this painter's header starts in the PainterData buffer; 0 while there is nothing to sample. Meshes sample through their own entry (PerObjectPS.PainterIndex), which points at it" )
		MAP_PROPERTY_READONLY( "brickCount", GetBrickCount, "Number of bricks holding a stain slot" )
		MAP_PROPERTY_READONLY( "strokeCount", GetStrokeCount, "Number of strokes kept: segments' stain that hasn't expired" )
		MAP_PROPERTY_READONLY( "impactCount", GetImpactCount, "Number of impacts that haven't ended" )
		MAP_PROPERTY_READONLY( "depth", GetDepth, "Levels of nodes on the way from the top-level table to a brick, the pages included: 1 for bounds small enough that the table reaches the pages directly; 0 while the bounds aren't valid" )
		MAP_PROPERTY_READONLY( "level", GetLevel, "The level of detail, 0 (the finest) to 8: the texel is texelSize * 2^level. Each update, hidden or not, the painter takes the coarsest level whose texel spans at most the pool's texelPixels pixels at the reported metres per pixel, or the finest coarser one that fits in what the painters bigger on screen leave of 3/4 of the pool's units (the coarsest if none does). Level 0 without a report" )
		MAP_PROPERTY_READONLY( "texel", GetLevelTexelSize, "The stain texel at the current level, in metres: texelSize * 2^level; 0 while the bounds aren't valid" )

		MAP_METHOD_AND_WRAP_OPTIONAL_ARGS(
			"PaintSegment",
			PaintSegment,
			1,
			"Paints a segment in the object space of the owner's root object (the space object or effect root it is on, for a space object's own mesh the object itself), stamped with the current time minus its age: texels within the brush's radii of the segment take its impact and stain. Each is kept only where it reaches the bounds, and while it still shows at that age. A child mesh's painter converts it to the mesh's space, where the mesh was at the last update, so the paint moves with it. Until the bounds are known (the owner hasn't updated with a box yet), the segment waits, and is painted at the first pool update that has them; at most 1024 wait, the oldest dropped first. Returns whether the painter kept an impact or a stroke: False while the segment waits. Raises ValueError when p0 or p1 isn't finite, the brush is None, its brushType or stainType is outside 0 to 255, or the age isn't finite.\n"
			":param p0: start of the segment, in the root object's object space\n"
			":param p1: end of the segment; equal to p0 for a single impact\n"
			":param brush: the Tr2Brush\n"
			":param age: seconds since the segment was painted (default 0); negative ages count as 0" )
		MAP_METHOD_AND_WRAP( "Clear", Clear, "Removes all paint, segments waiting for the bounds included, and frees all bricks" )
		MAP_METHOD_AND_WRAP_OPTIONAL_ARGS(
			"TestReportVisibility",
			ReportVisibility,
			2,
			"For tests only: the pool calls this itself at each update for a painter with an owner. Reports whether the paint is shown, as the pool does at each update for a painter with an owner, from the owner's views. While the last report says hidden, the painter frees its table and bricks, strokes wait to go into the bricks, and impacts aren't drawn; the level still follows metresPerPixel. A painter nothing reports on counts as shown.\n"
			":param shown: whether a view shows the paint\n"
			":param metresPerPixel: the metres a pixel spans at the nearest point of the owner, in the views it is visible in, shown or not, the smallest of them (default 0); 0 when no view measured, which keeps the last measure (level 0 until there is one)\n"
			":param pixelDiameter: the owner's diameter on screen in pixels, in the views it is visible in, the largest of them, shown or not (default 0); 0 for none. The pool sets its fadeOutPixels from these, and gives room to the painters biggest on screen first" )
	EXPOSURE_END()
}
