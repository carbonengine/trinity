// Copyright © 2026 CCP ehf.

#pragma once

#include "Tr2PainterLayout.h"

#include <atomic>
#include <vector>

/**
 * @brief The bricks of a painter's grid that its surface passes through: the only bricks shaders sample paint in.
 */
struct Tr2PainterSurfaceList
{
	Tr2PainterBrickSet bricks;
	uint32_t brickCount = 0;
	// Bricks the surface passes through that were left off as buried (shellOnly)
	uint32_t buriedCount = 0;
};

/**
 * @brief Builds a surface list from triangles, on any thread: marks the bricks each triangle passes through or comes
 * within the margin of, then, with shellOnly, takes the buried ones off: those not within a couple of bricks (plus the
 * margin) of the outside, the bricks reachable from beyond the grid's box without passing through a brick a triangle
 * itself passes through.
 * @param grid The painter's grid; valid.
 * @param triangles Object-space triangles, three corners each.
 * @param marginUnits Object units off the surface that bricks still count as on it; not negative.
 * @param cancelled Checked every few thousand triangles and pages; once set, the build stops early and its list is
 * meaningless.
 */
Tr2PainterSurfaceList BuildPainterSurfaceList( const Tr2PainterGrid& grid,
											   const std::vector<Vector3>& triangles,
											   float marginUnits,
											   bool shellOnly,
											   const std::atomic<bool>& cancelled );
