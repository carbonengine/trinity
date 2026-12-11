// Copyright © 2026 CCP ehf.

#pragma once

#include "Eve/SpaceObject/Children/EveSpaceObjectChild.h"
#include "Painter/Tr2PainterImpacts.h"

#include <deque>

BLUE_DECLARE_INTERFACE( IEveSpaceObject2 );
class EveUpdateContext;

/**
 * @brief Paint that brush strokes leave on its owner, written by the GPU. Set it as an EveSpaceObject2's or an
 * EveEffectRoot2's painter. The owner calls UpdateOwner every frame and puts its index in PerObjectPS.PainterIndex, and
 * its shaders sample the paint with PainterSampleVolume( PerObjectPS.PainterIndex, position, PerObjectPS.PainterFade )
 * from Carbon/SpaceScene/Painter.fxh.
 *
 * The bounds follow the owner: they grow to hold the owner's local bounding box and its paintable meshes' boxes, from
 * the box set (or, while that has no volume, exactly the box needed), and never shrink. Growing keeps the paint. While
 * metresPerUnit is 0 the painter takes the owner's scale, once, and keeps it. A painter without an owner needs both
 * set.
 *
 * PaintSegment paints a segment in the owner's object space with a Tr2Brush. The caller finds where paint lands (a
 * pick, a ray cast, a hit from the simulation); the painter only keeps what the segment leaves, an impact and a stain,
 * and holds room in the pool (a table, and bricks) only while it is shown and has some:
 * - The impact is kept until it ends, and shaders draw it exactly from the frame's list of impacts.
 * - The stain is kept as a stroke until it expires, and painted into bricks of 8^3 texels over the painter's bounds,
 *   at texelSize whatever the bounds' size. The painter works out which bricks a stroke reaches; Tr2PainterPool
 *   gives them slots, and its Splat pass writes the texels. The bricks are a cache: a hidden painter frees its own, the pool
 *   may take a shown painter's for one clearly bigger on screen, and the painter paints its strokes again once there is room.
 *
 * Bricks are found through a tree: a top-level table over the bounds, then levels of nodes of 4^3 entries down to the
 * pages, which hold 4^3 bricks. Small bounds need only pages; larger ones get as many levels above them as keep the
 * top-level table within MAX_TOP_ENTRIES. Only nodes on the way to painted bricks exist.
 *
 * Strokes go into the bricks at the pool's next update, while the painter is shown.
 *
 * The texel follows the camera: it is texelSize * 2^level, at the coarsest level whose texel spans at most the pool's
 * texelPixels pixels where the owner's views see it nearest, taken at every update, hidden or not. A new level drops the
 * bricks and paints the strokes into bricks of the new texel.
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
	 * @param owner Its world transform's scale is the metresPerUnit left to the owner, and the bounds grow to hold its
	 * local bounding box.
	 * @param children The owner's children: the paintable EveChildMesh among them, in containers too, get an entry, and
	 * the bounds grow to hold their boxes.
	 * @param alwaysShown False when the owner calls UpdateView for the views it is visible in, as an EveSpaceObject2 does,
	 * and an EveEffectRoot2 with a bounding sphere: the painter then takes its visibility from them at each pool update,
	 * hidden while none shows the paint. True when the owner can't measure its views: its paint stays shown.
	 */
	void UpdateOwner( IEveSpaceObject2& owner, const PEveSpaceObjectChildVector& children, bool alwaysShown );

	/**
	 * @brief Paints a segment in the owner's object space, stamped with the pool's paint time minus its age: keeps its
	 * impact and its stain's stroke where they reach the bounds. Until the bounds are known, the segment waits (at most
	 * 1024 wait, the oldest dropped first), and is painted at the first pool update that has them.
	 * @param p0, p1 The segment's ends; the same point for a single impact.
	 * @param age Seconds since the segment was painted; negative counts as 0.
	 * @param kept Set to whether the painter kept an impact or a stroke; false while the segment waits.
	 */
	BlueStdResult PaintSegment( const Vector3& p0, const Vector3& p1, Tr2Brush* brush, double age, bool& kept );
	/**
	 * @brief Removes all paint, segments waiting for the bounds included, and frees all bricks.
	 */
	void Clear();
	/**
	 * @brief Reports whether the paint is shown, as the pool does from the views of an owner that reports them. While the last report says
	 * hidden, the painter frees its table and bricks at the next pool update, strokes wait to go into the bricks, and
	 * impacts aren't drawn. A painter nothing reports on counts as shown.
	 * @param metresPerPixel The metres a pixel spans at the nearest point of the owner, in the views it is visible in,
	 * shown or not, the smallest of them; 0 when no view measured, which keeps the last measure (level 0 until there is
	 * one).
	 * @param pixelDiameter The owner's diameter on screen in pixels, in the views it is visible in, the largest of them,
	 * shown or not; 0 for none. The pool sets its fade-out size from these (Tr2PainterPool::GetFadeOutPixels), and gives
	 * room to the painters biggest on screen first.
	 */
	void ReportVisibility( bool shown, float metresPerPixel, float pixelDiameter );
	/**
	 * @brief Called by the owner for each view it is visible in, in parallel with other objects' views: notes the view
	 * for the pool's next update, and returns the paint's fade there (PerObjectPS.PainterFade). The fade is 0 up to the
	 * low detail threshold, or up to the pool's fade-out size where that is larger, then rises to 1 over a quarter of the
	 * way from the low detail threshold to the medium one, as the owner fades its SH lighting in.
	 * @param sphere The owner's bounding sphere with children, in world space.
	 * @param pixelDiameter The sphere's diameter on screen in this view, in pixels.
	 */
	float UpdateView( const EveUpdateContext& updateContext, const Vector4& sphere, float pixelDiameter );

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

	// How the bounds are divided into bricks. Brick b along an axis holds texels 7b to 7b + 7, sharing its faces with its
	// neighbours.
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

	// A segment's stain, kept until it expires so it can be painted into the bricks again: 32 B
	struct Stroke
	{
		Vector3 p0;
		Vector3 p1;
		// In object units
		float radius;
		uint32_t type : 8;
		// The step of the stroke clock it expires at (Tr2PainterPool::ToStrokeStep), which moves with the stain clock's
		// origin, so sim clock rebases leave it as it is
		uint32_t expiryStep : 24;
	};
	static_assert( sizeof( Stroke ) == 32, "A stroke takes 32 B" );

	// A segment PaintSegment painted before the bounds were known
	struct PendingSegment
	{
		Vector3 p0;
		Vector3 p1;
		Tr2BrushPtr brush;
		double birth = 0.0;
	};

	// Called by Tr2PainterPool

	/**
	 * @brief Reports what the owner's views noted since the last pool update (ReportVisibility), and starts noting
	 * them again; nothing for an owner that doesn't report its views.
	 */
	void TakeViews();
	/**
	 * @brief Takes the owner's bounds and scale where they are left to it, gives the paintable child meshes their
	 * entries, paints the segments waiting for the bounds once they are known, and forgets expired strokes and ended
	 * impacts. Frees the table and the bricks while hidden or without paint, moves to the level the last report asks for, hidden
	 * or not, and while shown takes a table for paint without one.
	 */
	void BeginFrame( double now );
	bool IsShown() const;
	/**
	 * @brief The units the painter is expected to hold in bricks: what it holds, or held the last time it dropped them
	 * scaled to its level, and at least a brick and the nodes down to it.
	 */
	uint32_t GetUnitsWanted() const;
	bool HoldsBricks() const
	{
		return m_topUsed != 0;
	}
	/**
	 * @brief Paints strokes that aren't in the bricks yet, in the order they were painted; none without a table. Stops at
	 * a stroke that finds no room: the strokes wait.
	 * @return How many it painted, at most budget.
	 */
	uint32_t PaintStrokes( uint32_t budget );
	/**
	 * @brief Marks the painter short of room this frame if it holds a table and has strokes waiting.
	 */
	void WaitForRoom();
	/**
	 * @brief Appends the impacts to draw this frame to the frame's words (Tr2PainterImpacts::Pack), and uploads where
	 * they start in the header if that changed. None while hidden.
	 * @param regionBase Where the frame's words start in the buffer.
	 * @param regionWords Most words the frame's words hold.
	 * @return How many impacts it appended.
	 */
	uint32_t PackImpacts( double now, uint32_t regionBase, uint32_t regionWords, std::vector<uint32_t>& frameWords );
	/**
	 * @brief Frees all bricks, keeping the strokes, which are painted into bricks again once shown.
	 */
	void DropBricks();
	/**
	 * @brief The pool freed a brick's slot: clears its page entry, and frees the nodes that leaves empty up to the
	 * top-level table.
	 */
	void DropBrick( const uint32_t brick[3] );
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

	/**
	 * @brief Keeps an object-space segment's impact and its stain's stroke where they reach the bounds; the stroke goes
	 * into the bricks at the pool's next update. The grid must be valid.
	 * @param now The pool's paint time.
	 * @param birth When the segment was painted.
	 * @return Whether the painter kept an impact or a stroke.
	 */
	bool KeepSegment( const Vector3& p0, const Vector3& p1, Tr2Brush* brush, double now, double birth );
	/**
	 * @brief Appends a stroke, or lengthens the last one when the stroke continues its line with the same stain.
	 */
	void AddStroke( const Stroke& stroke );
	/**
	 * @brief Removes the strokes whose stain has expired, keeping the order of the rest.
	 */
	void ForgetExpiredStrokes();
	void PaintPendingSegments( double now );
	/**
	 * @brief Whether the bounds have volume; while they don't, the painter takes exactly the box its owner needs.
	 */
	bool HasBounds() const;
	/**
	 * @brief Grows the bounds to hold the owner's box, as UpdateOwner last noted it, and the paintable meshes' boxes, and
	 * takes the owner's scale for a metresPerUnit left to the owner. Makes the grid again when either changed.
	 * @param needMin, needMax The paintable meshes' boxes where their entries sample the grid, as SyncMeshEntries found
	 * them.
	 */
	void FitOwnerLayout( Vector3 needMin, Vector3 needMax );
	/**
	 * @brief Grows the bounds to hold a box: exactly while they have no volume, else with a margin.
	 * @param needMin, needMax Inside out (as BoundingBoxInitialize leaves them) for nothing to hold.
	 * @return Whether the bounds changed.
	 */
	bool GrowBounds( const Vector3& needMin, const Vector3& needMax );
	/**
	 * @brief Makes the grid again at the current level, for new bounds or sizes: drops the bricks and keeps the strokes,
	 * which go into the new bricks, and the impacts. Clears all paint when there is no grid; without room for a table the
	 * paint waits for one. Segments waiting for the bounds are kept.
	 */
	void RebuildGrid();
	/**
	 * @brief Removes all paint and frees all bricks, keeping the segments waiting for the bounds.
	 */
	void ClearPaint();
	/**
	 * @brief The grid at a level, with texels of texelSize * 2^level and the fewest levels of nodes that keep the
	 * top-level table within maxTopEntries; not valid when the bounds or sizes aren't.
	 */
	Grid MakeGrid( uint32_t level, uint64_t maxTopEntries ) const;
	/**
	 * @brief Moves to the level the last report asks for.
	 */
	void UpdateLevel();
	/**
	 * @brief Drops the bricks and makes the grid at a level, and takes the table again if its size changes. The strokes
	 * are kept, and go into the new bricks.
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
	/**
	 * @return False when a brick it reaches found no room: too few free units for a slot and nodes, nor a painter clearly
	 * smaller on screen to take them from. The bricks before it have its segment.
	 */
	bool PaintStroke( const Stroke& stroke );
	bool PaintBrick( const uint32_t brick[3], uint32_t type, uint32_t expiryStep, uint32_t segment );
	/**
	 * @brief The page that holds a brick, down the tree from the top-level table.
	 * @param make Take the nodes missing on the way. They are taken all at once, so none is left empty.
	 * @param missing Set, when it returns NO_SLOT, to the nodes missing on the way: a missing node and one on each level
	 * below it.
	 * @return NO_SLOT when a node is missing and isn't made, or there aren't enough free to make them.
	 */
	uint32_t FindPage( const uint32_t brick[3], bool make, uint32_t* missing = nullptr );
	/**
	 * @brief Frees a node of a level, the nodes below it and their bricks' slots, leaving the entry above to the caller.
	 */
	void FreeTree( uint32_t node, uint32_t level );
	bool AcquireTable();
	void ReleaseTable();
	/**
	 * @brief Whether there is paint to keep: strokes or impacts.
	 */
	bool HasPaint() const;
	/**
	 * @brief Gives the paintable child meshes in m_paintableMeshes an entry, with their transform to the owner as it is
	 * now, drops those of meshes no longer there, and places the entries in the table region while there is a table.
	 * @param meshesMin, meshesMax Grown to hold each paintable mesh's box where its entry samples the grid.
	 */
	void SyncMeshEntries( Vector3& meshesMin, Vector3& meshesMax );
	void PlaceMeshEntries();
	// The two parts of UploadTable: the header with the top-level table, and the mesh entries, which point at the header
	void UploadHeader();
	void UploadMeshEntries( bool all );

	// Grow to hold the owner's box and its paintable meshes' boxes. While they have no volume, the next box is taken
	// exactly.
	Vector3 m_boundsMin = Vector3( 0.0f, 0.0f, 0.0f );
	Vector3 m_boundsMax = Vector3( 0.0f, 0.0f, 0.0f );
	// 0 until set; while 0, the painter takes its owner's scale, once (FitOwnerLayout)
	float m_metresPerUnit = 0.0f;
	float m_texelSize = 1.0f;
	// The owner's scale (0 for none), for a metresPerUnit left to it, and its local bounding box (if it has a finite
	// one, flat or not), for the bounds, as of its last update. UpdateOwner notes them, on an update thread; BeginFrame takes them.
	float m_ownerMetresPerUnit = 0.0f;
	bool m_ownerHasBox = false;
	Vector3 m_ownerBoundsMin = Vector3( 0.0f, 0.0f, 0.0f );
	Vector3 m_ownerBoundsMax = Vector3( 0.0f, 0.0f, 0.0f );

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
	// The paintable child meshes as of the owner's last update
	std::vector<EveChildPaintableMesh> m_paintableMeshes;
	// The owner's entry first, then the paintable child meshes', as SyncMeshEntries last found them
	std::vector<MeshEntry> m_meshEntries = { MeshEntry() };
	// Segments PaintSegment painted, in the order painted, waiting for the bounds
	std::deque<PendingSegment> m_pendingSegments;

	Grid m_grid;
	// The grid's level: its texel is texelSize * 2^level
	uint32_t m_level = 0;
	// Some of this painter's strokes had to wait for room this frame
	bool m_shortOfRoom = false;
	// Units the painter holds: its nodes and its bricks' slots
	uint32_t m_units = 0;
	// Units the painter held the last time it dropped all its bricks, scaled to the current level
	uint32_t m_unitsForBricks = 0;
	// Per top-level entry, its node in the pool; NO_SLOT for none
	std::vector<uint32_t> m_top;
	// Top-level entries with a node: the painter holds bricks while any has one
	uint32_t m_topUsed = 0;
	// Where the header and top-level table are in the pool's buffer; NO_SLOT while there is no paint
	uint32_t m_table = Tr2PainterLayout::NO_SLOT;
	// The table's size in words: the header and the level's top-level table. SetLevel changes it, once the table is freed.
	uint32_t m_tableWords = 0;
	bool m_tableDirty = false;
	bool m_tableUploaded = false;

	// In the order they were painted; those before m_strokesPainted are in the bricks
	std::vector<Stroke> m_strokes;
	size_t m_strokesPainted = 0;
	Tr2PainterImpacts m_impacts;
	// Where this frame's impacts start in the buffer and how many there are, as in the header
	uint32_t m_impactStart = 0;
	uint32_t m_impactCount = 0;

	// Shown until a report says otherwise
	bool m_reportedShown = true;
	// The last measure a report gave; 0 until one did
	float m_reportedMetresPerPixel = 0.0f;
	// As the last report gave it; 0 for not visible
	float m_reportedPixelDiameter = 0.0f;
	// What the owner's views noted since the last pool update, as ReportVisibility takes it: whether any shows the
	// paint, the smallest metres per pixel (the float maximum for none) and the largest diameter. An owner's views run
	// one after another, so plain fields do while the painter has one owner.
	bool m_alwaysShown = true;
	bool m_viewShown = false;
	float m_viewMetresPerPixel = std::numeric_limits<float>::max();
	float m_viewPixelDiameter = 0.0f;
};

TYPEDEF_BLUECLASS( Tr2Painter );
