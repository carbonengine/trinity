// Copyright © 2026 CCP ehf.

#pragma once

#include "Tr2PainterBrush.h"
#include "Tr2PainterCoarseStain.h"
#include "Tr2PainterPool.h"
#include "Tr2PainterSurface.h"
#include "Tr2PainterTable.h"

#include <atomic>
#include <deque>
#include <memory>
#include <set>

BLUE_DECLARE( Tr2GeometryProvider );
struct ITr2DebugRenderer2;
struct Tr2PainterBrickPaint;
struct Tr2PainterFootprint;
BLUE_CLASS_IMPL( Tr2Painter );

/**
 * @brief Receives segments painted on one target and holds the paint they leave, for shaders to sample.
 *
 * Segments are given in the target's object space. A segment paints everything within its brush's radii of it, the
 * same from any direction. Paint is stored in sparse bricks of 8^3 texels (neighbours share faces) in two layers: an
 * alive layer that glows and expires, and a stain layer that stays until cleared or evicted. A stain is an RGBA8 value
 * per texel whose meaning is up to the shaders that sample it: a colour, a coverage, or a scar's proximity. Brick
 * storage comes from the process-wide Tr2PainterPool, which uploads it into the PainterData shader buffer. The alive
 * layer is uploaded as state (death time and the brush's entry in the pool's brush table) when painted; shaders turn
 * it into colour with the painter's clock and the brush's curve, which the pool keeps. Give the painter to the object
 * that draws the target (EveSpaceObject2 or EveEffectRoot2 painter attribute); the object puts GetBufferIndex in its
 * per-object data, and shaders sample with PainterSampleVolume( PerObjectPS.PainterIndex, position,
 * PerObjectPS.PainterFade ) from Painter.fxh.
 *
 * Owners also report whether they show the paint (ReportVisibility). While none does, PaintSegment queues segments
 * instead of painting them, and the pool paints the queue, with the age the segments have by then, once an owner
 * shows the paint again.
 *
 * Shaders only sample the paint on the target's surface, and only read the brick their sample lies in. With a surface
 * (SetSurface; space objects give their mesh), paint goes only into bricks the surface passes through, and bricks it
 * no longer passes through are freed when the geometry changes. Without one, paint goes wherever the brush reaches.
 * With shellOnly (the default), bricks of the surface that are buried inside it, sealed off from the outside of the
 * painter's box, take no paint either: nothing can hit them. The list of bricks is built on the background worker
 * from a copy of the triangles (Tr2PainterSurface); PaintSegment queues segments while it is built (or while the
 * geometry loads), and the pool paints them once it is ready.
 *
 * With coarseStain on, the painter also keeps the stain at every brick corner of its pages (Tr2PainterCoarseStain).
 * Where a stain brick was evicted, shaders fall back to the corners, so old stain blurs rather than leaving
 * brick-shaped holes; a brick painted again starts from them.
 */
class Tr2Painter : public INotify,
				   public IInitialize
{
public:
	EXPOSE_TO_BLUE();

	// Most segments a painter queues while it can't paint them; past it the oldest is painted at once
	static constexpr uint32_t MAX_DEFERRED_SEGMENTS = 1024;

	Tr2Painter( IRoot* lockobj = nullptr );
	~Tr2Painter();

	bool OnModified( Be::Var* value ) override;
	bool Initialize() override;

	/**
	 * @brief Sets the geometry whose surface the paint is kept on (the most detailed loaded LOD of one of its meshes,
	 * in the painter's object space); null for none. Main thread only; space objects set their mesh every frame.
	 */
	void SetSurface( Tr2GeometryProvider* geometry, uint32_t meshIndex );
	/**
	 * @brief Sets the surface as object-space triangles, three corners each, replacing any geometry; for owners
	 * without a mesh and for tests.
	 */
	BlueStdResult SetSurfaceTriangles( std::vector<Vector3> corners );
	Tr2GeometryProvider* GetSurface() const;
	uint32_t GetSurfaceMeshIndex() const;
	/**
	 * @brief Bricks on the surface's list (buried ones aren't), and bricks shellOnly left off as buried; 0 while there
	 * is no list.
	 */
	uint32_t GetSurfaceBrickCount() const;
	uint32_t GetBuriedBrickCount() const;
	/**
	 * @brief Whether paint waits for the surface's list of bricks: it is being built, or is to be built once the
	 * geometry is loaded.
	 */
	bool IsSurfacePending() const;

	/**
	 * @brief Paints one segment, stamped with the pool's current time minus its age; queued instead while the painter
	 * can't paint (not visible, or the surface list is pending), and painted with the age it has by then.
	 * @param p0 Start of the segment, in object space.
	 * @param p1 End of the segment; equal to p0 for a single impact.
	 * @param age Seconds since the segment was painted; negative counts as 0.
	 */
	BlueStdResult PaintSegment( const Vector3& p0, const Vector3& p1, Tr2PainterBrush* brush, double age );

	/**
	 * @brief Removes paint inside an object-space box, after painting queued segments.
	 */
	void ClearRegion( const Vector3& boxMin, const Vector3& boxMax );

	/**
	 * @brief Removes all paint and frees all bricks; queued segments are dropped.
	 */
	void Clear();

	/**
	 * @brief Samples both layers at an object-space position on the CPU as PainterSampleVolume does, after painting
	 * queued segments; brush curves are evaluated exactly. For tests and debugging.
	 * @return (alive, stain)
	 */
	std::pair<Vector4, Vector4> Sample( const Vector3& position );

	/**
	 * @brief Tells the painter whether an owner shows its paint in a view. Owners call it once per view from their
	 * visibility update; safe from any thread. The pool's Update takes the reports since the last one: some, and none
	 * visible, means segments are queued until one is. A painter nobody reports on paints at once.
	 */
	void ReportVisibility( bool visible );
	bool IsVisible() const;
	uint32_t GetDeferredSegmentCount() const;

	/**
	 * @brief The fade owners give paint by the object's size on screen (PerObjectPS.PainterFade): 0 up to the low
	 * detail threshold, rising to 1 over a quarter of the way to the medium one, as space objects fade their SH
	 * lighting.
	 */
	static float GetScreenFade( float pixelDiameter, float lowDetailThreshold, float mediumDetailThreshold );

	/**
	 * @brief Where this painter's header starts in the PainterData buffer, for the owner's per-object data; 0 while
	 * shaders have nothing to sample. Changes only in the pool's Update and in calls that change the layout.
	 */
	uint32_t GetBufferIndex() const;

	uint32_t GetBrickCount() const;
	uint32_t GetStainBrickCount() const;
	uint32_t GetAliveBrickCount() const;
	uint32_t GetCoarseBlockCount() const;

	/**
	 * @brief Adds the painter's debug renderer options (Painter Bricks, Painter Texels, Painter Surface), for an
	 * owner's GetDebugOptions. Both are defined in Tr2PainterDebug.cpp.
	 */
	static void GetDebugOptions( std::set<std::string>& options );
	/**
	 * @brief Draws what the owner's enabled painter options ask for, with the transform the owner draws the painter's
	 * object space with. Main thread.
	 */
	void RenderDebugInfo( ITr2DebugRenderer2& renderer, IRoot* owner, const Matrix& objectToWorld );

private:
	friend class Tr2PainterPool;

	using Layer = Tr2PainterLayout::Layer;
	using Texels = Tr2PainterTexels;

	struct LayerBrick
	{
		// Null while the brick holds nothing in the layer
		std::unique_ptr<Texels> texels;
		uint32_t slot = Tr2PainterLayout::NO_SLOT;
		// Listed for upload
		bool dirty = false;
	};

	struct Brick
	{
		LayerBrick layers[Tr2PainterLayout::LAYER_COUNT];

		bool IsEmpty() const;
	};
	using Bricks = std::unordered_map<uint32_t, Brick>;

	// A segment PaintSegment queued while the painter couldn't paint it
	struct DeferredSegment
	{
		Vector3 p0;
		Vector3 p1;
		Tr2PainterBrushPtr brush;
		// Pool time the segment was painted at
		double birth;
	};

	// Interface for Tr2PainterPool

	/**
	 * @brief Takes the visibility reports made since the last call, takes a finished surface list (or starts one that
	 * queued segments wait for), and paints the queued segments once the painter can. The pool calls it for every
	 * painter before any UpdatePaint, so painting here, which can evict other painters' bricks, happens before any
	 * painter uploads its frame.
	 */
	void BeginFrame();
	/**
	 * @brief Sets the painter's clock to the given time, and uploads what changed.
	 */
	void UpdatePaint( double now );
	/**
	 * @brief Marks every brick and the table for upload, after the pool's buffer was recreated.
	 */
	void MarkAllDirty();
	/**
	 * @brief The pool dropped its buffer: nothing of this painter is on the GPU until the next upload.
	 */
	void OnBufferReleased();
	/**
	 * @brief The pool reset its table region: forget the table range without freeing it, and take a new one.
	 */
	void OnTablesReset();
	/**
	 * @brief Moves the painter's stored times by the given seconds, after the pool's clock was rebased.
	 */
	void ShiftClock( double seconds );
	/**
	 * @brief Drops a brick's layer after the pool took its slot back: it evicted it, or the brick's glow died. The pool
	 * frees the slot.
	 */
	void OnSlotReleased( Layer layer, uint32_t brickKey );

	// Painting

	/**
	 * @brief Whether segments are painted at once rather than queued: an owner shows the paint, and the surface's list
	 * is ready.
	 */
	bool CanPaintNow() const;
	/**
	 * @brief Paints a segment (validated by PaintSegment) born at the given pool time.
	 */
	void PaintNow( const Vector3& p0, const Vector3& p1, Tr2PainterBrush* brush, double birth );
	/**
	 * @brief Sets up what a segment paints: takes its brush's entry in the pool's brush table and moves the epoch back
	 * to its birth when it glows. False when it paints nothing in the painter's box.
	 */
	bool PrepareFootprint( const Vector3& p0, const Vector3& p1, Tr2PainterBrush& brush, double birth, Tr2PainterFootprint& footprint );
	/**
	 * @brief Combines a segment's paint into a brick, taking the brick and its layers' slots as needed.
	 */
	void PaintBrick( uint32_t key, const Tr2PainterBrickPaint& paint, int32_t stainAddMask );
	/**
	 * @brief Paints the queued segments, oldest first, and empties the queue.
	 */
	void PaintDeferred();

	// Surface

	/**
	 * @brief Brings the surface's list up to date (Tr2PainterSurface::Update), freeing the bricks a new list leaves off.
	 */
	void UpdateSurface( bool start, bool wait );

	// Bricks

	void RegisterWithPool();
	void RebuildLayout();
	bool HasPaint() const;
	/**
	 * @brief Adds a brick, taking a reference on its page. False when the pool has no page for it.
	 */
	bool AcquireBrick( uint32_t key );
	/**
	 * @brief Gives a brick's layers and page entry back, and erases it.
	 * @return The brick after it.
	 */
	Bricks::iterator ReleaseBrick( Bricks::iterator it );
	void RemoveBrickIfEmpty( uint32_t key );
	/**
	 * @brief Returns a brick's texels of a layer, taking a slot from the pool when it has none.
	 * @return Null when the layer has no slots at all.
	 */
	Texels* AcquireLayer( uint32_t key, Brick& brick, Layer layer );
	/**
	 * @brief Lists a brick's layer for upload.
	 */
	void MarkLayerDirty( uint32_t key, Brick& brick, Layer layer );
	/**
	 * @brief Gives a brick's layer slot back to the pool and drops its texels.
	 */
	void FreeLayer( Brick& brick, Layer layer );
	/**
	 * @brief Drops a brick's layer whose slot the pool already took back.
	 */
	void DropLayer( Brick& brick, Layer layer );
	void UpdatePageEntry( uint32_t key, const Brick& brick );

	// Alive clock

	/**
	 * @brief The death time an alive state holds, in pool seconds.
	 */
	double ToSeconds( uint32_t state ) const;
	/**
	 * @brief A pool time in ticks since the epoch, as per-texel work and shaders count time.
	 */
	float ToTicks( double time ) const;
	void RebaseEpoch( double earlierEpoch );
	/**
	 * @brief The painter's clock as the header holds it: ticks since the epoch, as a float.
	 */
	uint32_t ClockBits( double now ) const;
	Vector4 EvaluateAliveTexel( uint32_t state, float nowTicks ) const;

	Vector3 m_boundsMin = Vector3( 0.0f, 0.0f, 0.0f );
	Vector3 m_boundsMax = Vector3( 0.0f, 0.0f, 0.0f );
	float m_metresPerUnit = 1.0f;
	float m_texelSize = 0.33f;
	// Metres off the surface that bricks still count as on it
	float m_surfaceMargin = 0.0f;
	// Leave bricks buried inside the surface off the list
	bool m_shellOnly = true;
	// Build the surface's list on the calling thread instead of the background worker (tests, tools)
	bool m_synchronousSurface = false;
	// Keep coarse stain, for shaders to fall back to where stain bricks were evicted
	bool m_coarseStain = false;

	Tr2PainterGrid m_grid;
	Tr2PainterTable m_table;
	Bricks m_bricks;
	// Per layer: bricks whose texels changed since the last upload, and bricks holding the layer
	std::vector<uint32_t> m_dirty[Tr2PainterLayout::LAYER_COUNT];
	uint32_t m_layerBrickCount[Tr2PainterLayout::LAYER_COUNT] = {};
	Tr2PainterSurface m_surface{ m_grid };
	Tr2PainterCoarseStain m_coarse{ m_grid, m_table };

	// Time that alive death ticks count from; valid while any brick is alive
	double m_epoch = 0.0;
	bool m_epochValid = false;

	bool m_registered = false;

	// Segments painted while the painter couldn't paint them, oldest first
	std::deque<DeferredSegment> m_deferred;
	// Owners reported visibility since the pool's last Update, and one of them said visible. Set from any thread.
	std::atomic<bool> m_visibilityReported{ false };
	std::atomic<bool> m_reportedVisible{ false };
	// Owners show the paint, as of the pool's last Update
	bool m_visible = true;
};

TYPEDEF_BLUECLASS( Tr2Painter );
