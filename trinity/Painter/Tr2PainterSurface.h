// Copyright © 2026 CCP ehf.

#pragma once

#include "Tr2PainterSurfaceList.h"

#include <memory>
#include <optional>

BLUE_DECLARE( Tr2GeometryProvider );
class Tr2BackgroundJob;

/**
 * @brief Where a painter's surface lies in its brick grid: the geometry (or triangles) it comes from, and the list of
 * bricks it passes through, which decides where paint may go. The list is built on the background worker from a copy
 * of the triangles; the painter queues paint while it is pending. Main thread only.
 */
class Tr2PainterSurface : public IBlueAsyncResNotifyTarget
{
public:
	enum class State
	{
		// No geometry or triangles: no list, paint goes anywhere
		NONE,
		// The list is to be built (again) at the next paint that finds the geometry loaded; paint waits for it. The last
		// list, if any, stays until then.
		STALE,
		// The last try to build read no triangles (the geometry's buffers can't be read yet): there is no list, paint
		// goes anywhere, and the next paint tries again
		UNREADABLE,
		// The list is being built; paint waits for it
		BUILDING,
		// The list matches the surface
		READY,
	};

	// How a build goes, from the painter's attributes
	struct Settings
	{
		// Object units off the surface that bricks still count as on it; not negative
		float marginUnits = 0.0f;
		bool shellOnly = true;
		// Build on the calling thread instead of the background worker
		bool synchronous = false;
	};

	/**
	 * @param grid The painter's grid, which lists are built for; it outlives the surface.
	 */
	explicit Tr2PainterSurface( const Tr2PainterGrid& grid );
	~Tr2PainterSurface();

	Tr2PainterSurface( const Tr2PainterSurface& ) = delete;
	Tr2PainterSurface& operator=( const Tr2PainterSurface& ) = delete;

	/**
	 * @brief Sets the geometry whose mesh is the surface; null for none. Replaces triangles, and drops the list.
	 */
	void SetGeometry( Tr2GeometryProvider* geometry, uint32_t meshIndex );
	/**
	 * @brief Sets the surface as object-space triangles, three corners each. Replaces the geometry, and drops the list.
	 */
	void SetTriangles( std::vector<Vector3> corners );

	/**
	 * @brief The list no longer matches (the settings changed, or the geometry was rebuilt): drops a running build, and
	 * the next paint builds it again. Paint goes by the old list until then.
	 */
	void MarkStale();
	/**
	 * @brief Drops the list, as for a new grid; the next paint builds it again.
	 */
	void Forget();

	/**
	 * @brief Starts a build that is due, waits for a running one, and takes a finished one.
	 * @param start Start a build when the list is stale and the geometry loaded. Builds start on paint only, so a
	 * painter nobody paints on reads no geometry.
	 * @param wait Wait for a running build, running it here if the worker hasn't started it.
	 * @return Whether a new list was taken: the painter frees the bricks it leaves off.
	 */
	bool Update( const Settings& settings, bool start, bool wait );

	/**
	 * @brief Whether paint waits for the list: it is being built, or is to be built once the geometry is loaded.
	 */
	bool IsPending() const;
	/**
	 * @brief Whether paint may go into a brick: the surface passes through it, or there is no list.
	 */
	bool Allows( uint32_t bx, uint32_t by, uint32_t bz ) const;

	State GetState() const;
	/**
	 * @brief The list paint goes by; null for none.
	 */
	const Tr2PainterSurfaceList* GetList() const;
	Tr2GeometryProvider* GetGeometry() const;
	uint32_t GetMeshIndex() const;

	// IBlueAsyncResNotifyTarget, for the geometry
	void ReleaseCachedData( BlueAsyncRes* resource ) override;
	void RebuildCachedData( BlueAsyncRes* resource ) override;

private:
	// What a build works on, copied when it starts, and what it makes. The surface and the worker share it.
	struct Build;

	void SetSource( Tr2GeometryProvider* geometry, uint32_t meshIndex, std::vector<Vector3> triangles );
	void StartBuild( const Settings& settings );
	void CancelBuild();
	bool HasSource() const;

	const Tr2PainterGrid& m_grid;
	// The geometry whose mesh is the surface; or, when null, the triangles, three corners each
	Tr2GeometryProviderPtr m_geometry;
	uint32_t m_meshIndex = 0;
	std::vector<Vector3> m_triangles;

	State m_state = State::NONE;
	std::optional<Tr2PainterSurfaceList> m_list;
	// While BUILDING
	std::shared_ptr<Build> m_build;
	std::shared_ptr<Tr2BackgroundJob> m_job;
};
