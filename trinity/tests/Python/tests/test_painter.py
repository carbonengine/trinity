# Copyright © 2026 CCP ehf.

"""Tr2Painter, Tr2PainterPool and Tr2Brush, the GPU-written painter: the CPU side only, which keeps strokes and
impacts, works out the bricks a stroke reaches and gives them nodes and slots. The Splat pass that writes the texels
doesn't run on the stub, and impacts are only drawn by shaders, so these tests count strokes, impacts, bricks, nodes and
slots instead of sampling paint.

A painter takes segments in the object space of its owner's root object; without an owner, as in most tests, that is
the space of its bounds. Most tests paint points of the bounds' bottom face, which paints
the bottom layer of bricks. Tests that paint more than one painter place them APART."""

import math
import unittest

import blue
import trinity

DEFAULT_CAPACITIES = (61440, 1 << 18, 1 << 17)
# The blue statistics the tests read, under Trinity/Painter/
STATISTICS = ("Painters", "StainBricks", "Nodes", "TableWords", "Strokes", "StrokesWaiting", "StrokesWaitingForRoom",
              "Segments", "DroppedPainterBricks", "PaletteMerges", "PaletteEvictions")
DEFAULT_STAIN_TIMES = (600.0, 30.0)
DEFAULT_TEXEL_PIXELS = 1.0
HEADER_WORDS = 10
# The entry the owner samples through: a painter with a table holds one
MESH_ENTRY_WORDS = 13
# make_painter's bounds hold 10 bricks per axis, so 3^3 top-level entries (pages of 4^3 bricks) after the header, and
# the owner's entry
TABLE_WORDS = HEADER_WORDS + 3 ** 3 + MESH_ENTRY_WORDS
# Paint is stamped with this time
NOW = 100.0
# Later than any test's paint lasts: an update then forgets all of it
AFTER_ALL_PAINT = 1e6
# Painters this far apart along x are beyond each other's paint
APART = 10000.0


def make_brush(**kwargs):
    """Impacts reach 2 units and last 10 s; stain reaches 3 units and lasts 60 s."""
    brush = trinity.Tr2Brush()
    brush.radius = 2.0
    brush.time = 10.0
    brush.stainRadius = 3.0
    brush.stainType = 1
    brush.stainTime = 60.0
    for name, value in kwargs.items():
        setattr(brush, name, value)
    return brush


def offset(origin, position):
    return tuple(o + p for o, p in zip(origin, position))


def on_bottom(painter, point):
    """The point of the painter's bottom face at (x, y) from its boundsMin."""
    return offset(painter.boundsMin, (point[0], point[1], 0.0))


def make_painter(origin=(0.0, 0.0, 0.0)):
    """One texel per unit, so a brick spans 7 units and a page of 4^3 bricks 28. Its bounds span 64 units from origin."""
    painter = trinity.Tr2Painter()
    painter.texelSize = 1.0
    painter.metresPerUnit = 1.0
    painter.boundsMin = origin
    painter.boundsMax = offset(origin, (64.0, 64.0, 64.0))
    return painter


def make_large_painter():
    """As make_painter, over 4000 units: 572 bricks per axis, too many for pages alone, or one or two levels of nodes
    over them, under a top-level table of at most 2^9 entries. Three levels of nodes come between (depth 4): the
    table's 3^3 entries each cover 256 bricks a side, the nodes below them 64 and 16, and a page 4."""
    painter = make_painter()
    painter.boundsMax = (4000.0, 4000.0, 4000.0)
    return painter


def brick_centre(i, j=1):
    """The point of the bottom face under the centre of brick (i, j, 0); make_brush's stain reaches 3 units, so a
    stroke there paints that brick only."""
    return (3.5 + 7.0 * i, 3.5 + 7.0 * j)


def read_statistic(name):
    """What a statistic holds now. Its value is what blue's pump last captured, which also resets the per-frame ones; the
    pump doesn't run during a test, so they count from before it. The peak follows at once, so after a reset and an Add
    of nothing it is what the statistic holds."""
    statistic = blue.statistics.Find("Trinity/Painter/" + name)
    statistic.ResetPeak()
    statistic.Add(0.0)
    return statistic.peak


def read_statistics():
    return {name: read_statistic(name) for name in STATISTICS}


class PainterTestCase(unittest.TestCase):
    def setUp(self):
        self.pool = trinity.GetPainterPool()
        # Forgets earlier tests' paint, then sets the paint time
        self.pool.Update(AFTER_ALL_PAINT)
        self.pool.Update(NOW)
        self.brush = make_brush()
        self.before = read_statistics()

    def tearDown(self):
        if (self.pool.maxStainTime, self.pool.stainFadeTime) != DEFAULT_STAIN_TIMES:
            self.pool.SetStainTimes(*DEFAULT_STAIN_TIMES)
        if self.pool.texelPixels != DEFAULT_TEXEL_PIXELS:
            self.pool.SetTexelPixels(DEFAULT_TEXEL_PIXELS)

    def setCapacities(self, *capacities):
        self.assertTrue(self.pool.SetCapacities(*capacities))
        self.addCleanup(self.pool.SetCapacities, *DEFAULT_CAPACITIES)
        self.pool.Update(NOW)
        self.before = read_statistics()

    def used(self, name):
        """How much a statistic has grown since setUp. Those of what the pool holds are set by its updates."""
        return read_statistic(name) - self.before[name]

    def paint(self, painter, p0, p1, brush=None, age=0.0, now=NOW):
        """Paints the segment from p0 to p1, points of the painter's bottom face, and updates the pool, which puts the
        strokes into the bricks.
        :return: Whether the painter kept an impact or a stroke."""
        kept = painter.PaintSegment(on_bottom(painter, p0), on_bottom(painter, p1),
                                    self.brush if brush is None else brush, age)
        self.pool.Update(now)
        return kept

    def impact(self, painter, point, brush=None, age=0.0, now=NOW):
        return self.paint(painter, point, point, brush, age, now)


class TestPainter(PainterTestCase):
    def test_painterWithoutBoundsKeepsNothing(self):
        painter = trinity.Tr2Painter()
        self.assertFalse(self.impact(painter, (1.0, 1.0)))
        self.assertEqual((painter.strokeCount, painter.impactCount), (0, 0))

    def test_paintRejectsBadArguments(self):
        painter = make_painter()
        point = on_bottom(painter, (20.0, 20.0))
        for bad in ((float("nan"), 20.0, 0.0), (20.0, float("inf"), 0.0)):
            for p0, p1 in ((bad, point), (point, bad)):
                with self.assertRaises(ValueError, msg=(p0, p1)):
                    painter.PaintSegment(p0, p1, self.brush)
        with self.assertRaises(ValueError):
            painter.PaintSegment(point, point, None)
        with self.assertRaises(ValueError):
            painter.PaintSegment(point, point, self.brush, float("nan"))
        for name in ("brushType", "stainType"):
            for value in (-1, 256):
                with self.assertRaises(ValueError, msg=(name, value)):
                    painter.PaintSegment(point, point, make_brush(**{name: value}))
        self.assertEqual((painter.strokeCount, painter.impactCount), (0, 0))

    def test_meshHasAPainterWhilePaintable(self):
        for owner in (trinity.EveShip2(), trinity.EveChildMesh()):
            self.assertFalse(owner.paintable)
            self.assertIsNone(owner.painter)
            owner.paintable = True
            self.assertIsNotNone(owner.painter)
            owner.paintable = False
            self.assertIsNone(owner.painter)

    def test_painterOfAMeshCantBeAssigned(self):
        for owner in (trinity.EveShip2(), trinity.EveChildMesh()):
            with self.assertRaises(AttributeError):
                owner.painter = make_painter()

    def test_effectRootHasNoPainter(self):
        self.assertFalse(hasattr(trinity.EveEffectRoot2(), "painter"))

    def test_strokesGoIntoTheBricksAtTheNextUpdate(self):
        painter = make_painter()
        point = on_bottom(painter, brick_centre(2))
        self.assertTrue(painter.PaintSegment(point, point, self.brush))
        self.assertEqual((painter.strokeCount, painter.impactCount, painter.brickCount), (1, 1, 0))
        self.assertEqual(self.used("Segments"), 0)
        self.pool.Update(NOW)
        self.assertEqual(painter.brickCount, 1)
        self.assertEqual((self.used("Segments"), self.used("StrokesWaiting")), (1, 0))

    def test_updateSetsTheBlueStatistics(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        for name, value in (("Painters", 1), ("StainBricks", 1), ("Nodes", 1), ("TableWords", TABLE_WORDS),
                            ("Strokes", 1), ("StrokesWaiting", 0)):
            self.assertEqual(self.used(name), value, name)

    def test_impactAtABrickCentrePaintsThatBrick(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        self.assertEqual(painter.brickCount, 1)
        for name in ("StainBricks", "Nodes", "Segments", "Painters", "Strokes"):
            self.assertEqual(self.used(name), 1, name)
        self.assertEqual(self.used("TableWords"), TABLE_WORDS)

    def test_impactAtABrickCornerPaintsTheFourBricksAroundIt(self):
        painter = make_painter()
        # 1 unit from (21, 21), where bricks 2 and 3 meet along x and y
        self.impact(painter, (20.0, 20.0))
        self.assertEqual(painter.brickCount, 4)
        self.assertEqual(self.used("Nodes"), 1)

    def test_segmentPaintsTheBricksAlongIt(self):
        painter = make_painter()
        self.paint(painter, brick_centre(1), brick_centre(5))
        self.assertEqual((painter.brickCount, painter.strokeCount), (5, 1))

    def test_diagonalSegmentPaintsOnlyTheBricksNearIt(self):
        painter = make_painter()
        self.paint(painter, brick_centre(0, 0), brick_centre(4, 4))
        # Of the 25 bricks in its box, the 13 whose coordinates differ by at most one: the rest are too far away
        self.assertEqual(painter.brickCount, 13)

    def test_repaintingTakesNoNewBricks(self):
        painter = make_painter()
        self.impact(painter, (20.0, 20.0))
        self.impact(painter, (20.0, 20.0))
        self.assertEqual(painter.brickCount, 4)
        self.assertEqual(self.used("StainBricks"), 4)
        self.assertEqual(self.used("Segments"), 2)

    def test_segmentThatMissesTheBoundsLeavesNothing(self):
        painter = make_painter()
        self.assertFalse(self.impact(painter, (200.0, 200.0)))
        self.assertEqual((painter.strokeCount, painter.impactCount, painter.brickCount), (0, 0, 0))
        # Nor does the painter take a table
        self.assertEqual((self.used("Segments"), self.used("TableWords")), (0, 0))

    def test_brushWithoutStainKeepsNoStroke(self):
        painter = make_painter()
        for brush in (make_brush(stainType=0), make_brush(stainRadius=0.0), make_brush(stainTime=0.0)):
            self.impact(painter, brick_centre(2), brush)
        self.assertEqual((painter.strokeCount, painter.brickCount, painter.impactCount), (0, 0, 3))

    def test_brushWithoutImpactKeepsNoImpact(self):
        painter = make_painter()
        for brick, brush in ((2, make_brush(radius=0.0)), (5, make_brush(time=0.0))):
            self.impact(painter, brick_centre(brick), brush)
        self.assertEqual((painter.impactCount, painter.strokeCount, painter.brickCount), (0, 2, 2))

    def test_impactEndsAfterItsTime(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2), make_brush(brushType=3))
        self.pool.Update(NOW + 9.0)
        self.assertEqual(painter.impactCount, 1)
        self.pool.Update(NOW + 11.0)
        self.assertEqual(painter.impactCount, 0)
        # The stain stays
        self.assertEqual(painter.brickCount, 1)

    def test_impactWithinTheLatestMergesIntoIt(self):
        painter = make_painter()
        for _ in range(3):
            self.impact(painter, brick_centre(2))
        # Their strokes merge too, each continuing the last where it ended
        self.assertEqual((painter.impactCount, painter.strokeCount), (1, 1))

    def test_segmentContinuingTheLatestImpactInALineMergesIntoIt(self):
        painter = make_painter()
        self.paint(painter, (10.0, 10.0), (20.0, 10.0))
        self.paint(painter, (20.0, 10.0), (30.0, 10.0))
        self.assertEqual(painter.impactCount, 1)
        # A turn starts another
        self.paint(painter, (30.0, 10.0), (30.0, 20.0))
        self.assertEqual(painter.impactCount, 2)

    def paintPath(self, points):
        """Paints segments from each point to the next on a new painter, all before one update."""
        painter = make_painter()
        points = [on_bottom(painter, point) for point in points]
        for p0, p1 in zip(points, points[1:]):
            painter.PaintSegment(p0, p1, self.brush)
        self.pool.Update(NOW)
        return painter

    def test_arcDoesntMergeIntoItsChord(self):
        # A quarter circle of radius 20, in steps under and over 3% of the impact's radius
        for step in (0.05, 0.5):
            count = int(10.0 * math.pi / step)
            angles = [0.5 * math.pi * i / count for i in range(count + 1)]
            painter = self.paintPath([(32.0 + 20.0 * math.cos(a), 32.0 + 20.0 * math.sin(a)) for a in angles])
            # A chord that strays 1/8 unit from the circle is 4.5 long, and the arc 31
            self.assertGreaterEqual(painter.strokeCount, 7, step)
            self.assertGreaterEqual(painter.impactCount, 7, step)
            # Most steps still merge
            self.assertLess(painter.strokeCount, 20, step)
            self.assertLess(painter.impactCount, 20, step)

    def test_straightLineInSmallStepsMergesIntoOne(self):
        for step in (0.05, 0.5):
            count = int(40.0 / step)
            painter = self.paintPath([(10.0 + 0.6 * step * i, 10.0 + 0.8 * step * i) for i in range(count + 1)])
            self.assertEqual((painter.strokeCount, painter.impactCount), (1, 1), step)

    def test_segmentContinuingAnOlderImpactDoesntMerge(self):
        painter = make_painter()
        self.paint(painter, (10.0, 10.0), (20.0, 10.0), age=1.0)
        self.paint(painter, (20.0, 10.0), (30.0, 10.0))
        self.assertEqual(painter.impactCount, 2)

    def test_stainExpiresAndFreesItsBrick(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        self.pool.Update(NOW + 59.0)
        self.assertEqual((painter.strokeCount, painter.brickCount), (1, 1))
        self.pool.Update(NOW + 61.0)
        self.assertEqual((painter.strokeCount, painter.brickCount), (0, 0))
        for name in ("StainBricks", "Nodes"):
            self.assertEqual(self.used(name), 0, name)

    def test_brickLastsAsLongAsItsLatestStain(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        self.impact(painter, brick_centre(2), make_brush(stainTime=100.0))
        self.pool.Update(NOW + 61.0)
        self.assertEqual((painter.strokeCount, painter.brickCount), (1, 1))
        self.pool.Update(NOW + 101.0)
        self.assertEqual((painter.strokeCount, painter.brickCount), (0, 0))

    def test_stainTimeIsCappedAtTheMaxStainTime(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2), make_brush(stainTime=1e5))
        self.pool.Update(NOW + 599.0)
        self.assertEqual(painter.strokeCount, 1)
        self.pool.Update(NOW + 601.0)
        self.assertEqual((painter.strokeCount, painter.brickCount), (0, 0))

    def test_oldPaintKeepsOnlyWhatStillShows(self):
        painter = make_painter()
        # The impact ended 10 s ago, the stain lasts another 40 s
        self.impact(painter, brick_centre(2), age=20.0)
        self.assertEqual((painter.impactCount, painter.strokeCount), (0, 1))
        # Both are over
        self.impact(painter, brick_centre(2), age=70.0)
        self.assertEqual((painter.impactCount, painter.strokeCount), (0, 1))

    def test_bricksShareTheirPage(self):
        painter = make_painter()
        self.impact(painter, brick_centre(1))
        self.impact(painter, brick_centre(3))
        self.assertEqual(self.used("Nodes"), 1)
        # A page holds bricks 0 to 3 on each axis
        self.impact(painter, brick_centre(4))
        self.assertEqual(self.used("Nodes"), 2)

    def test_clearFreesEverything(self):
        painter = make_painter()
        # Bricks 1 to 8 along x, in the pages of bricks 0-3, 4-7 and 8-11
        self.paint(painter, brick_centre(1), brick_centre(8))
        self.assertEqual(self.used("Nodes"), 3)
        painter.Clear()
        self.assertEqual((painter.brickCount, painter.strokeCount, painter.impactCount, painter.bufferIndex), (0, 0, 0, 0))
        self.pool.Update(NOW)
        for name in ("StainBricks", "Nodes", "TableWords"):
            self.assertEqual(self.used(name), 0, name)
        # It paints as before
        self.impact(painter, brick_centre(2))
        self.assertEqual(painter.brickCount, 1)

    def test_deletingThePainterFreesEverything(self):
        painter = make_painter()
        self.paint(painter, brick_centre(1), brick_centre(8))
        del painter
        self.pool.Update(NOW)
        for name in ("StainBricks", "Nodes", "TableWords", "Painters", "Strokes"):
            self.assertEqual(self.used(name), 0, name)

    def test_changingTheLayoutKeepsThePaint(self):
        painter = make_painter()
        self.impact(painter, (20.0, 20.0))
        painter.texelSize = 0.5
        # The bricks are dropped
        self.assertEqual((painter.brickCount, painter.strokeCount, painter.impactCount), (0, 1, 1))
        # The pool paints the stroke into the new bricks
        self.pool.Update(NOW)
        # The table was taken again for 19 bricks per axis, so 5^3 top-level entries
        self.assertEqual(self.used("TableWords"), HEADER_WORDS + 5 ** 3 + MESH_ENTRY_WORDS)
        self.assertGreater(painter.brickCount, 0)
        self.assertEqual(self.used("StrokesWaiting"), 0)

    def test_droppingTheLayoutClearsThePaint(self):
        painter = make_painter()
        self.impact(painter, (20.0, 20.0))
        painter.metresPerUnit = 0.0
        self.assertEqual((painter.brickCount, painter.strokeCount, painter.impactCount), (0, 0, 0))
        self.pool.Update(NOW)
        self.assertEqual(self.used("TableWords"), 0)

    def test_eachPainterTakesItsOwnTableOnItsFirstPaint(self):
        first = make_painter()
        second = make_painter((APART, 0.0, 0.0))
        self.pool.Update(NOW)
        self.assertEqual(self.used("TableWords"), 0)
        self.impact(first, (20.0, 20.0))
        self.impact(first, (40.0, 40.0))
        self.assertEqual(self.used("TableWords"), TABLE_WORDS)
        self.impact(second, (20.0, 20.0))
        self.assertEqual(self.used("TableWords"), 2 * TABLE_WORDS)


class TestPainterSegments(PainterTestCase):
    """A segment is kept where it reaches the bounds. Until the bounds are known it waits, and is painted at the first
    pool update that has them."""

    def test_segmentPastTheBoundsPaintsUpToTheirEdge(self):
        leaving = make_painter()
        ending = make_painter((APART, 0.0, 0.0))
        # Past the bounds' face at 64 along x, and to 63
        self.assertTrue(self.paint(leaving, (20.0, 20.0), (100.0, 20.0)))
        self.paint(ending, (20.0, 20.0), (63.0, 20.0))
        self.assertEqual(leaving.brickCount, ending.brickCount)

    def test_segmentWaitsForTheBounds(self):
        painter = trinity.Tr2Painter()
        point = on_bottom(painter, brick_centre(2))
        self.assertFalse(painter.PaintSegment(point, point, self.brush))
        painter.metresPerUnit = 1.0
        painter.boundsMax = (64.0, 64.0, 64.0)
        self.assertEqual(painter.strokeCount, 0)
        self.pool.Update(NOW)
        self.assertEqual((painter.strokeCount, painter.brickCount), (1, 1))

    def test_clearDropsTheWaitingSegments(self):
        painter = trinity.Tr2Painter()
        point = on_bottom(painter, brick_centre(2))
        painter.PaintSegment(point, point, self.brush)
        painter.Clear()
        painter.metresPerUnit = 1.0
        painter.boundsMax = (64.0, 64.0, 64.0)
        self.pool.Update(NOW)
        self.assertEqual(painter.strokeCount, 0)


class TestPainterDefaults(PainterTestCase):
    def test_defaultsAreLeftToTheOwner(self):
        painter = trinity.Tr2Painter()
        self.assertEqual((tuple(painter.boundsMin), tuple(painter.boundsMax), painter.metresPerUnit),
                         ((0.0, 0.0, 0.0), (0.0, 0.0, 0.0), 0.0))
        self.assertEqual(painter.texelSize, 1.0)


class TestPainterVisibility(PainterTestCase):
    """Strokes go into the bricks only while their painter is shown, and a hidden painter, or one without paint, frees its
    table and bricks. When the pool runs out of slots it takes the bricks of the shown painter smallest on screen, if
    clearly smaller than the one that needs them."""

    def test_hiddenPainterKeepsItsStrokesWaiting(self):
        painter = make_painter()
        painter.TestReportVisibility(False)
        self.impact(painter, brick_centre(2))
        self.assertEqual((painter.strokeCount, painter.brickCount), (1, 0))
        self.assertEqual(self.used("StrokesWaiting"), 1)
        painter.TestReportVisibility(True)
        self.pool.Update(NOW)
        self.assertEqual(painter.brickCount, 1)
        self.assertEqual(self.used("StrokesWaiting"), 0)

    def test_waitingStrokeThatExpiresIsNeverPainted(self):
        painter = make_painter()
        painter.TestReportVisibility(False)
        self.impact(painter, brick_centre(2))
        self.pool.Update(NOW + 61.0)
        painter.TestReportVisibility(True)
        self.pool.Update(NOW + 62.0)
        self.assertEqual((painter.strokeCount, painter.brickCount, self.used("Segments")), (0, 0, 0))

    def test_hiddenPainterFreesItsTableAndBricks(self):
        painter = make_painter()
        self.paint(painter, brick_centre(1), brick_centre(2))
        self.assertEqual(painter.brickCount, 2)
        painter.TestReportVisibility(False)
        self.pool.Update(NOW)
        self.assertEqual((painter.brickCount, painter.bufferIndex), (0, 0))
        for name in ("StainBricks", "Nodes", "TableWords"):
            self.assertEqual(self.used(name), 0, name)
        # Its stroke is kept, waiting to go into the bricks again
        self.assertEqual((painter.strokeCount, self.used("StrokesWaiting")), (1, 1))

    def test_hiddenPainterPaintsItsStrokesAgainOnceShown(self):
        painter = make_painter()
        self.paint(painter, brick_centre(1), brick_centre(5))
        painter.TestReportVisibility(False)
        self.pool.Update(NOW)
        self.assertEqual(painter.brickCount, 0)
        painter.TestReportVisibility(True)
        self.pool.Update(NOW)
        self.assertEqual(painter.brickCount, 5)

    def test_painterWithoutPaintFreesItsTable(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        # Its stain lasts 60 s and its impact 10 s: after both, nothing is left to hold room for
        self.pool.Update(NOW + 61.0)
        self.assertEqual((painter.strokeCount, painter.impactCount, painter.bufferIndex), (0, 0, 0))
        for name in ("StainBricks", "Nodes", "TableWords"):
            self.assertEqual(self.used(name), 0, name)

    def test_fullPoolTakesTheBricksOfTheSmallestShownPainter(self):
        # Two bricks, each with its page, and four units more
        self.setCapacities(8, 4096, 16)
        # Under a metre a pixel: all at level 0
        near, far, further = (make_painter((i * APART, 0.0, 0.0)) for i in range(3))
        for painter, metresPerPixel, pixels in ((near, 0.25, 400.0), (far, 0.5, 200.0), (further, 0.75, 100.0)):
            painter.TestReportVisibility(True, metresPerPixel, pixels)
        self.impact(further, brick_centre(1))
        self.impact(far, brick_centre(1))
        # Four bricks and their two pages: two units more than are free
        self.paint(near, brick_centre(1), brick_centre(4))
        self.assertEqual((near.brickCount, far.brickCount, further.brickCount), (4, 1, 0))
        self.assertEqual((self.used("DroppedPainterBricks"), self.used("Nodes")), (1, 3))
        # It keeps its stroke, which waits for room at the next update: the painters holding bricks are bigger on screen
        self.assertEqual((further.strokeCount, self.used("StrokesWaiting")), (1, 1))
        self.pool.Update(NOW)
        self.assertEqual((further.brickCount, self.used("StrokesWaitingForRoom")), (0, 1))

    def test_waitingPainterTakesBricksOnceClearlyBigger(self):
        # A brick and its page
        self.setCapacities(2, 4096, 16)
        first = make_painter()
        second = make_painter((APART, 0.0, 0.0))
        first.TestReportVisibility(True, 0.5, 200.0)
        second.TestReportVisibility(True, 0.75, 100.0)
        self.impact(first, brick_centre(1))
        self.impact(second, brick_centre(1))
        self.assertEqual((first.brickCount, second.brickCount, second.strokeCount), (1, 0, 1))
        # Twice as big on screen as the first: it gets the room, and the first's stroke waits in turn
        second.TestReportVisibility(True, 0.25, 400.0)
        self.pool.Update(NOW + 0.5)
        self.assertEqual((first.brickCount, second.brickCount, first.strokeCount), (0, 1, 1))

    def test_painterDoesntTakeBricksFromOneAboutAsBig(self):
        self.setCapacities(6, 4096, 16)
        far = make_painter()
        near = make_painter((APART, 0.0, 0.0))
        far.TestReportVisibility(True, 0.6, 100.0)
        near.TestReportVisibility(True, 0.5, 120.0)
        self.impact(far, brick_centre(1))
        # Under 1.5 times as big on screen: the bigger one waits with its fourth brick, as that needs a page too and the
        # four free units went to three bricks and their page
        self.paint(near, brick_centre(1), brick_centre(4))
        self.assertEqual((far.brickCount, near.brickCount, self.used("DroppedPainterBricks")), (1, 3, 0))
        self.assertEqual(self.used("StrokesWaitingForRoom"), 1)

    def test_smallerPainterWaitsRatherThanTakingABiggerOnesBricks(self):
        self.setCapacities(2, 4096, 16)
        near = make_painter()
        far = make_painter((APART, 0.0, 0.0))
        near.TestReportVisibility(True, 0.25, 400.0)
        far.TestReportVisibility(True, 0.5, 200.0)
        self.impact(near, brick_centre(1))
        self.impact(far, brick_centre(1))
        self.assertEqual((near.brickCount, far.brickCount, far.strokeCount), (1, 0, 1))
        self.assertEqual((self.used("DroppedPainterBricks"), self.used("StrokesWaitingForRoom")), (0, 1))


class TestPainterPoolCapacities(PainterTestCase):
    def test_capacitiesCantChangeWhilePainted(self):
        painter = make_painter()
        self.impact(painter, (20.0, 20.0))
        self.assertFalse(self.pool.SetCapacities(16, 4096, 16))
        painter.Clear()
        # Two bricks and their page, and one table
        self.setCapacities(3, TABLE_WORDS, 32)
        for i in (1, 2, 3):
            self.impact(painter, brick_centre(i))
        self.assertEqual(painter.brickCount, 2)
        second = make_painter((APART, 0.0, 0.0))
        self.impact(second, brick_centre(1))
        self.assertEqual((self.used("TableWords"), second.brickCount), (TABLE_WORDS, 0))

    def test_invalidCapacities(self):
        # No units; more than 2^27 words of buffer, in units (66 words each) or in the table
        for capacities in ((0, 4096, 16), (1 << 21, 4096, 16), (16, 1 << 27, 16)):
            self.assertFalse(self.pool.SetCapacities(*capacities), msg=str(capacities))

    def test_settingCapacitiesLeavesNothingToPaint(self):
        painter = make_painter()
        self.impact(painter, (20.0, 20.0))
        painter.Clear()
        self.setCapacities(16, 4096, 16)
        self.pool.Update(NOW)
        self.assertEqual((self.used("Segments"), self.used("StainBricks")), (0, 0))

    def test_painterOutOfSlotsKeepsItsBricksAndWaits(self):
        # Two bricks and their page
        self.setCapacities(3, 4096, 16)
        painter = make_painter()
        for i in (1, 2, 3):
            self.impact(painter, brick_centre(i))
        # The third stroke waits rather than taking another brick of the painter's, and keeps waiting
        self.assertEqual((painter.brickCount, self.used("StrokesWaitingForRoom")), (2, 1))
        self.pool.Update(NOW)
        self.assertEqual((painter.brickCount, self.used("StrokesWaiting")), (2, 1))

    def test_strokeWithoutANodeWaits(self):
        # A brick and its page, and one unit more
        self.setCapacities(3, 4096, 16)
        painter = make_painter()
        self.impact(painter, brick_centre(1))
        # In the next page along x: a page and a brick, with one unit left for them
        self.impact(painter, brick_centre(4))
        self.assertEqual((painter.brickCount, self.used("StrokesWaitingForRoom")), (1, 1))

    def test_painterWhoseTableDoesntFitKeepsItsPaintUntilThereIsRoom(self):
        self.setCapacities(1024, TABLE_WORDS + 4, 16)
        first = make_painter()
        second = make_painter((APART, 0.0, 0.0))
        self.impact(first, brick_centre(2))
        self.impact(second, brick_centre(2))
        self.assertEqual((first.brickCount, second.brickCount), (1, 0))
        self.assertEqual((second.strokeCount, second.impactCount), (1, 1))
        self.assertEqual(self.used("TableWords"), TABLE_WORDS)
        # Once there is room it takes a table and paints its stroke. A freed table is free again two updates later, as
        # objects may still draw with its offset until then.
        del first
        self.pool.Update(NOW)
        self.assertEqual(second.brickCount, 0)
        self.pool.Update(NOW)
        self.assertEqual(second.brickCount, 1)
        self.assertEqual(self.used("TableWords"), TABLE_WORDS)

    def test_stainTimes(self):
        for times in ((0.0, 10.0), (60.0, -1.0), (float("inf"), 10.0)):
            self.assertFalse(self.pool.SetStainTimes(*times), msg=str(times))
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        # The bricks hold expiries on the clock that maxStainTime sets
        self.assertFalse(self.pool.SetStainTimes(300.0, 10.0))
        # The fade time can change at any time
        self.assertTrue(self.pool.SetStainTimes(600.0, 10.0))
        self.assertEqual(self.pool.stainFadeTime, 10.0)
        painter.Clear()
        self.assertTrue(self.pool.SetStainTimes(300.0, 10.0))
        self.assertEqual(self.pool.maxStainTime, 300.0)

    def test_strokesBeyondTheFrameBudgetWaitForTheNextUpdate(self):
        painter = make_painter()
        point = on_bottom(painter, brick_centre(2))
        # 4096 strokes go into the bricks a frame. Of two types, so none continues the last.
        brushes = (self.brush, make_brush(stainType=2))
        for i in range(4100):
            painter.PaintSegment(point, point, brushes[i % 2])
        self.pool.Update(NOW)
        self.assertEqual(self.used("StrokesWaiting"), 4)
        self.pool.Update(NOW)
        self.assertEqual(self.used("StrokesWaiting"), 0)

    def test_frameBudgetGoesToThePainterBiggestOnScreenFirst(self):
        # Made first, but smaller on screen
        small = make_painter()
        big = make_painter((APART, 0.0, 0.0))
        small.TestReportVisibility(True, 0.5, 100.0)
        big.TestReportVisibility(True, 0.5, 400.0)
        point = on_bottom(small, brick_centre(2))
        small.PaintSegment(point, point, self.brush)
        # The frame's 4096 strokes. Of two types, so none continues the last.
        point = on_bottom(big, brick_centre(2))
        brushes = (self.brush, make_brush(stainType=2))
        for i in range(4096):
            big.PaintSegment(point, point, brushes[i % 2])
        self.pool.Update(NOW)
        self.assertEqual((big.brickCount, small.brickCount, self.used("StrokesWaiting")), (1, 0, 1))
        self.pool.Update(NOW)
        self.assertEqual((small.brickCount, self.used("StrokesWaiting")), (1, 0))


class TestPainterTree(PainterTestCase):
    """Larger bounds keep the texel and get levels of nodes between the top-level table and the pages. Only nodes on
    the way to a painted brick exist."""

    def test_depthGrowsWithTheBoundsNotTheTexel(self):
        self.assertEqual(make_painter().depth, 1)
        large = make_large_painter()
        self.assertEqual(large.depth, 4)
        self.assertEqual(large.texelSize, 1.0)
        # 11429 bricks per axis: nodes over 4096 bricks a side under 3^3 top-level entries
        huge = make_painter()
        huge.texelSize = 0.25
        huge.boundsMax = (20000.0, 20000.0, 20000.0)
        self.assertEqual(huge.depth, 6)

    def test_boundsTooLargeForTheTexelPaintNothing(self):
        # Float positions resolve a texel over at most 2^20 of them
        painter = make_painter()
        painter.boundsMax = (2e6, 64.0, 64.0)
        self.assertEqual(painter.depth, 0)
        self.assertFalse(self.impact(painter, brick_centre(2)))
        self.assertEqual((painter.strokeCount, painter.impactCount), (0, 0))

    def test_brickTakesANodeOnEachLevel(self):
        painter = make_large_painter()
        self.impact(painter, brick_centre(2))
        self.assertEqual(painter.brickCount, 1)
        self.assertEqual(self.used("Nodes"), 4)
        self.assertEqual(self.used("TableWords"), HEADER_WORDS + 3 ** 3 + MESH_ENTRY_WORDS)

    def test_bricksShareTheNodesAboveThem(self):
        painter = make_large_painter()
        self.impact(painter, brick_centre(2))
        # Another page (bricks 8-11) under the same nodes
        self.impact(painter, brick_centre(10))
        self.assertEqual(self.used("Nodes"), 5)
        # Under another top-level entry: a node on each level of its own
        self.impact(painter, brick_centre(260))
        self.assertEqual(self.used("Nodes"), 9)

    def test_smallStainOnAHugePainterTakesOneBrick(self):
        painter = make_painter()
        painter.texelSize = 0.25
        painter.boundsMax = (20000.0, 20000.0, 20000.0)
        # 1.75 units a brick; a stain of 0.5 under a brick's centre stays in it
        centre = 0.875 + 1.75 * 3000
        self.impact(painter, (centre, centre), make_brush(stainRadius=0.5))
        self.assertEqual(painter.brickCount, 1)
        self.assertEqual(self.used("Nodes"), 6)

    def test_expiryFreesTheNodesItEmpties(self):
        painter = make_large_painter()
        self.impact(painter, brick_centre(2), make_brush(stainTime=30.0))
        self.impact(painter, brick_centre(10))
        self.pool.Update(NOW + 31.0)
        # Brick 2's page went; the nodes above still hold brick 10's
        self.assertEqual((painter.brickCount, self.used("Nodes")), (1, 4))
        self.pool.Update(NOW + 61.0)
        self.assertEqual((painter.brickCount, self.used("Nodes")), (0, 0))

    def test_clearFreesEveryNode(self):
        painter = make_large_painter()
        self.impact(painter, brick_centre(2))
        self.impact(painter, brick_centre(260))
        self.assertEqual(self.used("Nodes"), 8)
        painter.Clear()
        self.assertEqual(painter.brickCount, 0)
        self.pool.Update(NOW)
        for name in ("StainBricks", "Nodes", "TableWords"):
            self.assertEqual(self.used(name), 0, name)

    def test_strokeWithoutNodesForItsWayWaitsWhole(self):
        # The first brick takes four nodes and its own unit
        self.setCapacities(8, 4096, 16)
        painter = make_large_painter()
        self.impact(painter, brick_centre(2))
        # Needs three nodes and a brick, and three units are free: none is taken, and the stroke waits
        self.impact(painter, brick_centre(70))
        self.assertEqual((painter.brickCount, self.used("Nodes"), self.used("StainBricks")), (1, 4, 1))
        self.assertEqual(self.used("StrokesWaitingForRoom"), 1)


class TestPainterLod(PainterTestCase):
    """The texel is texelSize * 2^level, at the coarsest level whose texel spans at most the pool's texelPixels pixels
    at the reported metres per pixel, taken at the next update either way. Pool time only moves with pool.Update."""

    def report(self, painter, metresPerPixel, now):
        """Reports metresPerPixel, then updates at now."""
        painter.TestReportVisibility(True, metresPerPixel)
        self.pool.Update(now)

    def test_levelFollowsTheMetresPerPixel(self):
        self.assertEqual(trinity.Tr2Painter().texel, 0.0)
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        self.assertEqual((painter.level, painter.texel), (0, 1.0))
        # log2(5) = 2.32: 4 m texels span under a pixel at 5 m a pixel
        self.report(painter, 5.0, NOW)
        self.assertEqual((painter.level, painter.texel), (2, 4.0))
        # At most level 8
        self.report(painter, 1e6, NOW + 2.0)
        self.assertEqual((painter.level, painter.texel), (8, 256.0))
        # Under a metre a pixel, level 0
        painter.TestReportVisibility(True, 0.5)
        self.pool.Update(NOW + 4.0)
        self.assertEqual((painter.level, painter.texel), (0, 1.0))

    def test_goesCoarserAndFinerAtOnce(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        self.report(painter, 5.0, NOW)
        self.assertEqual(painter.level, 2)
        # log2(2.5) = 1.32
        self.report(painter, 2.5, NOW + 0.1)
        self.assertEqual(painter.level, 1)

    def test_levelIsTheSameWhicheverSideItIsReachedFrom(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        # log2(4.5) = 2.17: level 2, from level 0 and from level 6
        self.report(painter, 4.5, NOW)
        self.assertEqual(painter.level, 2)
        self.report(painter, 100.0, NOW + 0.1)
        self.assertEqual(painter.level, 6)
        self.report(painter, 4.5, NOW + 0.2)
        self.assertEqual(painter.level, 2)

    def test_levelChangeKeepsTheStrokesAndPaintsThemAgain(self):
        painter = make_painter()
        self.paint(painter, brick_centre(1), brick_centre(5))
        self.assertEqual((painter.brickCount, painter.strokeCount), (5, 1))
        # 4 m texels, so 28 m a brick: the segment, from 10.5 to 38.5 along x, reaches bricks 0 and 1
        self.report(painter, 5.0, NOW)
        self.assertEqual((painter.level, painter.brickCount, painter.strokeCount), (2, 2, 1))
        # The table is taken again for level 2's: 3 bricks per axis, under one top-level entry
        expected = {"StainBricks": 2, "Nodes": 1, "StrokesWaiting": 0,
                    "TableWords": HEADER_WORDS + 1 + MESH_ENTRY_WORDS}
        for name, used in expected.items():
            self.assertEqual(self.used(name), used, name)
        painter.TestReportVisibility(True, 0.5)
        self.pool.Update(NOW + 2.0)
        self.assertEqual((painter.level, painter.brickCount, painter.strokeCount), (0, 5, 1))
        self.assertEqual(self.used("TableWords"), TABLE_WORDS)

    def test_layoutChangeKeepsTheLevel(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        self.report(painter, 5.0, NOW)
        painter.boundsMax = (128.0, 128.0, 128.0)
        self.assertEqual((painter.level, painter.texel, painter.strokeCount), (2, 4.0, 1))
        self.pool.Update(NOW + 2.0)
        self.assertEqual((painter.level, painter.brickCount), (2, 1))

    def test_hiddenPainterFollowsTheMetresPerPixel(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        self.report(painter, 5.0, NOW)
        self.assertEqual(painter.level, 2)
        painter.TestReportVisibility(False, 1.0)
        self.pool.Update(NOW + 2.0)
        self.assertEqual(painter.level, 0)
        # Without a measure, the last one
        painter.TestReportVisibility(False)
        self.pool.Update(NOW + 2.5)
        self.assertEqual(painter.level, 0)

    def test_texelPixelsScalesTheLevel(self):
        for value in (0.0, -1.0, float("inf"), float("nan")):
            self.assertFalse(self.pool.SetTexelPixels(value), msg=str(value))
        self.assertEqual(self.pool.texelPixels, DEFAULT_TEXEL_PIXELS)
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        # A texel may span 4 pixels, 5 m at 1.25 m a pixel: 4 m texels
        self.pool.SetTexelPixels(4.0)
        self.assertEqual(self.pool.texelPixels, 4.0)
        self.report(painter, 1.25, NOW)
        self.assertEqual(painter.level, 2)

    def test_stainSmallerThanTheTexelReachesTheNearestTexel(self):
        tiny = make_brush(stainRadius=0.01)
        painter = make_painter()
        self.impact(painter, brick_centre(2), tiny)
        self.assertEqual(painter.brickCount, 1)
        # 0.3 units past texel 14 along x, which bricks 1 and 2 share: raised to 0.87 of a texel, the stain reaches it
        # there, so both take it
        other = make_painter((APART, 0.0, 0.0))
        self.impact(other, (14.3, 10.5), tiny)
        self.assertEqual(other.brickCount, 2)


class TestPainterFadeOut(PainterTestCase):
    """The painters share 3/4 of the units, biggest on screen first: each takes the finest level that fits in what is left.
    The pool's fadeOutPixels is the size on screen, as the owners report it, at or below which they fade their paint out:
    that of the first painter that doesn't fit at any level."""

    def test_noFadeOutWhileThePaintFits(self):
        painter = make_painter()
        painter.TestReportVisibility(True, 0.5, 100.0)
        self.impact(painter, brick_centre(2))
        self.pool.Update(NOW)
        self.assertEqual(self.pool.fadeOutPixels, 0.0)

    def test_smallestOnScreenFadeOutFirst(self):
        # Eight units: each painter wants two, a brick and its page
        self.setCapacities(8, 4096, 16)
        painters = [make_painter((i * APART, 0.0, 0.0)) for i in range(4)]
        for painter, pixels in zip(painters, (400.0, 300.0, 200.0, 100.0)):
            painter.TestReportVisibility(True, 0.5, pixels)
            self.impact(painter, brick_centre(1))
        self.pool.Update(NOW)
        # The three biggest want six units, 3/4 of the pool; the smallest would take them past it
        self.assertEqual(self.pool.fadeOutPixels, 100.0)

    def test_hiddenPainterWantsTheUnitsOfItsLevel(self):
        # Eight units: five bricks and their two pages take seven, past 3/4 of the pool
        self.setCapacities(8, 4096, 16)
        painter = make_painter()
        painter.TestReportVisibility(True, 0.5, 100.0)
        self.paint(painter, brick_centre(1), brick_centre(5))
        self.assertEqual(painter.brickCount, 5)
        painter.TestReportVisibility(False, 0.5, 100.0)
        self.pool.Update(NOW + 0.1)
        self.assertEqual((painter.level, self.pool.fadeOutPixels), (1, 0.0))
        painter.TestReportVisibility(False, 5.0, 100.0)
        self.pool.Update(NOW + 0.2)
        self.pool.Update(NOW + 0.3)
        self.assertEqual(painter.level, 2)
        self.assertEqual(self.pool.fadeOutPixels, 0.0)

    def test_painterTooBigForItsLevelTakesACoarserOne(self):
        # As above, shown: at level 1 the stroke, from 7.5 to 41.5 along x, reaches three bricks of 14 units in a page
        self.setCapacities(8, 4096, 16)
        painter = make_painter()
        painter.TestReportVisibility(True, 0.5, 100.0)
        self.paint(painter, brick_centre(1), brick_centre(5))
        for _ in range(4):
            self.pool.Update(NOW)
            self.assertEqual((painter.level, painter.brickCount, self.pool.fadeOutPixels), (1, 3, 0.0))
        # Painted once at each level
        self.assertEqual(self.used("Segments"), 2)

    def test_levelIsStableWhenTheFinerOneTakesOverFourTimesTheUnits(self):
        # The stain takes 299 units at level 0 and 57 at level 1. 3/4 of the pool is 255: under 299, but over 4 x 57.
        self.setCapacities(340, 4096, 16)
        painter = make_painter()
        painter.TestReportVisibility(True, 0.5, 100.0)
        self.impact(painter, (32.0, 32.0), make_brush(stainRadius=31.0))
        self.assertEqual(painter.level, 0)
        for _ in range(4):
            self.pool.Update(NOW)
            self.assertEqual((painter.level, self.pool.fadeOutPixels), (1, 0.0))
            self.assertEqual(self.used("StainBricks") + self.used("Nodes"), 57)
        self.assertEqual(self.used("Segments"), 2)

    def test_paintersOfTheSameHugeSizeBothStayShown(self):
        # Seven units each at level 0, and 3/4 of the pool is 12: the second takes level 1, with three bricks and a page
        self.setCapacities(16, 4096, 16)
        painters = [make_painter((i * APART, 0.0, 0.0)) for i in range(2)]
        for painter in painters:
            # As from inside the owner's bounding sphere
            painter.TestReportVisibility(True, 0.5, 3.4e38)
            self.paint(painter, brick_centre(1), brick_centre(5))
        for _ in range(4):
            self.pool.Update(NOW)
            self.assertEqual(self.pool.fadeOutPixels, 0.0)
            self.assertEqual(sorted((painter.level, painter.brickCount) for painter in painters), [(0, 5), (1, 3)])

    def test_jumpToAFineLevelKeepsASmallStain(self):
        painter = make_painter()
        painter.TestReportVisibility(True, 1000.0, 10.0)
        self.impact(painter, brick_centre(2))
        self.assertEqual((painter.level, painter.brickCount), (8, 1))
        # Hidden, what it wants at level 0 is only an estimate, far too high: it takes a coarser level, and doesn't fade out
        painter.TestReportVisibility(False, 0.5, 3.4e38)
        for _ in range(3):
            self.pool.Update(NOW)
            self.assertEqual((painter.level, self.pool.fadeOutPixels), (4, 0.0))
        # Once shown and painted, it wants the two units it holds, and goes on to level 0
        painter.TestReportVisibility(True, 0.5, 3.4e38)
        for level in (4, 0, 0):
            self.pool.Update(NOW)
            self.assertEqual((painter.level, painter.brickCount, self.pool.fadeOutPixels), (level, 1, 0.0))


class TestPainterPalette(PainterTestCase):
    """A brick's texels index a palette of 3 stains, each a type and the 5 s step of the stain clock it expires at
    (maxStainTime 600 / 120). A stain takes the entry that holds it, else an empty or expired one; when all 3 are live
    it shares the entry of its type that expires last, else takes the one that expires soonest. Each test paints one
    brick."""

    def paintStain(self, painter, now=NOW, **kwargs):
        self.impact(painter, brick_centre(2), make_brush(**kwargs), now=now)

    def test_fourthTypeEvictsAnEntry(self):
        painter = make_painter()
        for stainType in range(1, 4):
            self.paintStain(painter, stainType=stainType)
        self.assertEqual((self.used("PaletteEvictions"), self.used("PaletteMerges")), (0, 0))
        self.paintStain(painter, stainType=4)
        self.assertEqual((self.used("PaletteEvictions"), self.used("PaletteMerges")), (1, 0))
        self.assertEqual(painter.brickCount, 1)

    def test_sameTypeAtManyStepsSharesAnEntry(self):
        painter = make_painter()
        # Expiring 10 s apart, so at 4 steps of their own
        for i in range(1, 5):
            self.paintStain(painter, stainTime=10.0 * i)
        self.assertEqual((self.used("PaletteMerges"), self.used("PaletteEvictions")), (1, 0))
        self.assertEqual(painter.brickCount, 1)

    def test_expiredEntriesAreReusedWithoutEvicting(self):
        painter = make_painter()
        for stainType in range(1, 3):
            self.paintStain(painter, stainType=stainType, stainTime=10.0)
        # Keeps the brick until NOW + 100
        self.paintStain(painter, stainType=3, stainTime=100.0)
        self.pool.Update(NOW + 20.0)
        self.assertEqual(painter.brickCount, 1)
        # 2 new types take the 2 expired entries
        for stainType in range(4, 6):
            self.paintStain(painter, now=NOW + 20.0, stainType=stainType)
        self.assertEqual((self.used("PaletteEvictions"), self.used("PaletteMerges")), (0, 0))
        # The palette is full again
        self.paintStain(painter, now=NOW + 20.0, stainType=6)
        self.assertEqual(self.used("PaletteEvictions"), 1)


if __name__ == "__main__":
    unittest.main()
