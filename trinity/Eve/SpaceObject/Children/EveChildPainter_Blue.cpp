// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "EveChildPainter.h"

BLUE_DEFINE( EveChildPainter );

const Be::ClassInfo* EveChildPainter::ExposeToBlue()
{
	EXPOSURE_BEGIN( EveChildPainter, "Paint that segments leave on its owner, in the owner's object space, written by the GPU. Add it to a space object's effectChildren, which it takes its bounds and metresPerUnit from unless they are set; its shaders sample the paint with PainterSampleVolume( PerObjectPS.PainterIndex, position, PerObjectPS.PainterFade ) from Carbon/SpaceScene/Painter.fxh. Paint it through the pool's PaintSegment, which takes world space and paints every painter a segment reaches, through its owner's transform as of the owner's last update (world space for a painter without an owner). A Tr2Brush leaves an impact, drawn exactly until it ends, and a stain, kept as a stroke until it expires and painted into bricks at texelSize, however large the bounds. Strokes go into the bricks at the pool's next update while the painter is shown; the bricks are a cache the pool may take from hidden painters, which paint their strokes again once shown. The texel follows the camera: it is texelSize * 2^level, at the coarsest level whose texel spans at most the pool's texelPixels pixels where the owner is nearest; a new level drops the bricks and paints the strokes again" )
		MAP_INTERFACE( EveChildPainter )
		MAP_INTERFACE( EveSpaceObjectChild )
		MAP_INTERFACE( IEveSpaceObjectChild )
		MAP_INTERFACE( IInitialize )
		MAP_INTERFACE( INotify )

		MAP_ATTRIBUTE( "name", m_name, "", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "boundsMin", m_boundsMin, "Min corner of the object-space box paint can reach: a segment that misses it leaves this painter no impact or stain. While the box has no volume (the default), the painter takes its owner's local bounding box at the pool's first update after the owner has one with volume, and keeps it; set an empty box to take it again. Changing it clears all paint", Be::READWRITE | Be::PERSIST | Be::NOTIFY )
		MAP_ATTRIBUTE( "boundsMax", m_boundsMax, "Max corner of the object-space box paint can reach; see boundsMin. Changing it clears all paint", Be::READWRITE | Be::PERSIST | Be::NOTIFY )
		MAP_ATTRIBUTE( "metresPerUnit", m_metresPerUnit, "Converts object units to metres (uniform scale). At 0 (the default), the painter takes its owner's scale, the largest of its world transform's axes, at the pool's first update after the owner's, and keeps it; a painter without an owner needs it set. Changing it clears all paint", Be::READWRITE | Be::PERSIST | Be::NOTIFY )
		MAP_ATTRIBUTE( "texelSize", m_texelSize, "Metres per stain texel at level 0, the finest (default 1), whatever the bounds' size: larger bounds take more levels of nodes on the way to a brick. Changing it clears all paint and goes back to level 0", Be::READWRITE | Be::PERSIST | Be::NOTIFY )

		MAP_PROPERTY_READONLY( "bufferIndex", GetBufferIndex, "Where this painter's header starts in the PainterData buffer, as its owner puts it in PerObjectPS.PainterIndex; 0 while there is nothing to sample" )
		MAP_PROPERTY_READONLY( "brickCount", GetBrickCount, "Number of bricks holding a stain slot" )
		MAP_PROPERTY_READONLY( "strokeCount", GetStrokeCount, "Number of strokes kept: segments' stain that hasn't expired" )
		MAP_PROPERTY_READONLY( "impactCount", GetImpactCount, "Number of impacts that haven't ended" )
		MAP_PROPERTY_READONLY( "depth", GetDepth, "Levels of nodes on the way from the top-level table to a brick, the pages included: 1 for bounds small enough that the table reaches the pages directly; 0 while the bounds aren't valid" )
		MAP_PROPERTY_READONLY( "level", GetLevel, "The level of detail, 0 (the finest) to 8: the texel is texelSize * 2^level. Each update while shown, the painter takes the coarsest level whose texel spans at most the pool's texelPixels pixels at the reported metres per pixel; finer at once, coarser once wanted for a second, with a quarter-level margin. Level 0 without a report" )
		MAP_PROPERTY_READONLY( "texel", GetLevelTexelSize, "The stain texel at the current level, in metres: texelSize * 2^level; 0 while the bounds aren't valid" )

		MAP_METHOD_AND_WRAP( "Clear", Clear, "Removes all paint and frees all bricks" )
		MAP_METHOD_AND_WRAP_OPTIONAL_ARGS(
			"ReportVisibility",
			ReportVisibility,
			1,
			"Reports whether the paint is shown, as a space object owner does every frame. While the last report says hidden, strokes wait to go into the bricks, impacts aren't drawn, the pool may take the bricks for other painters, and the level stays as it is. A painter nothing reports on counts as shown.\n"
			":param shown: whether a view shows the paint\n"
			":param metresPerPixel: the metres a pixel spans at the nearest point of the owner, in the views that show it, the smallest of them (default 0); 0 for unknown, which asks for level 0" )
		MAP_METHOD_AND_WRAP( "GetParent", GetParent, "Returns the parent space object child in the hierarchy" )
		MAP_METHOD_AND_WRAP( "GetOwner", GetOwner, "Returns the owner space object" )
	EXPOSURE_END()
}
