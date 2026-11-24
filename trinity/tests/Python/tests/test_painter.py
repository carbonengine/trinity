import time
import unittest

import trinity


# The painted surface in these tests is the plane z = 20
SURFACE_Z = 20.0
DEFAULT_CAPACITIES = (8192, 1024, 1024, 1 << 20)
# make_painter's bounds hold 10 bricks per axis, so 2^3 top-level entries after the 8-word header
PAINTER_TABLE_WORDS = 8 + 8
# Later than any test's paint glows: an Update at this time frees every brush table entry
AFTER_ALL_GLOW = 1e6


def make_brush(**kwargs):
    brush = trinity.Tr2PainterBrush()
    brush.aliveRadius = 2.0
    brush.aliveTime = 10.0
    brush.aliveFalloff = 1.0
    brush.stainRadius = 3.0
    brush.stainValue = (1.0, 0.5, 0.0, 0.0)
    for name, value in kwargs.items():
        setattr(brush, name, value)
    return brush


def make_painter():
    # One texel per unit, so texel centres sit at integer positions and bricks span 7 units
    painter = trinity.Tr2Painter()
    painter.texelSize = 1.0
    painter.metresPerUnit = 1.0
    painter.boundsMin = (0.0, 0.0, 0.0)
    painter.boundsMax = (64.0, 64.0, 64.0)
    # Surface lists are built at once, so paint lands as soon as it's painted; TestPainterSurfaceBuild covers the worker
    painter.synchronousSurface = True
    return painter


def point(x, y, z=SURFACE_Z):
    return (float(x), float(y), float(z))


class TestPainter(unittest.TestCase):
    def setUp(self):
        self.pool = trinity.GetPainterPool()
        self.pool.Update(100.0)
        self.brush = make_brush()

    def assertAlmostEqual(self, first, second, places=None, msg=None, delta=None):
        if isinstance(first, tuple) and isinstance(second, tuple):
            self.assertEqual(len(first), len(second))
            for f, s in zip(first, second):
                self.assertAlmostEqual(f, s, places, msg, delta)
            return
        return super().assertAlmostEqual(first, second, places, msg, delta)

    def stain(self, painter, position):
        return painter.Sample(position)[1]

    def alive(self, painter, position):
        return painter.Sample(position)[0]

    def test_brushDefaults(self):
        brush = trinity.Tr2PainterBrush()
        self.assertAlmostEqual(brush.aliveRadius, 1.0)
        self.assertAlmostEqual(brush.aliveTime, 4.5)
        self.assertAlmostEqual(brush.stainRadius, 2.8)
        self.assertEqual(brush.stainAddMask, 0)
        self.assertIsNone(brush.aliveColor)
        self.assertFalse(hasattr(brush, "depthFront"))

    def test_paintNeedsBounds(self):
        painter = trinity.Tr2Painter()
        with self.assertRaises(ValueError):
            painter.PaintSegment(point(1, 1), point(1, 1), self.brush)

    def test_paintRejectsBadArguments(self):
        painter = make_painter()
        with self.assertRaises(ValueError):
            painter.PaintSegment(point(20, 20), point(20, 20), None)
        with self.assertRaises(ValueError):
            painter.PaintSegment((float("nan"), 20.0, 20.0), point(20, 20), self.brush)
        with self.assertRaises(TypeError):
            painter.PaintSegment(point(20, 20), point(20, 20), 0)

    def test_impactStainFallsOffWithDistance(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertAlmostEqual(self.stain(painter, point(20, 20)), (1.0, 128 / 255.0, 0.0, 0.0), delta=1e-3)
        # 2 of 3 units out: proximity 1/3
        self.assertAlmostEqual(self.stain(painter, point(22, 20))[0], 1 / 3.0, delta=0.01)
        self.assertAlmostEqual(self.stain(painter, point(20, 18))[0], 1 / 3.0, delta=0.01)
        self.assertAlmostEqual(self.stain(painter, point(24, 20))[0], 0.0, delta=1e-6)

    def test_impactStainIsTheSameInEveryDirection(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        # No direction is special: off the surface, in front and behind, it falls off as it does along it
        for offset in ((2, 0, 0), (0, -2, 0), (0, 0, 2), (0, 0, -2)):
            position = point(20 + offset[0], 20 + offset[1], SURFACE_Z + offset[2])
            self.assertAlmostEqual(self.stain(painter, position)[0], 1 / 3.0, delta=0.01, msg=str(offset))
        self.assertAlmostEqual(self.stain(painter, point(20, 20, SURFACE_Z + 3))[0], 0.0, delta=1e-6)
        self.assertAlmostEqual(self.stain(painter, point(20, 20, SURFACE_Z - 3))[0], 0.0, delta=1e-6)

    def test_impactOnASlopeHasNoEdge(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        # Along a 45 degree slope through the impact, stain falls off with the distance to it and nowhere
        # drops faster than between two neighbouring texels of a cone
        previous = None
        for step in range(0, 9):
            d = 0.25 * step
            stain = self.stain(painter, (20.0 + d / 2 ** 0.5, 20.0, SURFACE_Z - d / 2 ** 0.5))[0]
            self.assertAlmostEqual(stain, max(0.0, 1.0 - d / 3.0), delta=0.06, msg=str(d))
            if previous is not None:
                self.assertLess(previous - stain, 0.15, str(d))
            previous = stain

    def test_segmentStain(self):
        painter = make_painter()
        painter.PaintSegment(point(10, 20), point(30, 20), self.brush)
        self.assertAlmostEqual(self.stain(painter, point(20, 20))[0], 1.0, delta=1e-3)
        self.assertAlmostEqual(self.stain(painter, point(20, 22))[0], 1 / 3.0, delta=0.01)
        self.assertAlmostEqual(self.stain(painter, point(20, 20, SURFACE_Z + 2))[0], 1 / 3.0, delta=0.01)
        # Past the ends, distance is measured to the end point
        self.assertAlmostEqual(self.stain(painter, point(32, 20))[0], 1 / 3.0, delta=0.01)
        self.assertAlmostEqual(self.stain(painter, point(34, 20))[0], 0.0, delta=1e-6)
        self.assertAlmostEqual(self.stain(painter, point(6, 20))[0], 0.0, delta=1e-6)

    def test_trilinearBetweenTexels(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        # Halfway between texels at distances 1 and 2: proximities 2/3 and 1/3
        self.assertAlmostEqual(self.stain(painter, point(21.5, 20))[0], 0.5, delta=0.01)

    def test_sharedFacesAgree(self):
        painter = make_painter()
        # x = 7 is the face between bricks 0 and 1
        painter.PaintSegment(point(7, 10), point(7, 10), self.brush)
        self.assertGreaterEqual(painter.stainBrickCount, 2)
        below = self.stain(painter, point(6.999, 10.3))
        above = self.stain(painter, point(7.0, 10.3))
        self.assertGreater(below[0], 0.5)
        self.assertAlmostEqual(below, above, delta=2e-3)

    def test_repaintingWithMaxChangesNothing(self):
        painter = make_painter()
        painter.PaintSegment(point(10, 20), point(30, 20), self.brush)
        before = [self.stain(painter, point(x, 21.5)) for x in range(8, 33)]
        bricks = painter.brickCount
        painter.PaintSegment(point(10, 20), point(30, 20), self.brush)
        after = [self.stain(painter, point(x, 21.5)) for x in range(8, 33)]
        self.assertEqual(before, after)
        self.assertEqual(painter.brickCount, bricks)

    def test_addMaskAccumulates(self):
        painter = make_painter()
        brush = make_brush(stainValue=(0.25, 0.25, 0.0, 0.0), stainAddMask=1)
        painter.PaintSegment(point(20, 20), point(20, 20), brush)
        painter.PaintSegment(point(20, 20), point(20, 20), brush)
        stain = self.stain(painter, point(20, 20))
        # r adds, g takes the max
        self.assertAlmostEqual(stain[0], 128 / 255.0, delta=1e-3)
        self.assertAlmostEqual(stain[1], 64 / 255.0, delta=1e-3)

    def test_aliveFollowsTheCurveAndDies(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertGreater(painter.aliveBrickCount, 0)

        # Without a colour curve, colour fades from white to black over aliveTime
        self.assertAlmostEqual(self.alive(painter, point(20, 20)), (1.0, 1.0, 1.0, 1.0), delta=0.01)
        # One unit out the weight is 1/2, so that texel dies at 105 and starts further along the curve
        self.pool.Update(103.0)
        self.assertAlmostEqual(self.alive(painter, point(20, 20))[0], 0.7, delta=0.01)
        self.assertAlmostEqual(self.alive(painter, point(21, 20))[0], 0.2, delta=0.01)
        self.pool.Update(105.0)
        self.assertAlmostEqual(self.alive(painter, point(20, 20)), (0.5, 0.5, 0.5, 0.5), delta=0.01)
        self.assertAlmostEqual(self.alive(painter, point(21, 20))[0], 0.0, delta=0.01)

        self.pool.Update(111.0)
        self.assertEqual(painter.aliveBrickCount, 0)
        self.assertAlmostEqual(self.alive(painter, point(20, 20)), (0.0, 0.0, 0.0, 0.0), delta=1e-6)
        self.assertAlmostEqual(self.stain(painter, point(20, 20))[0], 1.0, delta=1e-3)

    def test_aliveColorCurveAndIntensity(self):
        curve = trinity.Tr2CurveColor()
        curve.AddKey(0.0, (1.0, 0.5, 0.0, 1.0), trinity.Tr2CurveInterpolation.LINEAR)
        curve.AddKey(1.0, (0.0, 0.0, 0.0, 0.0), trinity.Tr2CurveInterpolation.LINEAR)
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), make_brush(aliveColor=curve, aliveIntensity=4.0))
        self.pool.Update(102.5)
        self.assertAlmostEqual(self.alive(painter, point(20, 20)), (3.0, 1.5, 0.0, 0.75), delta=0.02)

    def test_paintOlderThanAliveTimeWritesOnlyTheStain(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush, 50.0)
        self.assertEqual(painter.aliveBrickCount, 0)
        self.assertGreater(painter.stainBrickCount, 0)
        self.assertAlmostEqual(self.stain(painter, point(20, 20))[0], 1.0, delta=1e-3)

    def test_agedPaintGlowsForTheTimeItHasLeft(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush, 6.0)
        # Painted 6 s ago with a 10 s aliveTime: 0.6 along the curve now
        self.assertAlmostEqual(self.alive(painter, point(20, 20))[0], 0.4, delta=0.01)
        self.pool.Update(104.0)
        self.assertEqual(painter.aliveBrickCount, 0)

    def test_olderPaintAfterNewerKeepsDeathTimes(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        # Older than the first segment: moves the painter's epoch back
        painter.PaintSegment(point(40, 40), point(40, 40), self.brush, 4.0)
        self.pool.Update(104.0)
        self.assertAlmostEqual(self.alive(painter, point(20, 20))[0], 0.6, delta=0.01)
        self.assertAlmostEqual(self.alive(painter, point(40, 40))[0], 0.2, delta=0.01)

    def test_negativeAgeCountsAsNow(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush, -5.0)
        self.assertAlmostEqual(self.alive(painter, point(20, 20))[0], 1.0, delta=0.01)
        self.pool.Update(110.5)
        self.assertEqual(painter.aliveBrickCount, 0)

    def test_paintIsStampedWithThePoolsTime(self):
        self.pool.Update(5000.0)
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.pool.Update(5005.0)
        self.assertAlmostEqual(self.alive(painter, point(20, 20))[0], 0.5, delta=0.01)

    def test_clearRegion(self):
        painter = make_painter()
        painter.PaintSegment(point(10, 20), point(30, 20), self.brush)
        painter.ClearRegion((15.0, 0.0, 0.0), (25.0, 64.0, 64.0))
        self.assertAlmostEqual(self.stain(painter, point(20, 20)), (0.0, 0.0, 0.0, 0.0), delta=1e-6)
        self.assertAlmostEqual(self.alive(painter, point(20, 20)), (0.0, 0.0, 0.0, 0.0), delta=1e-6)
        self.assertAlmostEqual(self.stain(painter, point(12, 20))[0], 1.0, delta=1e-3)
        self.assertAlmostEqual(self.stain(painter, point(28, 20))[0], 1.0, delta=1e-3)

    def test_clearRegionFreesEmptiedBricks(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        painter.ClearRegion((0.0, 0.0, 0.0), (64.0, 64.0, 64.0))
        self.assertEqual(painter.brickCount, 0)

    def test_clearFreesEverything(self):
        stats = self.pool.GetStats()
        painter = make_painter()
        painter.PaintSegment(point(10, 20), point(30, 20), self.brush)
        self.assertGreater(self.pool.GetStats()["stainBricksUsed"], stats["stainBricksUsed"])
        self.assertGreater(self.pool.GetStats()["pagesUsed"], stats["pagesUsed"])
        painter.Clear()
        self.assertEqual(painter.brickCount, 0)
        after = self.pool.GetStats()
        for name in ("stainBricksUsed", "aliveBricksUsed", "pagesUsed"):
            self.assertEqual(after[name], stats[name], name)

    def test_deletingThePainterFreesItsBricks(self):
        stats = self.pool.GetStats()
        painter = make_painter()
        painter.PaintSegment(point(10, 20), point(30, 20), self.brush)
        del painter
        after = self.pool.GetStats()
        for name in ("stainBricksUsed", "aliveBricksUsed", "pagesUsed", "painters"):
            self.assertEqual(after[name], stats[name], name)

    def test_changingLayoutClearsPaint(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertGreater(painter.brickCount, 0)
        painter.texelSize = 0.5
        self.assertEqual(painter.brickCount, 0)

    def test_paintOutsideBoundsIsIgnored(self):
        painter = make_painter()
        painter.PaintSegment(point(200, 200), point(200, 200), self.brush)
        self.assertEqual(painter.brickCount, 0)

    def test_updateUploadsWhenTheBufferExists(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.pool.Update(100.0)
        stats = self.pool.GetStats()
        self.assertIn("bytesUploadedLastFrame", stats)
        if stats["bufferBytes"]:
            self.assertGreater(stats["bytesUploadedLastFrame"], 0)
            self.assertGreater(painter.bufferIndex, 0)

    def test_bufferIndexIsZeroWithoutPaint(self):
        painter = make_painter()
        self.assertEqual(painter.bufferIndex, 0)
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        # Nothing is on the GPU until the pool's next Update
        self.assertEqual(painter.bufferIndex, 0)
        self.pool.Update(100.0)
        painter.Clear()
        self.assertEqual(painter.bufferIndex, 0)

    def test_paintersGetTheirOwnTables(self):
        first = make_painter()
        second = make_painter()
        first.PaintSegment(point(20, 20), point(20, 20), self.brush)
        second.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.pool.Update(100.0)
        if self.pool.GetStats()["bufferBytes"]:
            self.assertGreater(first.bufferIndex, 0)
            self.assertGreater(second.bufferIndex, 0)
            self.assertGreaterEqual(abs(first.bufferIndex - second.bufferIndex), PAINTER_TABLE_WORDS)

    def test_tableIsTakenOnUpdateAndFreedWithThePainter(self):
        before = self.pool.GetStats()["tableWordsUsed"]
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.pool.Update(100.0)
        self.assertEqual(self.pool.GetStats()["tableWordsUsed"] - before, PAINTER_TABLE_WORDS)
        # A new layout means a new table, taken on the next Update
        painter.texelSize = 0.5
        self.assertEqual(self.pool.GetStats()["tableWordsUsed"], before)
        del painter
        self.assertEqual(self.pool.GetStats()["tableWordsUsed"], before)

    def test_tableDoesntDependOnTheBrushes(self):
        before = self.pool.GetStats()["tableWordsUsed"]
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.pool.Update(100.0)
        self.assertEqual(self.pool.GetStats()["tableWordsUsed"] - before, PAINTER_TABLE_WORDS)
        # Brush curves live in the pool, so another brush needs no room in the painter's table
        painter.PaintSegment(point(40, 40), point(40, 40), make_brush())
        self.pool.Update(100.0)
        self.assertEqual(self.pool.GetStats()["tableWordsUsed"] - before, PAINTER_TABLE_WORDS)
        del painter
        self.assertEqual(self.pool.GetStats()["tableWordsUsed"], before)

    def brushesUsed(self):
        return self.pool.GetStats()["brushesUsed"]

    def freeAllBrushEntries(self):
        # Every earlier test's paint has stopped glowing by then; back to the tests' time afterwards
        self.pool.Update(AFTER_ALL_GLOW)
        self.pool.Update(100.0)
        self.assertEqual(self.brushesUsed(), 0)

    def test_paintersShareABrushsEntry(self):
        self.freeAllBrushEntries()
        first = make_painter()
        second = make_painter()
        first.PaintSegment(point(20, 20), point(20, 20), self.brush)
        second.PaintSegment(point(20, 20), point(20, 20), self.brush)
        first.PaintSegment(point(40, 40), point(40, 40), self.brush)
        self.assertEqual(self.brushesUsed(), 1)
        second.PaintSegment(point(40, 40), point(40, 40), make_brush())
        self.assertEqual(self.brushesUsed(), 2)
        self.assertEqual(self.pool.GetStats()["brushesCapacity"], 256)

    def test_brushEntryIsFreedOnceItsPaintStopsGlowing(self):
        self.freeAllBrushEntries()
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertEqual(self.brushesUsed(), 1)
        # aliveTime is 10 s
        self.pool.Update(109.9)
        self.assertEqual(self.brushesUsed(), 1)
        self.pool.Update(110.1)
        self.assertEqual(self.brushesUsed(), 0)
        self.assertGreater(painter.stainBrickCount, 0)

    def test_paintWithoutGlowTakesNoBrushEntry(self):
        self.freeAllBrushEntries()
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), make_brush(aliveRadius=0.0))
        painter.PaintSegment(point(40, 40), point(40, 40), self.brush, 50.0)
        self.assertEqual(self.brushesUsed(), 0)
        self.assertGreater(painter.stainBrickCount, 0)

    def test_poolKeepsTheBrushWhileItsPaintGlows(self):
        painter = make_painter()
        brush = make_brush()
        painter.PaintSegment(point(20, 20), point(20, 20), brush)
        del brush
        # The glow still follows the dropped brush's curve
        self.pool.Update(103.0)
        self.assertAlmostEqual(self.alive(painter, point(20, 20))[0], 0.7, delta=0.01)

    def test_fullBrushTablePaintsOnlyTheStain(self):
        self.freeAllBrushEntries()
        capacity = self.pool.GetStats()["brushesCapacity"]
        glowing = make_painter()
        brushes = [make_brush() for _ in range(capacity)]
        for brush in brushes:
            glowing.PaintSegment(point(20, 20), point(20, 20), brush)
        self.assertEqual(self.brushesUsed(), capacity)

        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertEqual(painter.aliveBrickCount, 0)
        self.assertAlmostEqual(self.stain(painter, point(20, 20))[0], 1.0, delta=1e-3)
        # A brush that already has an entry still glows
        painter.PaintSegment(point(40, 40), point(40, 40), brushes[0])
        self.assertGreater(painter.aliveBrickCount, 0)

        # Once the glow ends the entries are free again
        self.pool.Update(111.0)
        self.assertEqual(self.brushesUsed(), 0)
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertGreater(painter.aliveBrickCount, 0)

    def test_aliveIsUploadedOnlyWhenPainted(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.pool.Update(100.0)
        self.assertGreater(self.pool.GetStats()["bricksUploadedLastFrame"], 0)
        # Still glowing, but shaders work out the colour: nothing to upload until something is painted
        self.pool.Update(102.0)
        self.assertGreater(painter.aliveBrickCount, 0)
        self.assertEqual(self.pool.GetStats()["bricksUploadedLastFrame"], 0)
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.pool.Update(103.0)
        self.assertGreater(self.pool.GetStats()["bricksUploadedLastFrame"], 0)

    def test_statsCountTheFramesPaintCalls(self):
        painter = make_painter()
        before = self.pool.GetStats()
        painter.PaintSegment(point(20, 20), point(30, 20), self.brush)
        painter.PaintSegment(point(30, 20), point(30, 30), self.brush)
        self.pool.Update(100.0)
        stats = self.pool.GetStats()
        self.assertEqual(stats["segmentsLastFrame"], 2)
        self.assertEqual(stats["segmentsTotal"] - before["segmentsTotal"], 2)
        self.assertEqual(stats["framesTotal"] - before["framesTotal"], 1)
        self.assertGreaterEqual(stats["paintMicrosecondsTotal"], before["paintMicrosecondsTotal"])
        self.assertGreaterEqual(stats["peakPaintMicroseconds"], stats["paintMicrosecondsLastFrame"])
        self.assertGreaterEqual(stats["peakUpdateMicroseconds"], stats["updateMicrosecondsLastFrame"])
        # Both segments' bricks are alive, so the update checked them
        self.assertGreater(stats["bricksResolvedLastFrame"], 0)
        self.assertEqual(stats["bricksResolvedTotal"] - before["bricksResolvedTotal"], stats["bricksResolvedLastFrame"])
        self.assertEqual(stats["bytesUploadedTotal"] - before["bytesUploadedTotal"], stats["bytesUploadedLastFrame"])
        self.assertEqual(stats["bricksUploadedTotal"] - before["bricksUploadedTotal"], stats["bricksUploadedLastFrame"])
        # The next frame paints nothing
        self.pool.Update(100.0)
        self.assertEqual(self.pool.GetStats()["segmentsLastFrame"], 0)

    def test_resetPeaks(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(30, 20), self.brush)
        self.pool.Update(100.0)
        self.pool.ResetPeaks()
        stats = self.pool.GetStats()
        self.assertEqual(stats["peakPaintMicroseconds"], 0)
        self.assertEqual(stats["peakUpdateMicroseconds"], 0)


class TestPainterPoolCapacities(unittest.TestCase):
    def setUp(self):
        self.pool = trinity.GetPainterPool()
        self.pool.Update(100.0)
        self.brush = make_brush()

    def tearDown(self):
        self.pool.SetCapacities(*DEFAULT_CAPACITIES)

    def test_capacitiesCantChangeWhilePainted(self):
        painter = make_painter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        with self.assertRaises(RuntimeError):
            self.pool.SetCapacities(16, 16, 16, 4096)
        painter.Clear()
        self.pool.SetCapacities(16, 16, 16, 4096)
        self.assertEqual(self.pool.GetStats()["tableWordsCapacity"], 4096)

    def test_invalidCapacities(self):
        with self.assertRaises(ValueError):
            self.pool.SetCapacities(0, 16, 16, 4096)
        with self.assertRaises(ValueError):
            self.pool.SetCapacities(70000, 16, 16, 4096)
        with self.assertRaises(ValueError):
            self.pool.SetCapacities(16, 16, 16, 8)
        # More than 2^27 words of buffer
        with self.assertRaises(ValueError):
            self.pool.SetCapacities(16, 16, 1 << 19, 4096)

    def test_painterThatDoesntFitTheTableRegionHasNoIndex(self):
        self.pool.SetCapacities(1024, 64, 16, PAINTER_TABLE_WORDS + 4)
        first = make_painter()
        second = make_painter()
        first.PaintSegment(point(20, 20), point(20, 20), self.brush)
        second.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.pool.Update(100.0)
        self.assertEqual(self.pool.GetStats()["tableWordsUsed"], PAINTER_TABLE_WORDS)
        self.assertEqual(second.bufferIndex, 0)
        # Its paint is still held, and gets a table once there is room
        self.assertAlmostEqual(self.stain(second, point(20, 20))[0], 1.0, delta=1e-3)
        del first
        self.pool.Update(100.0)
        self.assertEqual(self.pool.GetStats()["tableWordsUsed"], PAINTER_TABLE_WORDS)
        if self.pool.GetStats()["bufferBytes"]:
            self.assertGreater(second.bufferIndex, 0)

    def test_fullStainAtlasEvictsLeastRecentlyPainted(self):
        self.pool.SetCapacities(4, 64, 16, 4096)
        stats = self.pool.GetStats()
        self.assertEqual(stats["stainBricksCapacity"], 4)
        evictedBefore = stats["evictedStainBricks"]
        painter = make_painter()

        # Impacts at brick centres, each painting exactly one brick
        centres = [(3.5 + 7.0 * i, 10.5, 10.5) for i in range(1, 7)]

        def impact(i):
            painter.PaintSegment(centres[i], centres[i], self.brush)

        impact(0)
        self.assertEqual(painter.stainBrickCount, 1)
        for i in range(1, 5):
            impact(i)
        stats = self.pool.GetStats()
        self.assertEqual(stats["stainBricksUsed"], 4)
        self.assertEqual(stats["evictedStainBricks"] - evictedBefore, 1)
        self.assertEqual(painter.stainBrickCount, 4)
        self.assertAlmostEqual(self.stain(painter, centres[0])[0], 0.0, delta=1e-6)
        self.assertGreater(self.stain(painter, centres[4])[0], 0.5)

        # Repainting 1 makes 2 the least recently painted
        impact(1)
        impact(5)
        self.assertGreater(self.stain(painter, centres[1])[0], 0.5)
        self.assertAlmostEqual(self.stain(painter, centres[2])[0], 0.0, delta=1e-6)
        self.assertGreater(self.stain(painter, centres[5])[0], 0.5)

    def test_fullAliveAtlasEvictsSoonestToDie(self):
        self.pool.SetCapacities(1024, 1, 16, 4096)
        painter = make_painter()
        # Hits a single brick each, far from brick faces
        painter.PaintSegment(point(10.5, 10.5, 10.5), point(10.5, 10.5, 10.5), make_brush(aliveTime=100.0))
        painter.PaintSegment(point(31.5, 31.5, 31.5), point(31.5, 31.5, 31.5), make_brush(aliveTime=10.0))
        stats = self.pool.GetStats()
        self.assertEqual(stats["aliveBricksUsed"], 1)
        self.assertGreater(stats["evictedAliveBricks"], 0)

    def test_fullPagePoolDropsBricks(self):
        self.pool.SetCapacities(1024, 64, 1, 4096)
        painter = make_painter()
        before = self.pool.GetStats()["droppedBricks"]
        # A page covers 56 units; these two impacts need different pages
        painter.PaintSegment(point(10, 10), point(10, 10), self.brush)
        painter.PaintSegment(point(60, 60), point(60, 60), self.brush)
        self.assertGreater(self.pool.GetStats()["droppedBricks"], before)
        self.assertAlmostEqual(self.stain(painter, point(10, 10))[0], 1.0, delta=1e-3)
        self.assertAlmostEqual(self.stain(painter, point(60, 60))[0], 0.0, delta=1e-6)

    def stain(self, painter, position):
        return painter.Sample(position)[1]


# Segments a painter queues while no owner shows its paint (Tr2Painter::MAX_DEFERRED_SEGMENTS)
MAX_DEFERRED_SEGMENTS = 1024


class TestPainterVisibility(unittest.TestCase):
    """Owners report whether they show a painter's paint; while none does, segments wait in a queue."""

    def setUp(self):
        self.pool = trinity.GetPainterPool()
        self.pool.Update(100.0)
        self.brush = make_brush()

    def stain(self, painter, position):
        return painter.Sample(position)[1]

    def alive(self, painter, position):
        return painter.Sample(position)[0]

    def hiddenPainter(self):
        """A painter its owner reports out of view as of the pool's last Update, with paint far from (20, 20)."""
        painter = make_painter()
        # The first segment registers the painter with the pool, whose Update takes the reports
        painter.PaintSegment(point(50, 50), point(50, 50), self.brush)
        painter.ReportVisibility(False)
        self.pool.Update(100.0)
        self.assertFalse(painter.visible)
        return painter

    def test_painterNobodyReportsOnPaintsAtOnce(self):
        painter = make_painter()
        painter.PaintSegment(point(50, 50), point(50, 50), self.brush)
        self.pool.Update(100.0)
        self.assertTrue(painter.visible)
        bricks = painter.brickCount
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertGreater(painter.brickCount, bricks)
        self.assertEqual(painter.deferredSegmentCount, 0)

    def test_segmentsWaitUntilTheOwnerShowsThePaint(self):
        painter = self.hiddenPainter()
        bricks = painter.brickCount
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertEqual(painter.deferredSegmentCount, 1)
        self.assertEqual(painter.brickCount, bricks)
        # Still out of view
        painter.ReportVisibility(False)
        self.pool.Update(100.0)
        self.assertFalse(painter.visible)
        self.assertEqual(painter.deferredSegmentCount, 1)
        self.assertEqual(painter.brickCount, bricks)
        # Shown in one view of several: painted in that Update
        painter.ReportVisibility(False)
        painter.ReportVisibility(True)
        self.pool.Update(100.0)
        self.assertTrue(painter.visible)
        self.assertEqual(painter.deferredSegmentCount, 0)
        self.assertGreater(painter.brickCount, bricks)
        self.assertAlmostEqual(self.stain(painter, point(20, 20))[0], 1.0, delta=1e-3)

    def test_noReportsMeansShown(self):
        painter = self.hiddenPainter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        # An Update without reports (no view rendered, or the owner went away) paints the queue
        self.pool.Update(100.0)
        self.assertTrue(painter.visible)
        self.assertEqual(painter.deferredSegmentCount, 0)

    def test_queuedGlowAgesWhileWaiting(self):
        painter = self.hiddenPainter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        painter.ReportVisibility(False)
        self.pool.Update(106.0)
        self.assertEqual(painter.deferredSegmentCount, 1)
        self.pool.Update(106.0)
        # Painted 6 s ago with a 10 s aliveTime: 0.6 along the curve, as if it had been painted at once
        self.assertAlmostEqual(self.alive(painter, point(20, 20))[0], 0.4, delta=0.01)

    def test_queuedPaintOlderThanAliveTimeWritesOnlyTheStain(self):
        painter = self.hiddenPainter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        painter.ReportVisibility(False)
        self.pool.Update(111.0)
        self.pool.Update(111.0)
        self.assertEqual(painter.deferredSegmentCount, 0)
        self.assertEqual(painter.aliveBrickCount, 0)
        self.assertAlmostEqual(self.stain(painter, point(20, 20))[0], 1.0, delta=1e-3)

    def test_queueIsCapped(self):
        painter = self.hiddenPainter()
        bricks = painter.brickCount
        for _ in range(MAX_DEFERRED_SEGMENTS):
            painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertEqual(painter.deferredSegmentCount, MAX_DEFERRED_SEGMENTS)
        self.assertEqual(painter.brickCount, bricks)
        # Past the cap the oldest segment is painted at once
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertEqual(painter.deferredSegmentCount, MAX_DEFERRED_SEGMENTS)
        self.assertGreater(painter.brickCount, bricks)

    def test_clearDropsTheQueue(self):
        painter = self.hiddenPainter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        painter.Clear()
        self.assertEqual(painter.deferredSegmentCount, 0)
        self.pool.Update(100.0)
        self.assertEqual(painter.brickCount, 0)

    def test_clearRegionPaintsTheQueueFirst(self):
        painter = self.hiddenPainter()
        painter.PaintSegment(point(10, 20), point(30, 20), self.brush)
        painter.ClearRegion((15.0, 0.0, 0.0), (25.0, 64.0, 64.0))
        self.assertEqual(painter.deferredSegmentCount, 0)
        self.assertAlmostEqual(self.stain(painter, point(20, 20))[0], 0.0, delta=1e-6)
        self.assertAlmostEqual(self.stain(painter, point(12, 20))[0], 1.0, delta=1e-3)

    def test_sampleSeesQueuedPaint(self):
        painter = self.hiddenPainter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        self.assertAlmostEqual(self.stain(painter, point(20, 20))[0], 1.0, delta=1e-3)
        self.assertEqual(painter.deferredSegmentCount, 0)

    def test_statsCountDeferredSegments(self):
        before = self.pool.GetStats()
        painter = self.hiddenPainter()
        painter.PaintSegment(point(20, 20), point(20, 20), self.brush)
        painter.PaintSegment(point(30, 20), point(30, 20), self.brush)
        stats = self.pool.GetStats()
        self.assertEqual(stats["deferredSegments"] - before["deferredSegments"], 2)
        self.assertEqual(stats["deferredSegmentsTotal"] - before["deferredSegmentsTotal"], 2)
        self.pool.Update(100.0)
        stats = self.pool.GetStats()
        self.assertEqual(stats["deferredSegments"], before["deferredSegments"])
        # Painting the queue counts as the frame's painted segments
        self.assertEqual(stats["segmentsLastFrame"], 2)

    def test_screenFade(self):
        # Low detail threshold 20 px, medium 100 px: the fade rises over the 20 px above the low one
        fade = trinity.GetPainterScreenFade
        self.assertEqual(fade(10.0, 20.0, 100.0), 0.0)
        self.assertEqual(fade(20.0, 20.0, 100.0), 0.0)
        self.assertAlmostEqual(fade(30.0, 20.0, 100.0), 0.5, delta=1e-6)
        self.assertEqual(fade(40.0, 20.0, 100.0), 1.0)
        self.assertEqual(fade(1000.0, 20.0, 100.0), 1.0)
        # No room between the thresholds: shown above the low one
        self.assertEqual(fade(10.0, 20.0, 20.0), 0.0)
        self.assertEqual(fade(30.0, 20.0, 20.0), 1.0)


def plane_triangles(z=SURFACE_Z):
    """Two triangles covering make_painter's bounds at height z, three corners each."""
    corners = [(0.0, 0.0, z), (64.0, 0.0, z), (64.0, 64.0, z), (0.0, 0.0, z), (64.0, 64.0, z), (0.0, 64.0, z)]
    return [tuple(float(c) for c in corner) for corner in corners]


class TupleAlmostEqual(object):
    """assertAlmostEqual comparing tuples element by element, as TestPainter's does."""

    def assertAlmostEqual(self, first, second, places=None, msg=None, delta=None):
        if isinstance(first, tuple) and isinstance(second, tuple):
            self.assertEqual(len(first), len(second))
            for f, s in zip(first, second):
                self.assertAlmostEqual(f, s, places, msg, delta)
            return
        return super().assertAlmostEqual(first, second, places, msg, delta)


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


# A corner shared by the 8 bricks around it (texel 14 on each axis), and one 28 units further along x
BRICK_CORNER = (14.0, 14.0, 14.0)
FAR_CORNER = (42.0, 14.0, 14.0)


class TestPainterCoarseStain(TupleAlmostEqual, unittest.TestCase):
    """With coarseStain, a painter keeps the stain at its bricks' corners for shaders to fall back to."""

    def setUp(self):
        self.pool = trinity.GetPainterPool()
        self.pool.Update(100.0)
        # Stain only, reaching 3 units: an impact on a brick corner paints the 8 bricks around it
        self.brush = make_brush(aliveRadius=0.0)
        # Room for one impact's 8 stain bricks, so the next evicts them all
        self.pool.SetCapacities(8, 64, 16, 4096, 4)
        self.painters = []

    def tearDown(self):
        # A failed test's painters outlive it in the traceback; their paint would keep the capacities
        for painter in self.painters:
            painter.Clear()
        self.pool.SetCapacities(*DEFAULT_CAPACITIES)

    def make_painter(self):
        painter = make_painter()
        self.painters.append(painter)
        return painter

    def stain(self, painter, position):
        return painter.Sample(position)[1]

    def paintAndEvict(self, painter, evictor=None):
        painter.PaintSegment(BRICK_CORNER, BRICK_CORNER, self.brush)
        self.assertEqual(painter.stainBrickCount, 8)
        evictor = evictor or painter
        evictor.PaintSegment(FAR_CORNER, FAR_CORNER, self.brush)
        self.assertEqual(self.pool.GetStats()["stainBricksUsed"], 8)

    def test_capacityAndStats(self):
        stats = self.pool.GetStats()
        self.assertEqual(stats["coarseBlocksCapacity"], 4)
        self.assertEqual(stats["coarseBlocksUsed"], 0)
        with self.assertRaises(ValueError):
            self.pool.SetCapacities(16, 16, 16, 4096, 4096)

    def test_evictionWithoutCoarseStainLeavesAHole(self):
        painter = self.make_painter()
        self.paintAndEvict(painter)
        self.assertEqual(painter.coarseBlockCount, 0)
        self.assertAlmostEqual(self.stain(painter, BRICK_CORNER), (0.0, 0.0, 0.0, 0.0), delta=1e-6)

    def test_evictedStainFallsBackToTheCorners(self):
        painter = self.make_painter()
        painter.coarseStain = True
        self.paintAndEvict(painter)
        # Both impacts' bricks lie in one page, so one block
        self.assertEqual(painter.coarseBlockCount, 1)
        self.assertEqual(self.pool.GetStats()["coarseBlocksUsed"], 1)
        # The corner keeps its stain exactly; between corners it blends: 1 unit of the 7 to the next corner,
        # which the stain doesn't reach
        self.assertAlmostEqual(self.stain(painter, BRICK_CORNER), (1.0, 128 / 255.0, 0.0, 0.0), delta=1e-3)
        self.assertAlmostEqual(self.stain(painter, (15.0, 14.0, 14.0))[0], 6 / 7.0, delta=1e-3)
        self.assertAlmostEqual(self.stain(painter, (14.0, 17.5, 14.0))[0], 0.5, delta=1e-3)

    def test_coarseStainNeedsBlocks(self):
        self.pool.SetCapacities(8, 64, 16, 4096)
        painter = self.make_painter()
        painter.coarseStain = True
        self.paintAndEvict(painter)
        self.assertEqual(painter.coarseBlockCount, 0)
        self.assertAlmostEqual(self.stain(painter, BRICK_CORNER)[0], 0.0, delta=1e-6)

    def test_brickPaintedAgainStartsFromTheCorners(self):
        painter = self.make_painter()
        painter.coarseStain = True
        self.paintAndEvict(painter)
        # A dab of blue inside one of the evicted bricks takes a stain slot for it again
        painter.PaintSegment((17.5, 17.5, 17.5), (17.5, 17.5, 17.5), make_brush(aliveRadius=0.0, stainRadius=1.0, stainValue=(0.0, 0.0, 1.0, 0.0)))
        self.assertGreater(self.stain(painter, (17.5, 17.5, 17.5))[2], 0.1)
        self.assertAlmostEqual(self.stain(painter, BRICK_CORNER)[0], 1.0, delta=1e-3)
        self.assertAlmostEqual(self.stain(painter, (15.0, 14.0, 14.0))[0], 6 / 7.0, delta=0.01)

    def test_clearRegionClearsTheCorners(self):
        painter = self.make_painter()
        painter.coarseStain = True
        pagesBefore = self.pool.GetStats()["pagesUsed"]
        self.paintAndEvict(painter)
        painter.ClearRegion((10.0, 10.0, 10.0), (18.0, 18.0, 18.0))
        self.assertAlmostEqual(self.stain(painter, BRICK_CORNER)[0], 0.0, delta=1e-6)
        # The far impact's corner keeps the block
        self.assertEqual(painter.coarseBlockCount, 1)
        painter.ClearRegion((38.0, 10.0, 10.0), (46.0, 18.0, 18.0))
        self.assertEqual(painter.brickCount, 0)
        self.assertEqual(painter.coarseBlockCount, 0)
        stats = self.pool.GetStats()
        self.assertEqual(stats["coarseBlocksUsed"], 0)
        self.assertEqual(stats["pagesUsed"], pagesBefore)

    def test_turningCoarseStainOnAndOff(self):
        painter = self.make_painter()
        painter.PaintSegment(BRICK_CORNER, BRICK_CORNER, self.brush)
        self.assertEqual(painter.coarseBlockCount, 0)
        painter.coarseStain = True
        self.assertEqual(painter.coarseBlockCount, 1)
        painter.coarseStain = False
        self.assertEqual(painter.coarseBlockCount, 0)
        self.assertEqual(self.pool.GetStats()["coarseBlocksUsed"], 0)
        painter.Clear()

    def test_cornersOutliveTheBricks(self):
        painter = self.make_painter()
        painter.coarseStain = True
        other = self.make_painter()
        # The other painter's impact evicts all of this one's bricks
        self.paintAndEvict(painter, other)
        self.assertEqual(painter.brickCount, 0)
        self.assertEqual(painter.coarseBlockCount, 1)
        self.assertAlmostEqual(self.stain(painter, BRICK_CORNER)[0], 1.0, delta=1e-3)
        self.pool.Update(100.0)
        if self.pool.GetStats()["bufferBytes"]:
            self.assertGreater(painter.bufferIndex, 0)
        # The block is paint: capacities stay until it is cleared
        other.Clear()
        with self.assertRaises(RuntimeError):
            self.pool.SetCapacities(*DEFAULT_CAPACITIES)
        painter.Clear()
        self.assertEqual(self.pool.GetStats()["coarseBlocksUsed"], 0)


class TestPainterDebugRender(unittest.TestCase):
    """Space objects offer the painter's debug renderer options. Drawing them needs a device, so it isn't tested here."""

    PAINTER_OPTIONS = {"Painter Bricks", "Painter Texels", "Painter Surface"}

    def test_spaceObjectsListThePainterOptions(self):
        # A creatable EveSpaceObject2
        obj = trinity.EveShip2()
        self.assertTrue(self.PAINTER_OPTIONS.issubset(set(trinity.GetDebugRenderOptions(obj))))
        # Also once a painter is attached
        obj.painter = make_painter()
        self.assertTrue(self.PAINTER_OPTIONS.issubset(set(trinity.GetDebugRenderOptions(obj))))


if __name__ == "__main__":
    unittest.main()
