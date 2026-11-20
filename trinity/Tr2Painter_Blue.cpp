// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2Painter.h"

BLUE_DEFINE( Tr2Painter );

const Be::ClassInfo* Tr2Painter::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2Painter, "Paint that segments leave on one target, in its object space: an alive layer that glows and expires, and a stain layer that stays: an RGBA8 value per texel whose meaning is up to the shaders. Assign it to the painter attribute of the object that draws the target; its shaders sample it with PainterSampleVolume( PerObjectPS.PainterIndex, position, PerObjectPS.PainterFade ) from Carbon/SpaceScene/Painter.fxh. While the object's visibility updates report that it doesn't show the paint (out of view, or too small on screen), segments are queued and painted once it does" )
		MAP_INTERFACE( INotify )
		MAP_INTERFACE( IInitialize )

		MAP_ATTRIBUTE( "boundsMin", m_boundsMin, "Min corner of the object-space box that can hold paint. Changing it clears all paint", Be::READWRITE | Be::PERSIST | Be::NOTIFY )
		MAP_ATTRIBUTE( "boundsMax", m_boundsMax, "Max corner of the object-space box that can hold paint. Changing it clears all paint", Be::READWRITE | Be::PERSIST | Be::NOTIFY )
		MAP_ATTRIBUTE( "metresPerUnit", m_metresPerUnit, "Converts object units to metres (uniform scale). Changing it clears all paint", Be::READWRITE | Be::PERSIST | Be::NOTIFY )
		MAP_ATTRIBUTE( "texelSize", m_texelSize, "Metres per texel. Changing it clears all paint", Be::READWRITE | Be::PERSIST | Be::NOTIFY )

		MAP_PROPERTY_READONLY( "bufferIndex", GetBufferIndex, "Where this painter's header starts in the PainterData buffer, as owners put it in PerObjectPS.PainterIndex; 0 while shaders have nothing to sample" )
		MAP_PROPERTY_READONLY( "brickCount", GetBrickCount, "Number of bricks holding any paint" )
		MAP_PROPERTY_READONLY( "stainBrickCount", GetStainBrickCount, "Number of bricks holding stain paint" )
		MAP_PROPERTY_READONLY( "aliveBrickCount", GetAliveBrickCount, "Number of bricks holding alive paint" )
		MAP_PROPERTY_READONLY( "visible", IsVisible, "Whether segments are painted at once: False while, as of the pool's last Update, owners reported that none of them shows the paint, so PaintSegment queues segments" )
		MAP_PROPERTY_READONLY( "deferredSegmentCount", GetDeferredSegmentCount, "Number of segments queued until an owner shows the paint (at most 1024; past that the oldest is painted at once)" )

		MAP_METHOD_AND_WRAP_OPTIONAL_ARGS(
			"PaintSegment",
			PaintSegment,
			1,
			"Paints one segment, stamped with the current time minus its age. Texels within the brush's radii of the segment get paint that falls off with their distance to it, the same from any direction.\n"
			":param p0: start of the segment, in object space\n"
			":param p1: end of the segment; equal to p0 for a single impact\n"
			":param brush: the Tr2PainterBrush. Paint that glows takes an entry in the pool's brush table (256 entries, shared by every painter), which the pool keeps, with a reference to the brush, until that paint stops glowing; while every entry is taken, segments paint only the stain\n"
			":param age: seconds since the segment was painted (default 0). Pass it when replaying older segments, so they glow only for the time they have left; paint already dead at that age writes only the stain. Negative ages count as 0\n"
			"While the painter isn't visible the segment is queued instead, and painted once an owner shows the paint, with the age it has by then and its brush's settings then" )
		MAP_METHOD_AND_WRAP(
			"ClearRegion",
			ClearRegion,
			"Removes alive and stain paint inside an object-space box. Queued segments are painted first.\n"
			":param boxMin: min corner\n"
			":param boxMax: max corner" )
		MAP_METHOD_AND_WRAP( "Clear", Clear, "Removes all paint and frees all bricks; queued segments are dropped" )
		MAP_METHOD_AND_WRAP(
			"ReportVisibility",
			ReportVisibility,
			"Tells the painter whether an owner shows its paint in a view: drawn, and big enough on screen that its shaders sample the paint. Space objects call it from their visibility update, once per view; call it yourself for an owner of your own. Each pool Update takes the reports made since the one before: when there were some and none said visible, the painter queues segments until one does. A painter nobody reports on paints at once.\n"
			":param visible: whether this owner shows the paint in this view" )
		MAP_METHOD_AND_WRAP(
			"Sample",
			Sample,
			"Samples both layers at an object-space position on the CPU, the way PainterSampleVolume does, with the alive layer at the pool's current time. Paints queued segments first. Brush curves are evaluated exactly, where shaders pick the nearest of 256 samples. For tests and debugging.\n"
			":param position: object-space position\n"
			":return: (alive, stain), each an (r, g, b, a) tuple" )
	EXPOSURE_END()
}
