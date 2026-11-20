// Copyright © 2026 CCP ehf.

#pragma once

#include "Tr2PainterBrush.h"
#include "Tr2PainterPool.h"

#include <atomic>
#include <deque>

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
 */
class Tr2Painter : public INotify,
				   public IInitialize
{
public:
	EXPOSE_TO_BLUE();

	// Most segments a painter queues while no owner shows its paint; past it the oldest is painted at once
	static constexpr uint32_t MAX_DEFERRED_SEGMENTS = 1024;

	Tr2Painter( IRoot* lockobj = nullptr );
	~Tr2Painter();

	bool OnModified( Be::Var* value ) override;
	bool Initialize() override;

	/**
	 * @brief Paints one segment, stamped with the pool's current time minus its age. Texels within a brush radius of
	 * the segment get paint that falls off with their distance to it. While no owner shows the paint (IsVisible), the
	 * segment is queued instead and painted once one does, with the age it has by then and its brush's settings then.
	 * @param p0 Start of the segment, in object space.
	 * @param p1 End of the segment; equal to p0 for a single impact.
	 * @param brush The brush. Paint that glows takes an entry in the pool's brush table; when all are taken by brushes
	 * whose paint still glows, the segment paints only the stain.
	 * @param age Seconds since the segment was painted: 0 for live paint, more when replaying older segments.
	 * Negative ages count as 0. Paint already dead at that age writes only the stain.
	 */
	BlueStdResult PaintSegment( const Vector3& p0, const Vector3& p1, Tr2PainterBrush* brush, double age );

	/**
	 * @brief Removes alive and stain paint inside an object-space box. Queued segments are painted first.
	 */
	void ClearRegion( const Vector3& boxMin, const Vector3& boxMax );

	/**
	 * @brief Removes all paint and frees all bricks. Queued segments are dropped.
	 */
	void Clear();

	/**
	 * @brief Samples both layers at an object-space position on the CPU, the way PainterSampleVolume does, with the
	 * alive layer at the pool's current time. For tests and debugging. Paints queued segments first. Evaluates the
	 * brush curves exactly, where shaders pick the nearest of CURVE_SAMPLES.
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

	// Interface for Tr2PainterPool

	/**
	 * @brief Takes the visibility reports made since the last call, and paints the queued segments when an owner
	 * shows the paint (or nobody reported). The pool calls it for every painter before any UpdatePaint, so painting
	 * here, which can evict other painters' bricks, happens before any painter uploads its frame.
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
		double origin[3] = { 0, 0, 0 };
		// Texel size in object units
		double texel = 1.0;
		// Brick grid dimensions: top-level dimensions times PAGE_BRICKS
		uint32_t bricks[3] = { 0, 0, 0 };
		// Top-level table dimensions
		uint32_t top[3] = { 0, 0, 0 };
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

	/**
	 * @brief Paints a segment (validated by PaintSegment) born at the given pool time.
	 */
	void PaintNow( const Vector3& p0, const Vector3& p1, Tr2PainterBrush* brush, double birth );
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
	double ToSeconds( uint32_t state ) const;
	void RebaseEpoch( double earlierEpoch );
	uint32_t ToState( double death, uint32_t brush ) const;

	uint32_t BrickKey( uint32_t bx, uint32_t by, uint32_t bz ) const;
	void BrickCoord( uint32_t key, uint32_t& bx, uint32_t& by, uint32_t& bz ) const;
	uint32_t TopIndex( uint32_t key ) const;
	uint32_t PageLocalIndex( uint32_t key ) const;

	Vector4 EvaluateAliveTexel( uint32_t state, double now ) const;
	Vector4 GetStainTexel( uint32_t key, uint32_t texel ) const;
	Vector4 GetAliveTexel( uint32_t key, uint32_t texel, double now ) const;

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

	Layout m_layout;

	std::unordered_map<uint32_t, Brick> m_bricks;
	// Top-level table: page index + 1 per entry, 0 = no page
	std::vector<uint32_t> m_topTable;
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
