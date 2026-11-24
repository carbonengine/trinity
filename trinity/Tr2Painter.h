// Copyright © 2026 CCP ehf.

#pragma once

#include "Tr2PainterBrush.h"
#include "Tr2PainterPool.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <set>

BLUE_DECLARE( Tr2GeometryProvider );
struct ITr2DebugRenderer2;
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
 * from a copy of the triangles; PaintSegment queues segments while it is built (or while the geometry loads), and the
 * pool paints them once it is ready.
 *
 * With coarseStain on, the painter also keeps the stain at every brick corner of its pages, in one of the pool's
 * coarse blocks per page. Where a stain brick was evicted, shaders fall back to the corners, so old stain blurs rather
 * than leaving brick-shaped holes; a brick painted again starts from them.
 */
class Tr2Painter : public INotify,
				   public IInitialize,
				   public IBlueAsyncResNotifyTarget
{
public:
	EXPOSE_TO_BLUE();

	// Most segments a painter queues while no owner shows its paint; past it the oldest is painted at once
	static constexpr uint32_t MAX_DEFERRED_SEGMENTS = 1024;
	// With shellOnly, bricks of the surface within this many bricks of the outside are kept (plus the margin): a brick
	// the outside of a surface lies in can be two from the open bricks beyond it, as a triangle marks every brick it
	// touches. Deeper ones are buried.
	static constexpr uint32_t SHELL_REACH = 2;

	// Debug renderer options; owners list them (GetDebugOptions) and pass them on (RenderDebugInfo)
	static constexpr const char* DEBUG_OPTION_BRICKS = "Painter Bricks";
	static constexpr const char* DEBUG_OPTION_TEXELS = "Painter Texels";
	static constexpr const char* DEBUG_OPTION_SURFACE = "Painter Surface";
	// Most brick boxes, and most texels, one painter draws for the debug renderer per frame, nearest the camera first
	static constexpr uint32_t MAX_DEBUG_BOXES = 16384;
	static constexpr uint32_t MAX_DEBUG_TEXELS = 16384;

	Tr2Painter( IRoot* lockobj = nullptr );
	~Tr2Painter();

	bool OnModified( Be::Var* value ) override;
	bool Initialize() override;

	// IBlueAsyncResNotifyTarget, for the surface geometry
	void ReleaseCachedData( BlueAsyncRes* resource ) override;
	void RebuildCachedData( BlueAsyncRes* resource ) override;

	/**
	 * @brief Sets the geometry whose surface the paint is kept on: the most detailed loaded LOD of one of its meshes,
	 * in the painter's object space. Paint goes only into bricks the surface passes through (or comes within
	 * surfaceMargin of); the list of them is built at the first paint once the geometry is loaded, and again after it
	 * reloads or rebuilds, freeing bricks it no longer passes through. The triangles are read on the main thread and
	 * the list is built on the background worker (unless synchronousSurface); segments painted until it is ready, or
	 * while the geometry loads, are queued and painted once it is. Main thread only. Space objects set their mesh every
	 * frame.
	 * @param geometry The geometry; null for no surface.
	 * @param meshIndex The mesh within it.
	 */
	void SetSurface( Tr2GeometryProvider* geometry, uint32_t meshIndex );
	/**
	 * @brief Sets the surface as triangles in object space, three corners each, replacing any geometry; for owners
	 * without a mesh and for tests. The list of bricks is built at the next paint.
	 */
	BlueStdResult SetSurfaceTriangles( std::vector<Vector3> corners );
	Tr2GeometryProvider* GetSurface() const;
	uint32_t GetSurfaceMeshIndex() const;
	/**
	 * @brief Returns how many bricks the surface passes through, as of the list paint goes by; 0 while there is none.
	 * With shellOnly, buried bricks aren't on the list and aren't counted.
	 */
	uint32_t GetSurfaceBrickCount() const;
	/**
	 * @brief Returns how many bricks the surface passes through were left off the list as buried (shellOnly); 0 while
	 * there is no list.
	 */
	uint32_t GetBuriedBrickCount() const;
	/**
	 * @brief Whether paint waits for the surface's list of bricks: it is being built, or is to be built once the
	 * geometry is loaded. PaintSegment queues segments meanwhile.
	 */
	bool IsSurfacePending() const;

	/**
	 * @brief Paints one segment, stamped with the pool's current time minus its age. Texels within a brush radius of
	 * the segment get paint that falls off with their distance to it. While no owner shows the paint (IsVisible), or
	 * while the surface's list of bricks is being built (IsSurfacePending), the segment is queued instead and painted
	 * once both are ready, with the age it has by then and its brush's settings then.
	 * @param p0 Start of the segment, in object space.
	 * @param p1 End of the segment; equal to p0 for a single impact.
	 * @param brush The brush. Paint that glows takes an entry in the pool's brush table; when all are taken by brushes
	 * whose paint still glows, the segment paints only the stain.
	 * @param age Seconds since the segment was painted: 0 for live paint, more when replaying older segments.
	 * Negative ages count as 0. Paint already dead at that age writes only the stain.
	 */
	BlueStdResult PaintSegment( const Vector3& p0, const Vector3& p1, Tr2PainterBrush* brush, double age );

	/**
	 * @brief Removes alive and stain paint inside an object-space box. Queued segments are painted first, after
	 * waiting for the surface's list of bricks if it is being built.
	 */
	void ClearRegion( const Vector3& boxMin, const Vector3& boxMax );

	/**
	 * @brief Removes all paint and frees all bricks. Queued segments are dropped.
	 */
	void Clear();

	/**
	 * @brief Samples both layers at an object-space position on the CPU, the way PainterSampleVolume does, with the
	 * alive layer at the pool's current time. For tests and debugging. Paints queued segments first, after waiting for
	 * the surface's list of bricks if it is being built. Evaluates the brush curves exactly, where shaders pick the
	 * nearest of CURVE_SAMPLES.
	 * @return (alive, stain)
	 */
	std::pair<Vector4, Vector4> Sample( const Vector3& position );

	/**
	 * @brief Tells the painter whether an owner shows its paint in a view: drawn, and big enough on screen that its
	 * shaders sample the paint. Owners call it from their visibility update, once per view; safe from any thread. The
	 * pool's Update takes the reports made since the Update before: when there were some and none said visible, the
	 * painter queues new segments until a report says visible again. A painter nobody reports on paints at once.
	 */
	void ReportVisibility( bool visible );

	/**
	 * @brief Returns whether segments are painted at once: false while the owners' reports, as of the pool's last
	 * Update, say no owner shows the paint.
	 */
	bool IsVisible() const;

	/**
	 * @brief Returns how many segments are queued until an owner shows the paint.
	 */
	uint32_t GetDeferredSegmentCount() const;

	/**
	 * @brief The fade owners give paint by the object's size on screen, which shaders multiply the paint by
	 * (PerObjectPS.PainterFade): 0 up to the low detail threshold, rising to 1 over a quarter of the way to the medium
	 * one, as space objects fade their SH lighting. Owners pass painter index 0 where it is 0, so shaders read nothing.
	 * @param pixelDiameter The object's estimated diameter on screen, in pixels.
	 */
	static float GetScreenFade( float pixelDiameter, float lowDetailThreshold, float mediumDetailThreshold );

	/**
	 * @brief Returns where this painter's header starts in the PainterData buffer, for the owner's per-object data.
	 * 0 when shaders have nothing to sample: no paint, or the pool hasn't uploaded the painter's table yet.
	 * Changes only in the pool's Update and in calls that change the layout.
	 */
	uint32_t GetBufferIndex() const;

	uint32_t GetBrickCount() const;
	uint32_t GetStainBrickCount() const;
	uint32_t GetAliveBrickCount() const;
	uint32_t GetCoarseBlockCount() const;

	/**
	 * @brief Adds the painter's debug renderer options, for an owner's GetDebugOptions:
	 * - Painter Bricks: the painter's box, and every brick holding paint, coloured by what it holds (blue stain, orange
	 *   glow, yellow both, grey where only the coarse corners are left of evicted stain), with a label giving the
	 *   texel, brick and page sizes and the counts.
	 * - Painter Texels: every texel holding paint, as a small cross in its glow colour while it glows, otherwise its
	 *   stain colour, dimmer where there is less of it.
	 * - Painter Surface: the bricks the surface passes through, which are all that can take paint (green).
	 */
	static void GetDebugOptions( std::set<std::string>& options );
	/**
	 * @brief Draws what the owner's enabled painter options ask for. Only bricks in view are drawn, nearest the camera
	 * first, at most MAX_DEBUG_BOXES boxes (painted and surface bricks share them) and MAX_DEBUG_TEXELS texels; the
	 * label says how many of those in view were drawn. Main thread.
	 * @param owner The object the options are set on.
	 * @param objectToWorld The transform the owner draws the painter's object space with.
	 */
	void RenderDebugInfo( ITr2DebugRenderer2& renderer, IRoot* owner, const Matrix& objectToWorld );

	// Interface for Tr2PainterPool

	/**
	 * @brief Takes the visibility reports made since the last call, takes a finished surface list (or starts one that
	 * queued segments wait for), and paints the queued segments when an owner shows the paint (or nobody reported)
	 * and the list is ready. The pool calls it for every painter before any UpdatePaint, so painting here, which can
	 * evict other painters' bricks, happens before any painter uploads its frame.
	 */
	void ApplyVisibility();
	/**
	 * @brief Retires alive bricks that died by the given time, sets the painter's clock to it, and uploads what
	 * changed.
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
	 * @brief Drops a brick's stain after the pool took its slot. The pool frees the slot.
	 */
	void OnStainSlotEvicted( uint32_t brickKey );
	/**
	 * @brief Drops a brick's alive state after the pool took its slot. The pool frees the slot.
	 */
	void OnAliveSlotEvicted( uint32_t brickKey );

private:
	using StainTexels = std::array<uint32_t, Tr2PainterLayout::BRICK_TEXEL_COUNT>;
	using AliveTexels = std::array<uint32_t, Tr2PainterLayout::BRICK_TEXEL_COUNT>;

	struct Brick
	{
		// RGBA8 stain texels; null when the brick holds no stain
		std::unique_ptr<StainTexels> stain;
		// Packed alive state (death ticks << 8 | brush table entry); null when nothing in the brick is alive
		std::unique_ptr<AliveTexels> alive;
		uint32_t stainSlot = Tr2PainterLayout::NO_SLOT;
		uint32_t aliveSlot = Tr2PainterLayout::NO_SLOT;
		bool stainDirty = false;
		bool aliveDirty = false;
	};

	struct Layout
	{
		bool valid = false;
		// Origin (boundsMin) in object units
		Vector3 origin = Vector3( 0.0f, 0.0f, 0.0f );
		// Texel size in object units
		float texel = 1.0f;
		// Brick grid dimensions: top-level dimensions times PAGE_BRICKS
		uint32_t bricks[3] = { 0, 0, 0 };
		// Top-level table dimensions
		uint32_t top[3] = { 0, 0, 0 };

		uint32_t TopIndex( uint32_t bx, uint32_t by, uint32_t bz ) const
		{
			using Tr2PainterLayout::PAGE_BRICKS;
			return bx / PAGE_BRICKS + top[0] * ( by / PAGE_BRICKS + top[1] * ( bz / PAGE_BRICKS ) );
		}
	};

	// A segment PaintSegment queued while no owner showed the paint
	struct DeferredSegment
	{
		Vector3 p0;
		Vector3 p1;
		Tr2PainterBrushPtr brush;
		// Pool time the segment was painted at
		double birth;
	};

	// A bit per brick of one page, by page-local index
	using PageBits = std::array<uint64_t, Tr2PainterLayout::PAGE_ENTRY_COUNT / 64>;

	/**
	 * @brief A list of surface bricks built away from the main thread: what it is built from, copied when it starts,
	 * and the list. The painter and the worker share it, so either can let go first.
	 */
	struct SurfaceBuild
	{
		Layout layout;
		float metresPerUnit = 1.0f;
		// Metres
		float margin = 0.0f;
		bool shellOnly = true;
		// Object-space triangles, three corners each
		std::vector<Vector3> triangles;

		// The list: bricks by top-level entry
		std::unordered_map<uint32_t, PageBits> bricks;
		uint32_t brickCount = 0;
		uint32_t buriedCount = 0;

		// The painter no longer wants it: its surface, layout or settings changed, or it was destroyed
		std::atomic<bool> cancelled{ false };

		/**
		 * @brief Takes the build for the calling thread to run; false when another thread already took it.
		 */
		bool Claim();
		/**
		 * @brief Marks the build done, by the thread that ran it, and wakes threads waiting for it.
		 */
		void Finish();
		/**
		 * @brief Blocks until the thread that took the build has finished it.
		 */
		void Wait();
		bool IsDone() const;

	private:
		std::atomic<bool> m_claimed{ false };
		std::atomic<bool> m_done{ false };
		std::mutex m_mutex;
		std::condition_variable m_finished;
	};

	// The coarse stain of one page: its brick corners' stain, in one of the pool's coarse blocks
	struct CoarseBlock
	{
		uint32_t block = Tr2PainterLayout::NO_SLOT;
		std::array<uint32_t, Tr2PainterLayout::COARSE_BLOCK_WORDS> corners{};
		// Bricks whose stain was evicted, so the corners are all that's left of it
		PageBits evicted{};
		bool dirty = true;
	};

	/**
	 * @brief Paints a segment (validated by PaintSegment) born at the given pool time.
	 */
	void PaintNow( const Vector3& p0, const Vector3& p1, Tr2PainterBrush* brush, double birth );

	/**
	 * @brief Starts building the surface's list of bricks when it is stale and the geometry is loaded: copies the
	 * triangles (main thread: reading geometry maps its buffers) and hands the build to the background worker, or,
	 * with synchronousSurface, builds and takes it at once.
	 */
	void StartSurfaceBuild();
	/**
	 * @brief Starts a build that is due, and takes a finished one.
	 * @param wait Wait for a running build (running it here if the worker hasn't started it).
	 * @return IsSurfacePending: whether paint still waits for the list.
	 */
	bool UpdateSurfaceBuild( bool wait );
	/**
	 * @brief Takes the finished build's list, and frees the bricks it leaves off.
	 */
	void ApplySurfaceBuild();
	/**
	 * @brief Drops a running build: its result is no longer wanted.
	 */
	void CancelSurfaceBuild();
	/**
	 * @brief The list needs building again (the geometry, margin or shellOnly changed): drops a running build, and the
	 * next paint starts a new one.
	 */
	void MarkSurfaceStale();
	/**
	 * @brief The background worker's job: builds the list. The context is a heap-allocated shared_ptr to the build.
	 */
	static void RunSurfaceBuild( void* context );
	/**
	 * @brief Builds the list from the build's triangles, on any thread: marks the bricks they pass through, then, with
	 * shellOnly, drops the buried ones. Stops early when the build is cancelled.
	 */
	static void BuildSurfaceList( SurfaceBuild& build );
	/**
	 * @brief Marks the bricks a triangle (object units) passes through or comes within the margin of.
	 * @param walls When not null, also marks there the bricks the triangle itself passes through, margin aside.
	 */
	static void MarkSurfaceTriangle( SurfaceBuild& build, const Vector3& a, const Vector3& b, const Vector3& c,
									 std::unordered_map<uint32_t, PageBits>* walls );
	/**
	 * @brief Takes buried bricks off the list: those not within SHELL_REACH bricks (plus the margin) of the outside, the
	 * bricks that can be reached from beyond the painter's box without passing through a wall brick.
	 * @param walls The bricks the surface passes through, margin aside.
	 */
	static void DropBuriedBricks( SurfaceBuild& build, const std::unordered_map<uint32_t, PageBits>& walls );
	/**
	 * @brief Whether paint may go into a brick: the surface passes through it, or there is no list of where it does.
	 */
	bool IsSurfaceBrick( uint32_t bx, uint32_t by, uint32_t bz ) const;
	/**
	 * @brief Drops the list of bricks; the next paint builds it again if there is a surface.
	 */
	void ForgetSurface();
	bool HasSurface() const;

	/**
	 * @brief Returns the coarse block of a top-level entry, taking one from the pool when the painter keeps coarse
	 * stain and the entry has none. Null when it doesn't keep coarse stain or the pool has no free block.
	 */
	CoarseBlock* AcquireCoarseBlock( uint32_t top );
	CoarseBlock* FindCoarseBlock( uint32_t top );
	const CoarseBlock* FindCoarseBlock( uint32_t top ) const;
	/**
	 * @brief Copies a brick's corner texels into its page's coarse block.
	 */
	void WriteCoarseCorners( uint32_t key, const Brick& brick );
	/**
	 * @brief Fills a new stain brick whose stain was evicted from its page's coarse block: its corners, trilinearly
	 * between them. Other new bricks start empty: their corners only hold what neighbours painted on the faces they
	 * share, which the brick's own paint writes too.
	 */
	void FillFromCoarse( uint32_t key, StainTexels& texels );
	/**
	 * @brief Takes coarse stain for every brick that has stain, after coarseStain was turned on.
	 */
	void CoarsenStain();
	/**
	 * @brief Gives a top-level entry's coarse block back to the pool, and its page when nothing else holds it.
	 */
	void ReleaseCoarseBlock( uint32_t top );
	/**
	 * @brief Gives every coarse block back to the pool.
	 */
	void ReleaseCoarseBlocks();
	/**
	 * @brief The stain a coarse block gives at a position in a brick, trilinearly between the brick's corners.
	 */
	Vector4 SampleCoarse( const CoarseBlock& coarse, uint32_t key, const float local[3] ) const;
	/**
	 * @brief Paints the queued segments, oldest first, and empties the queue.
	 */
	void PaintDeferred();

	void RegisterWithPool();
	void RebuildLayout();
	void ReleaseBrick( uint32_t key );
	void RemoveBrickIfEmpty( uint32_t key );
	void UpdatePageEntry( uint32_t key, const Brick& brick );
	bool AcquireBrick( uint32_t key );
	void FreeStain( Brick& brick );
	void FreeAlive( Brick& brick );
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
	 * @brief Packs a death time in ticks since the epoch, rounded up to a whole tick, with a brush table entry.
	 */
	uint32_t ToState( float deathTicks, uint32_t brush ) const;

	uint32_t BrickKey( uint32_t bx, uint32_t by, uint32_t bz ) const;
	void BrickCoord( uint32_t key, uint32_t& bx, uint32_t& by, uint32_t& bz ) const;
	uint32_t TopIndex( uint32_t key ) const;
	uint32_t TopIndex( uint32_t bx, uint32_t by, uint32_t bz ) const;
	uint32_t PageLocalIndex( uint32_t key ) const;
	/**
	 * @brief The page a top-level table entry points at; NO_SLOT for none.
	 */
	uint32_t TopPage( uint32_t top ) const;

	Vector4 EvaluateAliveTexel( uint32_t state, float nowTicks ) const;
	Vector4 GetStainTexel( uint32_t key, uint32_t texel ) const;
	Vector4 GetAliveTexel( uint32_t key, uint32_t texel, float nowTicks ) const;

	/**
	 * @brief The painter's clock as the header holds it: ticks since the epoch, as a float.
	 */
	uint32_t ClockBits( double now ) const;
	/**
	 * @brief Takes a range of the pool's table region for the header and top table, once the painter holds paint.
	 */
	void AcquireTable();
	void ReleaseTable();
	/**
	 * @brief Uploads the whole table: header (with the clock at the given time) and top table.
	 */
	void UploadTable( double now );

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

	Layout m_layout;

	std::unordered_map<uint32_t, Brick> m_bricks;
	// Top-level table: page index + 1 in the low TOP_PAGE_BITS bits, coarse block + 1 above them; 0 = no page
	std::vector<uint32_t> m_topTable;

	// The geometry whose surface paint is kept on; null for none
	Tr2GeometryProviderPtr m_surfaceGeometry;
	uint32_t m_surfaceMeshIndex = 0;
	// Or the surface's triangles, three corners each (SetSurfaceTriangles)
	std::vector<Vector3> m_surfaceTriangles;
	// Bricks the surface passes through, by top-level entry; only used while m_surfaceKnown
	std::unordered_map<uint32_t, PageBits> m_surfaceBricks;
	uint32_t m_surfaceBrickCount = 0;
	// Bricks the surface passes through that were left off the list as buried
	uint32_t m_buriedBrickCount = 0;
	bool m_surfaceKnown = false;
	// The geometry, margin or layout changed since the list was built
	bool m_surfaceStale = false;
	// The last try to start a build read no triangles: paint goes by the list there is (or anywhere) until one does
	bool m_surfaceUnreadable = false;
	// The list being built; null when none is
	std::shared_ptr<SurfaceBuild> m_surfaceBuild;

	// Coarse stain by top-level entry
	std::unordered_map<uint32_t, CoarseBlock> m_coarse;
	// The pool had no free coarse block; logged once until one is taken
	bool m_coarseFailed = false;
	// The whole table (header and top table) needs uploading
	bool m_topDirty = false;
	// Range of the pool's table region holding the header and top table; NO_SLOT when none
	uint32_t m_tableOffset = Tr2PainterLayout::NO_SLOT;
	// Size of that range in words
	uint32_t m_tableWords = 0;
	// The table is on the GPU at m_tableOffset
	bool m_tableUploaded = false;
	// The table region had no room; logged once until a table is acquired
	bool m_tableFailed = false;

	// Bricks with alive state, checked for death every frame; sorted unless a brick was added since the last check
	std::vector<uint32_t> m_liveBricks;
	bool m_liveBricksSorted = true;
	// Bricks whose stain changed since the last upload
	std::vector<uint32_t> m_dirtyStain;
	// Bricks whose alive state changed since the last upload
	std::vector<uint32_t> m_dirtyAlive;
	// Time that alive death ticks count from; valid while any brick is alive
	double m_epoch = 0.0;
	bool m_epochValid = false;

	uint32_t m_stainBrickCount = 0;
	uint32_t m_aliveBrickCount = 0;
	bool m_registered = false;

	// Segments painted while no owner showed the paint, oldest first
	std::deque<DeferredSegment> m_deferred;
	// Owners reported visibility since the pool's last Update, and one of them said visible. Set from any thread.
	std::atomic<bool> m_visibilityReported{ false };
	std::atomic<bool> m_reportedVisible{ false };
	// Segments are painted at once; as of the pool's last Update
	bool m_visible = true;
};

TYPEDEF_BLUECLASS( Tr2Painter );
