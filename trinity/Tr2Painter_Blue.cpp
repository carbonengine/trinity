// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2Painter.h"
#include "Resources/Tr2GeometryProvider.h"

BLUE_DEFINE( Tr2Painter );

const Be::ClassInfo* Tr2Painter::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2Painter, "Paint that segments leave on one target, in its object space: an alive layer that glows and expires, and a stain layer that stays: an RGBA8 value per texel whose meaning is up to the shaders. Assign it to the painter attribute of the object that draws the target; its shaders sample it with PainterSampleVolume( PerObjectPS.PainterIndex, position, PerObjectPS.PainterFade ) from Carbon/SpaceScene/Painter.fxh. While the object's visibility updates report that it doesn't show the paint (out of view, or too small on screen), segments are queued and painted once it does. With a surface (space objects give their mesh), paint is kept only in bricks the surface passes through" )
		MAP_INTERFACE( INotify )
		MAP_INTERFACE( IInitialize )

		MAP_ATTRIBUTE( "boundsMin", m_boundsMin, "Min corner of the object-space box that can hold paint. Changing it clears all paint", Be::READWRITE | Be::PERSIST | Be::NOTIFY )
		MAP_ATTRIBUTE( "boundsMax", m_boundsMax, "Max corner of the object-space box that can hold paint. Changing it clears all paint", Be::READWRITE | Be::PERSIST | Be::NOTIFY )
		MAP_ATTRIBUTE( "metresPerUnit", m_metresPerUnit, "Converts object units to metres (uniform scale). Changing it clears all paint", Be::READWRITE | Be::PERSIST | Be::NOTIFY )
		MAP_ATTRIBUTE( "texelSize", m_texelSize, "Metres per texel. Changing it clears all paint", Be::READWRITE | Be::PERSIST | Be::NOTIFY )
		MAP_ATTRIBUTE( "surfaceMargin", m_surfaceMargin, "Metres off the surface within which bricks still take paint (default 0: only bricks the surface passes through). Raise it when a lower LOD's surface strays outside them. Changing it rebuilds the list at the next paint", Be::READWRITE | Be::PERSIST | Be::NOTIFY )
		MAP_ATTRIBUTE( "shellOnly", m_shellOnly, "Leave the surface's buried bricks off the list, so they take no paint: those sealed off from the outside of the box by the surface, such as geometry inside a closed hull. Bricks within two bricks (plus surfaceMargin) of the outside are kept; holes wider than a brick let the outside in. On by default. Changing it rebuilds the list at the next paint", Be::READWRITE | Be::PERSIST | Be::NOTIFY )
		MAP_ATTRIBUTE( "synchronousSurface", m_synchronousSurface, "Build the surface's list of bricks on the calling thread when a paint needs it, instead of on the background worker; for tests and tools. Off by default: segments painted while the list is built are queued, and painted once it is ready", Be::READWRITE )
		MAP_ATTRIBUTE( "coarseStain", m_coarseStain, "Keep the stain at every brick corner too, in one of the pool's coarse blocks per page (SetCapacities coarseBlocks; none by default). Where a stain brick was evicted shaders fall back to the corners, so old stain blurs instead of leaving brick-shaped holes, and a brick painted again starts from them. Off by default; turning it off frees the blocks", Be::READWRITE | Be::PERSIST | Be::NOTIFY )

		MAP_PROPERTY_READONLY( "bufferIndex", GetBufferIndex, "Where this painter's header starts in the PainterData buffer, as owners put it in PerObjectPS.PainterIndex; 0 while shaders have nothing to sample" )
		MAP_PROPERTY_READONLY( "brickCount", GetBrickCount, "Number of bricks holding any paint" )
		MAP_PROPERTY_READONLY( "stainBrickCount", GetStainBrickCount, "Number of bricks holding stain paint" )
		MAP_PROPERTY_READONLY( "aliveBrickCount", GetAliveBrickCount, "Number of bricks holding alive paint" )
		MAP_PROPERTY_READONLY( "coarseBlockCount", GetCoarseBlockCount, "Number of the pool's coarse blocks this painter holds (coarseStain)" )
		MAP_PROPERTY_READONLY( "surface", GetSurface, "The geometry whose surface the paint is kept on (SetSurface); None for none" )
		MAP_PROPERTY_READONLY( "surfaceMeshIndex", GetSurfaceMeshIndex, "The mesh of surface whose surface the paint is kept on" )
		MAP_PROPERTY_READONLY( "surfaceBrickCount", GetSurfaceBrickCount, "Number of bricks the surface passes through, by the list paint goes by; 0 while there is none (no surface, or it isn't loaded yet). Buried bricks (shellOnly) aren't on it" )
		MAP_PROPERTY_READONLY( "buriedBrickCount", GetBuriedBrickCount, "Number of bricks the surface passes through that shellOnly left off the list as buried; 0 while there is no list" )
		MAP_PROPERTY_READONLY( "surfacePending", IsSurfacePending, "Whether paint waits for the surface's list of bricks: it is being built on the background worker, or is to be built once the geometry is loaded. PaintSegment queues segments meanwhile; the pool's Update paints them once it is ready" )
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
			"While the painter isn't visible, or its surface's list of bricks is being built (surfacePending), the segment is queued instead, and painted once an owner shows the paint and the list is ready, with the age it has by then and its brush's settings then" )
		MAP_METHOD_AND_WRAP(
			"ClearRegion",
			ClearRegion,
			"Removes alive and stain paint inside an object-space box. Queued segments are painted first, after waiting for a surface list being built.\n"
			":param boxMin: min corner\n"
			":param boxMax: max corner" )
		MAP_METHOD_AND_WRAP( "Clear", Clear, "Removes all paint and frees all bricks; queued segments are dropped" )
		MAP_METHOD_AND_WRAP(
			"SetSurface",
			SetSurface,
			"Sets the geometry whose surface the paint is kept on: shaders only sample there, and only the brick a sample lies in, so paint goes only into bricks the surface passes through (or comes within surfaceMargin of). The list of them is built from the most detailed loaded LOD at the first paint once the geometry is loaded, and again after it reloads or rebuilds (as voxel geometry does when its data changes), freeing bricks the surface no longer passes through. The triangles are read on the main thread and the list is built on the background worker (unless synchronousSurface): segments painted until it is ready, or while the geometry loads, are queued and painted once it is. Space objects set their mesh every frame; call it for an owner of your own.\n"
			":param geometry: a Tr2GeometryProvider in the painter's object space, or None for no surface\n"
			":param meshIndex: the mesh within it" )
		MAP_METHOD_AND_WRAP(
			"SetSurfaceTriangles",
			SetSurfaceTriangles,
			"Sets the surface as triangles instead of a geometry, for owners without a mesh and for tests; SetSurface (which space objects with a mesh call every frame) replaces it. The list of bricks is built at the next paint, freeing bricks the surface doesn't pass through.\n"
			":param corners: object-space points, three per triangle" )
		MAP_METHOD_AND_WRAP(
			"ReportVisibility",
			ReportVisibility,
			"Tells the painter whether an owner shows its paint in a view: drawn, and big enough on screen that its shaders sample the paint. Space objects call it from their visibility update, once per view; call it yourself for an owner of your own. Each pool Update takes the reports made since the one before: when there were some and none said visible, the painter queues segments until one does. A painter nobody reports on paints at once.\n"
			":param visible: whether this owner shows the paint in this view" )
		MAP_METHOD_AND_WRAP(
			"Sample",
			Sample,
			"Samples both layers at an object-space position on the CPU, the way PainterSampleVolume does, with the alive layer at the pool's current time. Paints queued segments first, after waiting for a surface list being built. Brush curves are evaluated exactly, where shaders pick the nearest of 256 samples. For tests and debugging.\n"
			":param position: object-space position\n"
			":return: (alive, stain), each an (r, g, b, a) tuple" )
	EXPOSURE_END()
}
