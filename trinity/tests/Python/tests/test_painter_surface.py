import time
import unittest

import trinity

from ._painter import TupleAlmostEqual, make_brush, make_painter, plane_triangles, point


class TestPainterSurface(TupleAlmostEqual, unittest.TestCase):
    """With a surface, paint goes only into bricks it passes through: shaders sample nowhere else."""

    def setUp(self):
        self.pool = trinity.GetPainterPool()
        self.pool.Update(100.0)
        self.brush = make_brush()

    def stain(self, painter, position):
        return painter.Sample(position)[1]

    def test_noSurfaceByDefault(self):
        painter = make_painter()
        self.assertIsNone(painter.surface)
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertEqual(painter.surfaceBrickCount, 0)
        # The stain reaches across z = 21, the face between two layers of bricks: both hold it
        self.assertEqual(painter.stainBrickCount, 8)

    def test_paintGoesOnlyIntoBricksTheSurfacePassesThrough(self):
        free = make_painter()
        free.PaintSegment(point(20, 20), point(20, 20), self.brush)
        painter = make_painter()
        painter.SetSurfaceTriangles(plane_triangles())
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        # The plane z = 20 lies inside one layer of bricks (z 14 to 21): 10 x 10 of them cover the bounds' 64 units
        self.assertEqual(painter.surfaceBrickCount, 100)
        self.assertEqual(painter.stainBrickCount, 4)
        # On the surface the paint is the same; off it, in the bricks it doesn't pass through, there is none
        for position in (point(20, 20), point(22, 20), point(20, 18.5), point(20, 20, 19)):
            self.assertAlmostEqual(self.stain(painter, position), self.stain(free, position), delta=1e-6, msg=str(position))
        self.assertAlmostEqual(self.stain(free, point(20, 20, 22))[0], 1 / 3.0, delta=0.01)
        self.assertAlmostEqual(self.stain(painter, point(20, 20, 22))[0], 0.0, delta=1e-6)

    def test_surfaceOnABrickFaceKeepsBothBricks(self):
        painter = make_painter()
        painter.SetSurfaceTriangles(plane_triangles(21.0))
        painter.PaintSegment(point(20, 20, 21), point(20, 20, 21), self.brush)
        self.assertEqual(painter.surfaceBrickCount, 200)
        self.assertEqual(painter.stainBrickCount, 8)

    def test_marginWidensTheSurface(self):
        painter = make_painter()
        painter.SetSurfaceTriangles(plane_triangles())
        painter.surfaceMargin = 2.0
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        # z 18 to 22 reaches into the layer above z = 21
        self.assertEqual(painter.surfaceBrickCount, 200)
        self.assertEqual(painter.stainBrickCount, 8)

    def test_slantedSurfaceMarksOnlyBricksItCrosses(self):
        free = make_painter()
        painter = make_painter()
        # The plane z = x
        painter.SetSurfaceTriangles([(0.0, 0.0, 0.0), (63.0, 0.0, 63.0), (63.0, 63.0, 63.0),
                                     (0.0, 0.0, 0.0), (63.0, 63.0, 63.0), (0.0, 63.0, 0.0)])
        # Reaching 10 units: bricks 2 to 5 on each axis, of which the plane passes through at most 3 a column
        brush = make_brush(stainRadius=10.0, aliveRadius=0.0)
        for p in (painter, free):
            p.PaintSegment((30.0, 30.0, 30.0), (30.0, 30.0, 30.0), brush)
        # At most three bricks a column of the 10 x 10, where the triangles' box holds 1000
        self.assertGreater(painter.surfaceBrickCount, 200)
        self.assertLessEqual(painter.surfaceBrickCount, 300)
        self.assertLessEqual(painter.stainBrickCount, 4 * 10)
        self.assertLess(painter.stainBrickCount, free.stainBrickCount)
        for offset in (-5.0, 0.0, 1.0, 2.0, 5.0):
            position = (30.0 + offset, 30.0, 30.0 + offset)
            self.assertAlmostEqual(self.stain(painter, position), self.stain(free, position), delta=1e-6, msg=str(position))

    def test_newSurfaceFreesBricksOffItAtTheNextPaint(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertEqual(painter.stainBrickCount, 8)
        painter.SetSurfaceTriangles(plane_triangles())
        # Built at the next paint, which frees what lies off the surface
        self.assertEqual(painter.surfaceBrickCount, 0)
        painter.PaintSegment(point(40, 40), point(40, 40), self.brush)
        self.assertEqual(painter.surfaceBrickCount, 100)
        self.assertEqual(painter.stainBrickCount, 8)
        self.assertGreater(self.stain(painter, point(20, 20))[0], 0.9)
        self.assertAlmostEqual(self.stain(painter, point(20, 20, 22))[0], 0.0, delta=1e-6)
        # Moving the surface up a layer frees what the old one kept
        painter.SetSurfaceTriangles(plane_triangles(25.0))
        painter.PaintSegment(point(10, 10, 25), point(10, 10, 25), self.brush)
        self.assertAlmostEqual(self.stain(painter, point(20, 20))[0], 0.0, delta=1e-6)
        self.assertGreater(self.stain(painter, point(10, 10, 25))[0], 0.9)

    def test_clearingTheSurfacePaintsEverywhereAgain(self):
        painter = make_painter()
        painter.SetSurfaceTriangles(plane_triangles())
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertEqual(painter.stainBrickCount, 4)
        painter.SetSurface(None, 0)
        painter.Clear()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertEqual(painter.surfaceBrickCount, 0)
        self.assertEqual(painter.stainBrickCount, 8)
        # No triangles is no surface either
        painter.SetSurfaceTriangles(plane_triangles())
        painter.SetSurfaceTriangles([])
        painter.Clear()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertEqual(painter.stainBrickCount, 8)

    def test_trianglesNeedThreeCorners(self):
        painter = make_painter()
        with self.assertRaises(ValueError):
            painter.SetSurfaceTriangles(plane_triangles()[:4])

    def test_newLayoutBuildsTheListAgain(self):
        painter = make_painter()
        painter.SetSurfaceTriangles(plane_triangles())
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertEqual(painter.surfaceBrickCount, 100)
        painter.texelSize = 0.5
        self.assertEqual(painter.surfaceBrickCount, 0)
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        # Bricks span 3.5 units: 19 a side cover 64, and z = 20 lies inside one layer
        self.assertEqual(painter.surfaceBrickCount, 19 * 19)


# A hull, the cube HULL_MIN to HULL_MAX on every axis, with a cube inside it. Bricks span 7 units: the hull's faces lie in
# brick layers 1 and 13, so it passes through 13^3 - 11^3 bricks, and the inner cube's in layers 6 and 7, 5 bricks in.
HULL_MIN = 10.0
HULL_MAX = 95.0
INNER_MIN = 45.0
INNER_MAX = 55.0
HULL_BRICKS = 13 ** 3 - 11 ** 3
INNER_BRICKS = 2 ** 3
# A hole through the hull's face x = HULL_MIN, in y and z: bricks 2 and 3 (14 to 28) lie inside it, so it opens the hull
WIDE_HOLE = (13.5, 28.5)
# One that lies inside brick 4 (28 to 35): the face still passes through every brick
NARROW_HOLE = (30.0, 32.0)


def rectangle_triangles(axis, value, u, v):
    """Two triangles covering a rectangle where an axis has a value, spanning u and v on the other two axes in order."""
    others = [a for a in range(3) if a != axis]

    def corner(a, b):
        p = [0.0, 0.0, 0.0]
        p[axis] = float(value)
        p[others[0]] = float(a)
        p[others[1]] = float(b)
        return tuple(p)

    c00, c10, c11, c01 = corner(u[0], v[0]), corner(u[1], v[0]), corner(u[1], v[1]), corner(u[0], v[1])
    return [c00, c10, c11, c00, c11, c01]


def cube_triangles(lo, hi, hole=None):
    """The closed cube lo to hi on every axis, or with a square hole (h0, h1) in y and z through its face x = lo."""
    triangles = []
    for axis in range(3):
        for value in (lo, hi):
            if axis == 0 and value == lo and hole is not None:
                h0, h1 = hole
                triangles += rectangle_triangles(0, lo, (lo, h0), (lo, hi))
                triangles += rectangle_triangles(0, lo, (h1, hi), (lo, hi))
                triangles += rectangle_triangles(0, lo, (h0, h1), (lo, h0))
                triangles += rectangle_triangles(0, lo, (h0, h1), (h1, hi))
            else:
                triangles += rectangle_triangles(axis, value, (lo, hi), (lo, hi))
    return triangles


def make_hull_painter(hole=None):
    painter = make_painter()
    # 15 bricks a side, so 16 in the grid: open bricks all round the hull
    painter.boundsMax = (98.0, 98.0, 98.0)
    painter.SetSurfaceTriangles(cube_triangles(HULL_MIN, HULL_MAX, hole) + cube_triangles(INNER_MIN, INNER_MAX))
    return painter


# Points on the inner cube's face x = INNER_MIN and on the hull's face x = HULL_MIN, away from the hole
INNER_POINT = (INNER_MIN, 50.0, 50.0)
HULL_POINT = (HULL_MIN, 50.0, 50.0)


class TestPainterShell(TupleAlmostEqual, unittest.TestCase):
    """With shellOnly, bricks of the surface sealed off from beyond the box take no paint: nothing can hit them."""

    def setUp(self):
        self.pool = trinity.GetPainterPool()
        self.pool.Update(100.0)
        self.brush = make_brush()

    def stain(self, painter, position):
        return painter.Sample(position)[1]

    def paint(self, painter, position):
        painter.PaintSegment(position, position, self.brush)

    def test_onByDefault(self):
        painter = make_painter()
        self.assertTrue(painter.shellOnly)
        self.assertEqual(painter.buriedBrickCount, 0)

    def test_openSurfaceHasNothingBuried(self):
        painter = make_painter()
        painter.SetSurfaceTriangles(plane_triangles())
        self.paint(painter, point(20, 20))
        self.assertEqual(painter.surfaceBrickCount, 100)
        self.assertEqual(painter.buriedBrickCount, 0)

    def test_geometryInsideAClosedHullIsBuried(self):
        painter = make_hull_painter()
        self.paint(painter, INNER_POINT)
        self.assertEqual(painter.surfaceBrickCount, HULL_BRICKS)
        self.assertEqual(painter.buriedBrickCount, INNER_BRICKS)
        self.assertEqual(painter.stainBrickCount, 0)
        self.assertAlmostEqual(self.stain(painter, INNER_POINT)[0], 0.0, delta=1e-6)
        # The hull itself takes paint
        self.paint(painter, HULL_POINT)
        self.assertGreater(painter.stainBrickCount, 0)
        self.assertGreater(self.stain(painter, HULL_POINT)[0], 0.9)

    def test_shellOnlyOffKeepsEveryBrick(self):
        painter = make_hull_painter()
        painter.shellOnly = False
        self.paint(painter, INNER_POINT)
        self.assertEqual(painter.surfaceBrickCount, HULL_BRICKS + INNER_BRICKS)
        self.assertEqual(painter.buriedBrickCount, 0)
        self.assertGreater(self.stain(painter, INNER_POINT)[0], 0.9)
        # Turning it on rebuilds the list at the next paint, which frees the buried bricks' paint
        painter.shellOnly = True
        self.paint(painter, HULL_POINT)
        self.assertEqual(painter.surfaceBrickCount, HULL_BRICKS)
        self.assertEqual(painter.buriedBrickCount, INNER_BRICKS)
        self.assertAlmostEqual(self.stain(painter, INNER_POINT)[0], 0.0, delta=1e-6)
        self.assertGreater(self.stain(painter, HULL_POINT)[0], 0.9)

    def test_holeWiderThanABrickLetsTheOutsideIn(self):
        painter = make_hull_painter(WIDE_HOLE)
        self.paint(painter, INNER_POINT)
        # The hole leaves 2 x 2 bricks of the face's layer open
        self.assertEqual(painter.surfaceBrickCount, HULL_BRICKS - 4 + INNER_BRICKS)
        self.assertEqual(painter.buriedBrickCount, 0)
        self.assertGreater(self.stain(painter, INNER_POINT)[0], 0.9)

    def test_crackNarrowerThanABrickStaysSealed(self):
        painter = make_hull_painter(NARROW_HOLE)
        self.paint(painter, INNER_POINT)
        self.assertEqual(painter.surfaceBrickCount, HULL_BRICKS)
        self.assertEqual(painter.buriedBrickCount, INNER_BRICKS)

    def test_marginDoesntSealHoles(self):
        # A 3 unit margin takes the face's bricks either side of the hole onto the list, but only the triangles
        # themselves wall the outside off
        painter = make_hull_painter(WIDE_HOLE)
        painter.surfaceMargin = 3.0
        self.paint(painter, INNER_POINT)
        self.assertEqual(painter.buriedBrickCount, 0)
        self.assertGreater(self.stain(painter, INNER_POINT)[0], 0.9)

    def test_marginKeepsBricksDeeperIn(self):
        # A point on an inner cube in brick (4, 4, 4), 4 bricks from the open ones beyond the hull: buried, until a
        # margin of 2 bricks keeps what lies within 2 + 2 of them
        painter = make_painter()
        painter.boundsMax = (98.0, 98.0, 98.0)
        painter.SetSurfaceTriangles(cube_triangles(HULL_MIN, HULL_MAX) + cube_triangles(30.0, 40.0))
        position = (30.0, 33.0, 33.0)
        self.paint(painter, position)
        self.assertGreater(painter.buriedBrickCount, 0)
        self.assertAlmostEqual(self.stain(painter, position)[0], 0.0, delta=1e-6)
        painter.surfaceMargin = 14.0
        self.paint(painter, position)
        self.assertGreater(self.stain(painter, position)[0], 0.9)


def wait_for_surface(pool, painter, seconds=10.0):
    """Runs pool Updates, as frames would, until the painter's surface list is built on the worker and taken."""
    deadline = time.time() + seconds
    while painter.surfacePending:
        if time.time() > deadline:
            raise AssertionError("the surface list wasn't ready within %g s" % seconds)
        time.sleep(0.001)
        pool.Update(100.0)


class TestPainterSurfaceBuild(TupleAlmostEqual, unittest.TestCase):
    """Without synchronousSurface the list is built on the background worker, and paint waits for it."""

    def setUp(self):
        self.pool = trinity.GetPainterPool()
        self.pool.Update(100.0)
        self.brush = make_brush()

    def stain(self, painter, position):
        return painter.Sample(position)[1]

    def make(self, triangles):
        painter = make_painter()
        painter.synchronousSurface = False
        painter.SetSurfaceTriangles(triangles)
        return painter

    def test_offByDefault(self):
        painter = trinity.Tr2Painter()
        self.assertFalse(painter.synchronousSurface)
        self.assertFalse(painter.surfacePending)

    def test_paintWaitsForTheList(self):
        painter = self.make(plane_triangles())
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertTrue(painter.surfacePending)
        self.assertEqual(painter.deferredSegmentCount, 1)
        self.assertEqual(painter.stainBrickCount, 0)
        wait_for_surface(self.pool, painter)
        # Painted once the list was ready, so only into the bricks the surface passes through
        self.assertEqual(painter.deferredSegmentCount, 0)
        self.assertEqual(painter.surfaceBrickCount, 100)
        self.assertEqual(painter.stainBrickCount, 4)
        # From then on paint goes on at once
        painter.PaintSegment(point(40, 40), point(40, 40), self.brush)
        self.assertEqual(painter.deferredSegmentCount, 0)
        self.assertEqual(painter.stainBrickCount, 8)

    def test_sampleWaitsForTheList(self):
        painter = self.make(plane_triangles())
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertGreater(self.stain(painter, point(20, 20))[0], 0.9)
        self.assertFalse(painter.surfacePending)
        self.assertEqual(painter.stainBrickCount, 4)

    def test_clearRegionWaitsForTheList(self):
        painter = self.make(plane_triangles())
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        painter.ClearRegion((0.0, 0.0, 0.0), (64.0, 64.0, 64.0))
        self.assertFalse(painter.surfacePending)
        self.assertEqual(painter.deferredSegmentCount, 0)
        self.assertEqual(painter.stainBrickCount, 0)

    def test_newSurfaceWhileBuildingReplacesIt(self):
        painter = self.make(plane_triangles())
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        painter.SetSurfaceTriangles(plane_triangles(25.0))
        painter.PaintSegment(point(10, 10, 25), point(10, 10, 25), self.brush)
        wait_for_surface(self.pool, painter)
        self.assertEqual(painter.surfaceBrickCount, 100)
        # Both segments went by the new surface (z 21 to 28), so the first left nothing in the layer below
        self.assertGreater(self.stain(painter, point(10, 10, 25))[0], 0.9)
        self.assertAlmostEqual(self.stain(painter, point(20, 20))[0], 0.0, delta=1e-6)

    def test_settingsChangeWhileBuildingBuildsAgain(self):
        painter = make_hull_painter()
        painter.synchronousSurface = False
        painter.PaintSegment(INNER_POINT, INNER_POINT, self.brush)
        self.assertTrue(painter.surfacePending)
        painter.shellOnly = False
        wait_for_surface(self.pool, painter)
        self.assertEqual(painter.surfaceBrickCount, HULL_BRICKS + INNER_BRICKS)
        self.assertGreater(self.stain(painter, INNER_POINT)[0], 0.9)

    def test_destroyingThePainterWhileBuilding(self):
        painter = make_hull_painter()
        painter.synchronousSurface = False
        painter.PaintSegment(HULL_POINT, HULL_POINT, self.brush)
        self.assertTrue(painter.surfacePending)
        del painter
        # The worker finishes or drops the build on its own
        for _ in range(50):
            time.sleep(0.002)
            self.pool.Update(100.0)


if __name__ == "__main__":
    unittest.main()
