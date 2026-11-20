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


if __name__ == "__main__":
    unittest.main()
