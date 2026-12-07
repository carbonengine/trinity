// Copyright © 2026 CCP ehf.

#pragma once

#include "Eve/SpaceObject/Children/EveSpaceObjectChild.h"
#include "Painter/Tr2Brush.h"
#include "Painter/Tr2BrushStroke.h"
#include "Painter/Tr2PainterPool.h"
#include "Resources/Tr2GeometryProvider.h"
#include "Tr2MeshBase.h"

#include <deque>
#include <functional>

/**
 * @brief Paint that brush strokes leave on its owner, written by the GPU. Set it as an EveSpaceObject2's or an
 * EveEffectRoot2's painter. The owner calls UpdateOwner every frame and puts its index in PerObjectPS.PainterIndex, and
 * its shaders sample the paint with PainterSampleVolume( PerObjectPS.PainterIndex, position, PerObjectPS.PainterFade )
 * from Carbon/SpaceScene/Painter.fxh.
 *
 * The bounds and metresPerUnit default to the owner's: while the bounds have no volume, the painter takes the owner's
 * local bounding box once it has one, and while metresPerUnit is 0 the owner's scale. Each is taken once and kept; a
 * painter without an owner needs them set.
 *
 * A Tr2BrushStroke is a beam that moves from a start ray to an end ray. Tr2PainterPool::PaintRay takes it in world
 * space and paints it where it first meets a painter's surface, across all painters; PaintLocalRay takes it in the
 * owner's object space and paints this painter alone. The surface is the opaque areas of the owner's mesh and of
 * its paintable child meshes (EveChildMesh.paintable), or the bounds box when there are none (or there is no owner). A world ray goes through the owner's transform as of its last update
 * (none for a painter without an owner). The beam is cast more often where it crosses an edge or a bend, and the hits
 * on a painter are painted as segments between them, in the owner's object space, with a Tr2Brush, which leaves an
 * impact and a stain:
 * - The impact is kept until it ends, and shaders draw it exactly from the frame's list of impacts.
 * - The stain is kept as a stroke until it expires, and painted into bricks of 8^3 texels over the painter's bounds,
 *   at texelSize whatever the bounds' size. The painter works out which bricks a stroke reaches; Tr2PainterPool
 *   gives them slots, and its Splat pass writes the texels. The bricks are a cache: the pool may take a hidden painter's
 *   bricks, and the painter paints its strokes again once shown.
 *
 * Bricks are found through a tree: a top-level table over the bounds, then levels of nodes of 4^3 entries down to the
 * pages, which hold 4^3 bricks. Small bounds need only pages; larger ones get as many levels above them as keep the
 * top-level table within MAX_TOP_ENTRIES. Only nodes on the way to painted bricks exist.
 *
 * Strokes go into the bricks at the pool's next update, while the painter is shown.
 *
 * The texel follows the camera: it is texelSize * 2^level, at the coarsest level whose texel spans at most the pool's
 * texelPixels pixels where the owner's views see it nearest. The painter goes finer at once, and coarser only once it
 * has wanted to for a while. A new level drops the bricks and paints the strokes into bricks of the new texel.
 */
BLUE_CLASS( Tr2Painter ) :
	public IInitialize,
	public INotify
{
public:
	EXPOSE_TO_BLUE();

	Tr2Painter( IRoot* lockobj = nullptr );
	~Tr2Painter();

	// IInitialize
	bool Initialize() override;
	// INotify
	bool OnModified( Be::Var* value ) override;

	/**
	 * @brief Called by the owner every frame from its update, before its children's.
	 * @param objectToWorld The owner's world transform: world rays go through its inverse.
	 * @param boxMin, boxMax The owner's local bounding box, for bounds left to the owner; an empty box for none.
	 * @param mesh The owner's mesh, whose opaque areas are the surface; null for none.
	 * @param children The owner's children: the opaque areas of the paintable EveChildMesh among them, in containers
	 * too, are the surface as well. With neither, the surface is the bounds box.
	 */
	void UpdateOwner( const Matrix& objectToWorld, const Vector3& boxMin, const Vector3& boxMax, Tr2MeshBase* mesh, const PEveSpaceObjectChildVector* children );

	/**
	 * @brief Paints a brush stroke, in the owner's object space, where its beam first meets this painter's surface, as
	 * Tr2PainterPool::PaintRay does in world space but on this painter alone: for paint from before, or from offscreen.
	 * Until rays can be cast at the surface (the owner's mesh is loading, or the bounds aren't known yet), the stroke
	 * waits, and is painted at the first pool update that can.
	 * @param age Seconds since the stroke was painted; negative counts as 0.
	 */
	BlueStdResult PaintLocalRay( Tr2BrushStroke* stroke, Tr2Brush* brush, double age );
	/**
	 * @brief Removes all paint, strokes waiting for PaintLocalRay included, and frees all bricks.
	 */
	void Clear();
	/**
	 * @brief Reports whether the paint is shown, as an EveSpaceObject2 owner does every frame after UpdateOwner. While the last report says
	 * hidden, strokes wait to go into the bricks, impacts aren't drawn, the pool may take the bricks, and the level
	 * stays as it is. A painter nothing reports on counts as shown.
	 * @param metresPerPixel The metres a pixel spans at the nearest point of the owner, in the views that show it, the
	 * smallest of them; 0 for unknown, which asks for level 0.
	 */
	void ReportVisibility( bool shown, float metresPerPixel );
	/**
	 * @brief ReportVisibility for an owner that measures the views: where none measured (metresPerPixel 0, as on the
	 * first frame after attaching), the last measure is kept rather than going to level 0.
	 */
	void ReportMeasuredVisibility( bool shown, float metresPerPixel );

	/**
	 * @brief Where this painter's header starts in the PainterData buffer; 0 while there is nothing to sample.
	 */
	uint32_t GetBufferIndex() const;
	/**
	 * @brief The index a mesh's shaders sample with, PerObjectPS.PainterIndex: where its entry (PainterMeshEntry) is.
	 * @param mesh A paintable child mesh of the owner; null for the owner's own mesh.
	 * @return 0 while there is nothing to sample, or the mesh has no entry: the owner's update gives a paintable mesh
	 * one, then the pool's update a place in the buffer.
	 */
	uint32_t GetSampleIndex( const EveSpaceObjectChild* mesh ) const;
	uint32_t GetBrickCount() const;
	uint32_t GetStrokeCount() const;
	uint32_t GetImpactCount() const;
	uint32_t GetDepth() const;
	uint32_t GetLevel() const;
	/**
	 * @brief The texel at the current level in metres, texelSize * 2^level; 0 while the bounds aren't valid.
	 */
	float GetLevelTexelSize() const;

private:
	friend class Tr2PainterPool;

	// Where the bricks are: brick b along an axis holds texels 7b to 7b + 7, faces included
	struct Grid
	{
		bool valid = false;
		// boundsMin, in object units
		Vector3 origin = Vector3( 0.0f, 0.0f, 0.0f );
		// In object units
		float texel = 1.0f;
		uint32_t bricks[3] = { 0, 0, 0 };
		// The top-level table's dimensions: each entry covers NODE_SIDE^depth (4^depth) bricks along each axis
		uint32_t top[3] = { 0, 0, 0 };
		// Levels of nodes below the top-level table, the pages included
		uint32_t depth = 1;

		float GetBrickSpan() const
		{
			return texel * Tr2PainterLayout::BRICK_SPAN;
		}
		uint32_t GetTopEntries() const
		{
			return top[0] * top[1] * top[2];
		}
		uint32_t TopIndex( const uint32_t brick[3] ) const;
		/**
		 * @brief A brick's entry in the node of a level that covers it: in its page for level 0.
		 */
		static uint32_t NodeIndex( const uint32_t brick[3], uint32_t level );
	};

	// A segment's stain, kept until it expires so it can be painted into the bricks again
	struct Stroke
	{
		Vector3 p0;
		Vector3 p1;
		// In object units
		float radius;
		uint32_t type;
		double expiry;
	};

	// A segment's impact, kept until it ends and drawn every frame meanwhile
	struct Impact
	{
		Vector3 p0;
		Vector3 p1;
		// In object units
		float radius;
		float falloff;
		uint32_t type;
		double birth;
		double end;
		// For a colour impact's colour, which follows the brush's curve as it is now
		Tr2BrushPtr brush;
	};

	// Where a ray meets a painter's surface
	struct RayHit
	{
		// Null when the ray meets no painter, or meets the nearest from behind
		Tr2Painter* painter = nullptr;
		// In the painter's object units
		Vector3 position = Vector3( 0.0f, 0.0f, 0.0f );
		// Along the ray, in the space of the beam cast; meaningless without a hit
		float distance = 0.0f;
	};

	// The nearest hit of a ray, given its origin and normalized direction in the space of the beam cast
	using RayCaster = std::function<RayHit( const Vector3& origin, const Vector3& direction )>;

	// A brush stroke's start and end rays, with the directions normalized
	struct Beam
	{
		Vector3 startPosition = Vector3( 0.0f, 0.0f, 0.0f );
		Vector3 startDirection = Vector3( 0.0f, 0.0f, 0.0f );
		Vector3 endPosition = Vector3( 0.0f, 0.0f, 0.0f );
		Vector3 endDirection = Vector3( 0.0f, 0.0f, 0.0f );

		Beam() = default;
		// The stroke must be valid
		explicit Beam( const Tr2BrushStroke& stroke );
	};

	// A stroke PaintLocalRay painted before rays could be cast at the surface
	struct PendingRay
	{
		Beam beam;
		Tr2BrushPtr brush;
		double birth = 0.0;
	};

	// For Tr2PainterPool

	/**
	 * @brief Paints a brush stroke's beam where it meets painters' surfaces: casts the start and end rays, and paints
	 * the hits as a segment when they are on one stretch of one painter's surface, otherwise as points. They are when
	 * within the brush's smallest radius of each other, or no further apart than MAX_JOIN_SPREAD times the gap between
	 * the rays at the start hit's distance. The arguments are checked.
	 * @param cast The nearest hit of a ray in the beam's space.
	 * @param now The pool's paint time.
	 * @param birth When the stroke was painted.
	 * @return How many painters kept an impact or a stroke.
	 */
	static uint32_t PaintBeam( const Beam& beam, const RayCaster& cast, Tr2Brush* brush, double now, double birth );
	/**
	 * @brief Gathers the owner's geometry once it has all loaded, opening ray-caster sessions on it, and keeps it for as
	 * long as the owner's updates name the same geometry, taking their transforms.
	 * @return Whether rays can be cast at the surface: the grid is valid, and the geometry's ray casters are ready or
	 * failed (cast at the slow way, on the main thread). No geometry leaves the bounds box, which always can be.
	 */
	bool PrepareSurface();
	/**
	 * @brief Casts an object-space ray at the surface. Only hits within the bounds box are looked for.
	 * @param distance The nearest hit to look for, along direction: set to the hit's distance when there is one.
	 * @param hit Set to the hit, whose painter is this painter, or null when the ray meets the surface from behind, and
	 * its distance.
	 * @return Whether the ray meets the surface nearer than distance.
	 */
	bool CastRay( const Vector3& origin, const Vector3& direction, float& distance, RayHit& hit );
	/**
	 * @brief Paints an object-space segment if it reaches the bounds: keeps its impact and its stain's stroke, which go
	 * into the bricks at the pool's next update.
	 * @param now The pool's paint time.
	 * @param birth When the segment was painted.
	 * @return Whether the painter kept an impact or a stroke.
	 */
	bool PaintSegment( const Vector3& p0, const Vector3& p1, Tr2Brush* brush, double now, double birth );
	/**
	 * @brief Takes the owner's bounds and scale where they are left to it, paints the strokes waiting for PaintLocalRay
	 * once rays can be cast at the surface, forgets expired strokes and ended impacts, and while shown moves to the level
	 * the last report asks for.
	 */
	void BeginFrame( double now );
	bool IsShown() const;
	bool HoldsBricks() const
	{
		return m_topUsed != 0;
	}
	/**
	 * @brief The time of the last frame the painter was shown.
	 */
	double GetLastShown() const;
	/**
	 * @brief Paints strokes that aren't in the bricks yet, in the order they were painted.
	 * @return How many it painted, at most budget.
	 */
	uint32_t PaintStrokes( uint32_t budget );
	/**
	 * @brief Appends the impacts to draw this frame to the frame's list (the newest, as many as fit), and uploads where
	 * they start in the header if that changed. None while hidden.
	 * @param regionBase Where the list starts in the buffer.
	 * @param capacity Most impacts the list holds.
	 */
	void PackImpacts( double now, uint32_t regionBase, uint32_t capacity, std::vector<Tr2PainterLayout::DrawnImpact>& frameImpacts );
	/**
	 * @brief Frees all bricks, keeping the strokes, which are painted into bricks again once shown.
	 */
	void DropBricks();
	/**
	 * @brief The pool freed the node under a top-level entry, as its last brick lost its slot: forget it.
	 */
	void OnTopFreed( uint32_t top );
	/**
	 * @brief The object-space position of a brick's first texel.
	 */
	Vector3 GetBrickOrigin( const uint32_t brick[3] ) const;
	float GetTexel() const;
	/**
	 * @brief Uploads the header and top-level table if they changed, or always when `all`.
	 */
	void UploadTable( bool all );
	void ShiftTimes( double shift );
	uint32_t GetStrokesWaiting() const;

	// Implementation

	void PaintPendingRays( double now );
	void ReleaseSurface();
	/**
	 * @brief Where an object-space ray enters and leaves the bounds box, along its direction; negative behind its origin.
	 * @return False when its line misses the box.
	 */
	bool ClipToBounds( const Vector3& origin, const Vector3& direction, float& enter, float& leave ) const;
	/**
	 * @brief Whether the bounds have volume; while they don't, the painter takes its owner's box.
	 */
	bool HasBounds() const;
	/**
	 * @brief Takes the owner's box and scale, as UpdateOwner last noted them, for the bounds and metresPerUnit
	 * left to the owner, and makes the grid for them.
	 */
	void TakeOwnerLayout();
	/**
	 * @brief Clears all paint and makes the grid again at level 0, for new bounds or sizes. Strokes waiting for
	 * PaintLocalRay are kept.
	 */
	void RebuildGrid();
	/**
	 * @brief Removes all paint and frees all bricks, keeping the strokes waiting for PaintLocalRay.
	 */
	void ClearPaint();
	/**
	 * @brief The grid at a level, with texels of texelSize * 2^level and the fewest levels of nodes that keep the
	 * top-level table within maxTopEntries; not valid when the bounds or sizes aren't.
	 */
	Grid MakeGrid( uint32_t level, uint64_t maxTopEntries ) const;
	/**
	 * @brief Moves to the level the last report asks for: a finer one at once, a coarser one once it has been wanted
	 * for COARSER_DELAY.
	 */
	void UpdateLevel( double now );
	/**
	 * @brief Drops the bricks and makes the grid at a level. The strokes are kept, and go into the new bricks.
	 */
	void SetLevel( uint32_t level );
	/**
	 * @brief The bricks whose box a segment's reach touches: brick b holds texels 7b to 7b + 7, faces included.
	 * @return False when there are none.
	 */
	bool BrickRange( const Vector3& p0, const Vector3& p1, float reach, uint32_t range[3][2] ) const;
	/**
	 * @brief Whether the box around a segment, grown by its reach, overlaps the bounds.
	 */
	bool ReachesBounds( const Vector3& p0, const Vector3& p1, float reach ) const;
	void PaintStroke( const Stroke& stroke );
	void PaintBrick( const uint32_t brick[3], uint32_t type, double expiry, uint32_t segment );
	/**
	 * @brief The page that holds a brick, down the tree from the top-level table.
	 * @param make Take the nodes missing on the way. They are taken all at once, so none is left empty.
	 * @return NO_SLOT when a node is missing and isn't made, or there aren't enough free to make them.
	 */
	uint32_t FindPage( const uint32_t brick[3], bool make );
	bool AcquireTable();
	void ReleaseTable();
	/**
	 * @brief Gives the paintable child meshes in m_ownerGeometry an entry, with their transform to the owner as it is
	 * now, drops those of meshes no longer there, and places the entries in the table region while there is a table.
	 */
	void SyncMeshEntries();
	void PlaceMeshEntries();
	// UploadTable's parts: the header and top-level table; the entries, which point at the header
	void UploadHeader();
	void UploadMeshEntries( bool all );

	// No volume: the owner's box
	Vector3 m_boundsMin = Vector3( 0.0f, 0.0f, 0.0f );
	Vector3 m_boundsMax = Vector3( 0.0f, 0.0f, 0.0f );
	// 0: the owner's scale
	float m_metresPerUnit = 0.0f;
	float m_texelSize = 1.0f;
	// The inverse of the owner's world transform as of its last update, which PaintRay takes world rays through
	Matrix m_worldToObject = IdentityMatrix();
	// For the bounds and metresPerUnit left to the owner: its scale (0 for none) and local bounding box (if it has one
	// with volume) as of its last update. UpdateOwner notes them, on an update thread; BeginFrame takes them.
	float m_ownerMetresPerUnit = 0.0f;
	bool m_ownerHasBox = false;
	Vector3 m_ownerBoundsMin = Vector3( 0.0f, 0.0f, 0.0f );
	Vector3 m_ownerBoundsMax = Vector3( 0.0f, 0.0f, 0.0f );

	// Geometry rays are cast at: object-space rays go through fromObject into its space, and its areas are the areaCount
	// entries of the area list from areaStart
	struct SurfaceGeometry
	{
		Tr2GeometryProviderPtr geometry;
		Matrix fromObject = IdentityMatrix();
		uint32_t areaStart = 0;
		uint32_t areaCount = 0;
		// The paintable child mesh it is of; null for the owner's mesh
		const EveSpaceObjectChild* mesh = nullptr;
		// From its space to the grid's, its mesh's entry's: hits are painted there
		Matrix toGrid = IdentityMatrix();
	};
	// A mesh's entry: the owner's own, then one per paintable child mesh with geometry
	struct MeshEntry
	{
		// Null for the owner's own
		const EveSpaceObjectChild* mesh = nullptr;
		// From the mesh's space to the grid's: its transform to the owner's object space when it became paintable
		Matrix toGrid = IdentityMatrix();
		// Where it is in the pool's table region; NO_SLOT while the painter has no table, or the region is full
		uint32_t offset = Tr2PainterLayout::NO_SLOT;
		// The header index it was last uploaded with; NO_SLOT for not uploaded
		uint32_t uploadedHeader = Tr2PainterLayout::NO_SLOT;
	};
	void FreeMeshEntry( MeshEntry& entry );
	// The opaque geometry of the owner's mesh and paintable child meshes, and its areas, as of the owner's last update
	std::vector<SurfaceGeometry> m_ownerGeometry;
	std::vector<EveChildGeometryArea> m_ownerAreas;
	// For UpdateOwner, kept for its capacity
	std::vector<EveChildGeometry> m_childGeometry;
	// m_ownerGeometry as last gathered, with ray-caster sessions open on the geometry that loaded (geometry that failed
	// has no areas), and its areas. With no areas at all, the surface is the bounds box.
	std::vector<SurfaceGeometry> m_surface;
	std::vector<EveChildGeometryArea> m_surfaceAreas;
	// The owner's entry first, then the paintable child meshes' in m_ownerGeometry, as SyncMeshEntries last found them
	std::vector<MeshEntry> m_meshEntries = { MeshEntry() };
	// Strokes PaintLocalRay painted, in the order painted, waiting for rays to be cast at the surface
	std::deque<PendingRay> m_pendingRays;

	Grid m_grid;
	// The grid's level: its texel is texelSize * 2^level
	uint32_t m_level = 0;
	// A coarser level has been wanted since m_coarserSince
	bool m_wantsCoarser = false;
	double m_coarserSince = 0.0;
	// Per top-level entry, its node in the pool; NO_SLOT for none
	std::vector<uint32_t> m_top;
	// Top-level entries with a node: the painter holds bricks while any has one
	uint32_t m_topUsed = 0;
	// Where the header and top-level table are in the pool's buffer; NO_SLOT while there is no paint
	uint32_t m_table = Tr2PainterLayout::NO_SLOT;
	// The table's size in words: the header and level 0's top-level table, which every level's fits in, so the table
	// stays where it is when the level changes. Only RebuildGrid changes it, once the table is freed.
	uint32_t m_tableWords = 0;
	bool m_tableDirty = false;
	bool m_tableUploaded = false;

	// In the order they were painted; those before m_strokesPainted are in the bricks
	std::vector<Stroke> m_strokes;
	size_t m_strokesPainted = 0;
	std::vector<Impact> m_impacts;
	// Where this frame's impacts start in the buffer and how many there are, as in the header
	uint32_t m_impactStart = 0;
	uint32_t m_impactCount = 0;

	bool m_visibilityReported = false;
	bool m_reportedShown = false;
	// 0 for unknown
	float m_reportedMetresPerPixel = 0.0f;
	double m_lastShown = 0.0;
};

TYPEDEF_BLUECLASS( Tr2Painter );
