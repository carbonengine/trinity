# Copyright © 2026 CCP ehf.

"""Tr2Painter, Tr2PainterPool, Tr2Brush and Tr2BrushStroke, the GPU-written painter: the CPU side only, which casts
the strokes' rays, keeps strokes and impacts, works out the bricks a stroke reaches and gives them nodes and slots. The
Splat pass that writes the texels doesn't run on the stub, and impacts are only drawn by shaders, so these tests count
strokes, impacts, bricks, nodes and slots instead of sampling paint.

The pool paints in world space, where a stroke's beam first meets a painter's surface. These painters have no owner, so
their object space is world space, and their surface is their bounds box: most tests cast rays up +z at its bottom
face, which paints the bottom layer of bricks. Tests that paint more than one painter place them APART."""

import unittest

import blue
import trinity

DEFAULT_CAPACITIES = (16384, 16384, 1 << 20, 4096)
CAPACITY_STATS = ("stainBricksCapacity", "nodesCapacity", "tableWordsCapacity", "impactsCapacity")
DEFAULT_STAIN_TIMES = (600.0, 30.0)
DEFAULT_TEXEL_PIXELS = 1.0
HEADER_WORDS = 10
# A mesh's entry: a painter with a table holds at least its owner's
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
UP = (0.0, 0.0, 1.0)
DOWN = (0.0, 0.0, -1.0)
# Rays up +z start this far below the painter's bottom face
BELOW = 100.0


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


def make_stroke(start, direction=UP, end=None, endDirection=None):
    """A stroke whose beam moves from start to end, pointing along direction, then endDirection; without them it
    doesn't move."""
    stroke = trinity.Tr2BrushStroke()
    stroke.startPosition = start
    stroke.startDirection = direction
    stroke.endPosition = start if end is None else end
    stroke.endDirection = direction if endDirection is None else endDirection
    return stroke


def offset(origin, position):
    return tuple(o + p for o, p in zip(origin, position))


def under(painter, point):
    """Where a ray up +z starts that meets the painter's bottom face at point, (x, y) from its boundsMin."""
    return offset(painter.boundsMin, (point[0], point[1], -BELOW))


def make_painter(origin=(0.0, 0.0, 0.0)):
    """One texel per unit, so a brick spans 7 units and a page of 4^3 bricks 28. Its bounds span 64 units from origin."""
    painter = trinity.Tr2Painter()
    painter.texelSize = 1.0
    painter.metresPerUnit = 1.0
    painter.boundsMin = origin
    painter.boundsMax = offset(origin, (64.0, 64.0, 64.0))
    return painter


def make_large_painter():
    """As make_painter, over 4000 units: 572 bricks per axis, too many for pages alone, or one level of nodes over
    them, under a top-level table of at most 2^15 entries. Two levels of nodes come between (depth 3): the table's 9^3
    entries each cover 64 bricks a side, a node below them 16, and a page 4."""
    painter = make_painter()
    painter.boundsMax = (4000.0, 4000.0, 4000.0)
    return painter


def brick_centre(i, j=1):
    """The point of the bottom face under the centre of brick (i, j, 0); make_brush's stain reaches 3 units, so a
    stroke there paints that brick only."""
    return (3.5 + 7.0 * i, 3.5 + 7.0 * j)


class PainterTestCase(unittest.TestCase):
    def setUp(self):
        self.pool = trinity.GetPainterPool()
        # Forgets earlier tests' paint, then sets the paint time
        self.pool.Update(AFTER_ALL_PAINT)
        self.pool.Update(NOW)
        self.brush = make_brush()
        self.before = self.pool.GetStats()

    def tearDown(self):
        stats = self.pool.GetStats()
        if tuple(stats[name] for name in CAPACITY_STATS) != DEFAULT_CAPACITIES:
            self.pool.SetCapacities(*DEFAULT_CAPACITIES)
        if (self.pool.maxStainTime, self.pool.stainFadeTime) != DEFAULT_STAIN_TIMES:
            self.pool.SetStainTimes(*DEFAULT_STAIN_TIMES)
        if self.pool.texelPixels != DEFAULT_TEXEL_PIXELS:
            self.pool.SetTexelPixels(DEFAULT_TEXEL_PIXELS)

    def setCapacities(self, *capacities):
        self.pool.SetCapacities(*capacities)
        self.before = self.pool.GetStats()

    def used(self, name):
        """How much a pool stat has grown since setUp."""
        return self.pool.GetStats()[name] - self.before[name]

    def paint(self, painter, p0, p1, brush=None, age=0.0, now=NOW):
        """Paints a stroke through the pool whose beam points up +z and moves from under p0 to under p1, points of the
        painter's bottom face, and updates the pool, which puts the strokes into the bricks.
        :return: How many painters kept an impact or a stroke."""
        stroke = make_stroke(under(painter, p0), end=under(painter, p1))
        painted = self.pool.PaintRay(stroke, self.brush if brush is None else brush, age)
        self.pool.Update(now)
        return painted

    def impact(self, painter, point, brush=None, age=0.0, now=NOW):
        return self.paint(painter, point, point, brush, age, now)


class TestPainter(PainterTestCase):
    def test_painterWithoutBoundsIsSkipped(self):
        painter = trinity.Tr2Painter()
        self.assertEqual(self.impact(painter, (1.0, 1.0)), 0)
        self.assertEqual((painter.strokeCount, painter.impactCount), (0, 0))

    def test_paintRejectsBadArguments(self):
        painter = make_painter()
        start = under(painter, (20.0, 20.0))
        # The directions are zero until set
        badStrokes = [None, trinity.Tr2BrushStroke(), make_stroke((float("nan"), 20.0, -100.0)),
                      make_stroke(start, (0.0, 0.0, 0.0)), make_stroke(start, (0.0, float("inf"), 1.0))]
        for stroke in badStrokes:
            for paint in (self.pool.PaintRay, painter.PaintLocalRay):
                with self.assertRaises(ValueError):
                    paint(stroke, self.brush)
        stroke = make_stroke(start)
        with self.assertRaises(ValueError):
            self.pool.PaintRay(stroke, None)
        with self.assertRaises(ValueError):
            self.pool.PaintRay(stroke, self.brush, float("nan"))
        for name in ("brushType", "stainType"):
            for value in (-1, 256):
                with self.assertRaises(ValueError, msg=(name, value)):
                    self.pool.PaintRay(stroke, make_brush(**{name: value}))
        self.assertEqual((painter.strokeCount, painter.impactCount), (0, 0))

    def test_spaceObjectsAndEffectRootsTakeAPainter(self):
        for owner in (trinity.EveShip2(), trinity.EveEffectRoot2()):
            painter = make_painter()
            owner.painter = painter
            self.assertEqual(owner.painter, painter)
            owner.painter = None
            self.assertIsNone(owner.painter)

    def test_strokesGoIntoTheBricksAtTheNextUpdate(self):
        painter = make_painter()
        self.pool.PaintRay(make_stroke(under(painter, brick_centre(2))), self.brush)
        self.assertEqual((painter.strokeCount, painter.impactCount, painter.brickCount), (1, 1, 0))
        self.assertEqual(self.used("strokesWaiting"), 1)
        self.pool.Update(NOW)
        self.assertEqual(painter.brickCount, 1)
        self.assertEqual(self.used("strokesWaiting"), 0)

    def test_updateSetsTheBlueStatistics(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        stats = self.pool.GetStats()
        for name, key in (("Painters", "painters"), ("StainBricks", "stainBricksUsed"), ("Nodes", "nodesUsed"),
                          ("TableWords", "tableWordsUsed"), ("Strokes", "strokes"),
                          ("StrokesWaiting", "strokesWaiting")):
            statistic = blue.statistics.Find("Trinity/Painter/" + name)
            self.assertIsNotNone(statistic, name)
            self.assertEqual(statistic.value, stats[key], name)

    def test_impactAtABrickCentrePaintsThatBrick(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        self.assertEqual(painter.brickCount, 1)
        for name in ("stainBricksUsed", "nodesUsed", "segmentsQueued", "segmentsTotal", "painters", "strokes"):
            self.assertEqual(self.used(name), 1, name)
        self.assertEqual(self.used("tableWordsUsed"), TABLE_WORDS)

    def test_impactAtABrickCornerPaintsTheFourBricksAroundIt(self):
        painter = make_painter()
        # 1 unit from (21, 21), where bricks 2 and 3 meet along x and y
        self.impact(painter, (20.0, 20.0))
        self.assertEqual(painter.brickCount, 4)
        self.assertEqual(self.used("nodesUsed"), 1)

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
        self.assertEqual(self.used("stainBricksUsed"), 4)
        self.assertEqual(self.used("segmentsQueued"), 2)

    def test_rayThatMissesTheBoundsLeavesNothing(self):
        painter = make_painter()
        self.assertEqual(self.impact(painter, (200.0, 200.0)), 0)
        self.assertEqual((painter.strokeCount, painter.impactCount, painter.brickCount), (0, 0, 0))
        # Nor does the painter take a table
        self.assertEqual((self.used("segmentsQueued"), self.used("tableWordsUsed")), (0, 0))

    def test_brushWithoutStainKeepsNoStroke(self):
        painter = make_painter()
        for brush in (make_brush(stainType=0), make_brush(stainRadius=0.0), make_brush(stainTime=0.0)):
            self.impact(painter, brick_centre(2), brush)
        self.assertEqual((painter.strokeCount, painter.brickCount, painter.impactCount), (0, 0, 3))

    def test_brushWithoutImpactKeepsNoImpact(self):
        painter = make_painter()
        for brush in (make_brush(radius=0.0), make_brush(time=0.0)):
            self.impact(painter, brick_centre(2), brush)
        self.assertEqual((painter.impactCount, painter.strokeCount, painter.brickCount), (0, 2, 1))

    def test_impactEndsAfterItsTime(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2), make_brush(brushType=3))
        self.pool.Update(NOW + 9.0)
        self.assertEqual(painter.impactCount, 1)
        self.pool.Update(NOW + 11.0)
        self.assertEqual(painter.impactCount, 0)
        # The stain stays
        self.assertEqual(painter.brickCount, 1)

    def test_stainExpiresAndFreesItsBrick(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        self.pool.Update(NOW + 59.0)
        self.assertEqual((painter.strokeCount, painter.brickCount), (1, 1))
        self.pool.Update(NOW + 61.0)
        self.assertEqual((painter.strokeCount, painter.brickCount), (0, 0))
        for name in ("stainBricksUsed", "nodesUsed"):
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
        self.assertEqual(self.used("nodesUsed"), 1)
        # A page holds bricks 0 to 3 on each axis
        self.impact(painter, brick_centre(4))
        self.assertEqual(self.used("nodesUsed"), 2)

    def test_clearFreesEverything(self):
        painter = make_painter()
        # Bricks 1 to 8 along x, in the pages of bricks 0-3, 4-7 and 8-11
        self.paint(painter, brick_centre(1), brick_centre(8))
        self.assertEqual(self.used("nodesUsed"), 3)
        painter.Clear()
        self.assertEqual((painter.brickCount, painter.strokeCount, painter.impactCount, painter.bufferIndex), (0, 0, 0, 0))
        for name in ("stainBricksUsed", "nodesUsed", "tableWordsUsed"):
            self.assertEqual(self.used(name), 0, name)
        # It paints as before
        self.impact(painter, brick_centre(2))
        self.assertEqual(painter.brickCount, 1)

    def test_deletingThePainterFreesEverything(self):
        painter = make_painter()
        self.paint(painter, brick_centre(1), brick_centre(8))
        del painter
        for name in ("stainBricksUsed", "nodesUsed", "tableWordsUsed", "painters", "strokes"):
            self.assertEqual(self.used(name), 0, name)

    def test_changingTheLayoutClearsThePaint(self):
        painter = make_painter()
        self.impact(painter, (20.0, 20.0))
        painter.texelSize = 0.5
        self.assertEqual((painter.brickCount, painter.strokeCount, painter.impactCount), (0, 0, 0))
        self.assertEqual(self.used("tableWordsUsed"), 0)

    def test_eachPainterTakesItsOwnTableOnItsFirstPaint(self):
        first = make_painter()
        second = make_painter((APART, 0.0, 0.0))
        self.assertEqual(self.used("tableWordsUsed"), 0)
        self.impact(first, (20.0, 20.0))
        self.impact(first, (40.0, 40.0))
        self.assertEqual(self.used("tableWordsUsed"), TABLE_WORDS)
        self.impact(second, (20.0, 20.0))
        self.assertEqual(self.used("tableWordsUsed"), 2 * TABLE_WORDS)


class TestPainterRays(PainterTestCase):
    """The pool paints a stroke where its beam first meets a painter's surface, through the owner's transform as of its
    last update. The beam is cast more often where it crosses an edge, and the hits on a painter are painted as segments
    between them."""

    def test_rayPaintsOnlyTheNearestPainter(self):
        lower = make_painter()
        upper = make_painter((0.0, 0.0, 100.0))
        # Up from below, the ray meets the lower painter first; down from above, the upper one
        self.assertEqual(self.pool.PaintRay(make_stroke((20.0, 20.0, -100.0), UP), self.brush), 1)
        self.assertEqual([p.strokeCount for p in (lower, upper)], [1, 0])
        self.assertEqual(self.pool.PaintRay(make_stroke((20.0, 20.0, 300.0), DOWN), self.brush), 1)
        self.assertEqual([p.strokeCount for p in (lower, upper)], [1, 1])

    def test_rayFromInsideTheBoxPaintsNothingAndIsBlocked(self):
        lower = make_painter()
        upper = make_painter((0.0, 0.0, 100.0))
        # It meets the lower painter's top face from behind, before the upper painter's bottom face
        self.assertEqual(self.pool.PaintRay(make_stroke((20.0, 20.0, 20.0), UP), self.brush), 0)
        self.assertEqual([p.strokeCount for p in (lower, upper)], [0, 0])

    def test_beamThatLeavesAPainterPaintsUpToItsEdge(self):
        leaving = make_painter()
        ending = make_painter((APART, 0.0, 0.0))
        # Past the bounds' face at 64 along x, and to 63
        self.assertEqual(self.paint(leaving, (20.0, 20.0), (100.0, 20.0)), 1)
        self.paint(ending, (20.0, 20.0), (63.0, 20.0))
        self.assertEqual(leaving.brickCount, ending.brickCount)

    def test_beamFromOnePainterToAnotherPaintsBoth(self):
        first = make_painter()
        # 36 units past the first along x
        second = make_painter((100.0, 0.0, 0.0))
        self.assertEqual(self.paint(first, (40.0, 20.0), (120.0, 20.0)), 2)
        self.assertGreater(first.strokeCount, 0)
        self.assertGreater(second.strokeCount, 0)

    def test_paintGoesThroughTheOwnersTransform(self):
        ship = trinity.EveShip2()
        ship.modelScale = 2.0
        painter = make_painter()
        ship.painter = painter
        # Up to brick_centre(7) in object space once the ship has updated; until then the painter takes world space as
        # its object space, where the ray passes beside the bounds
        stroke = make_stroke((105.0, 21.0, -BELOW))
        self.assertEqual(self.pool.PaintRay(stroke, self.brush), 0)
        scene = trinity.EveSpaceScene()
        scene.objects.append(ship)
        scene.UpdateScene(1)
        self.assertEqual(self.pool.PaintRay(stroke, self.brush), 1)
        self.assertEqual((painter.strokeCount, painter.impactCount), (1, 1))


class TestPainterLocalRays(PainterTestCase):
    """A painter's PaintLocalRay paints a stroke given in its owner's object space on that painter alone, once rays can
    be cast at its surface. Until then the stroke waits for a pool update that can."""

    def test_readyPainterPaintsAtOnce(self):
        painter = make_painter()
        painter.PaintLocalRay(make_stroke(under(painter, brick_centre(2))), self.brush)
        self.assertEqual((painter.strokeCount, painter.impactCount), (1, 1))
        self.pool.Update(NOW)
        self.assertEqual(painter.brickCount, 1)

    def test_otherPaintersDontBlockIt(self):
        lower = make_painter()
        upper = make_painter((0.0, 0.0, 100.0))
        # The lower painter is in the way, but only the upper one is cast at
        upper.PaintLocalRay(make_stroke((20.0, 20.0, -100.0)), self.brush)
        self.assertEqual([p.strokeCount for p in (lower, upper)], [0, 1])

    def test_strokeWaitsForTheBounds(self):
        painter = trinity.Tr2Painter()
        painter.PaintLocalRay(make_stroke(under(painter, brick_centre(2))), self.brush)
        painter.metresPerUnit = 1.0
        painter.boundsMax = (64.0, 64.0, 64.0)
        self.assertEqual(painter.strokeCount, 0)
        self.pool.Update(NOW)
        self.assertEqual((painter.strokeCount, painter.brickCount), (1, 1))

    def test_clearDropsTheWaitingStrokes(self):
        painter = trinity.Tr2Painter()
        painter.PaintLocalRay(make_stroke(under(painter, brick_centre(2))), self.brush)
        painter.Clear()
        painter.metresPerUnit = 1.0
        painter.boundsMax = (64.0, 64.0, 64.0)
        self.pool.Update(NOW)
        self.assertEqual(painter.strokeCount, 0)


class TestPainterOwnerLayout(PainterTestCase):
    """Bounds without volume and a metresPerUnit of 0, the defaults, are the owner's: the painter notes the owner's box
    and scale as the owner updates, and takes them at the pool's next update, once."""

    def update_owner(self, painter, radius=10.0, scale=2.0):
        """Puts `painter` on an EveEffectRoot2 whose box is the cube around a sphere of `radius` at its origin, scaled by
        `scale`, and updates the scene, then the pool.
        :return: The scene, which holds the owner."""
        root = trinity.EveEffectRoot2()
        root.boundingSphereRadius = radius
        root.scaling = (scale, scale, scale)
        root.painter = painter
        scene = trinity.EveSpaceScene()
        scene.objects.append(root)
        scene.UpdateScene(1)
        self.pool.Update(NOW)
        return scene

    def test_defaultsAreLeftToTheOwner(self):
        painter = trinity.Tr2Painter()
        self.assertEqual((tuple(painter.boundsMin), tuple(painter.boundsMax), painter.metresPerUnit),
                         ((0.0, 0.0, 0.0), (0.0, 0.0, 0.0), 0.0))
        self.assertEqual(painter.texelSize, 1.0)

    def test_painterTakesItsOwnersBoxAndScale(self):
        painter = trinity.Tr2Painter()
        _scene = self.update_owner(painter)
        self.assertEqual(tuple(painter.boundsMin), (-10.0, -10.0, -10.0))
        self.assertEqual(tuple(painter.boundsMax), (10.0, 10.0, 10.0))
        self.assertAlmostEqual(painter.metresPerUnit, 2.0, places=5)
        self.assertGreater(painter.depth, 0)
        # Up to object point (5, 0, -10) on the box's bottom face, world (10, 0, -20)
        self.assertEqual(self.pool.PaintRay(make_stroke((10.0, 0.0, -100.0)), self.brush), 1)

    def test_painterWaitsForItsOwnersBox(self):
        painter = trinity.Tr2Painter()
        _scene = self.update_owner(painter, radius=0.0)
        self.assertEqual((tuple(painter.boundsMin), tuple(painter.boundsMax)), ((0.0, 0.0, 0.0), (0.0, 0.0, 0.0)))
        self.assertAlmostEqual(painter.metresPerUnit, 2.0, places=5)
        self.assertEqual(painter.depth, 0)
        self.assertEqual(self.pool.PaintRay(make_stroke((10.0, 0.0, -100.0)), self.brush), 0)

    def test_localRayWaitsForTheOwnersBox(self):
        painter = trinity.Tr2Painter()
        # Up to object point (5, 0, -10) on the box's bottom face, once the painter has the box
        painter.PaintLocalRay(make_stroke((5.0, 0.0, -100.0)), self.brush)
        self.assertEqual(painter.strokeCount, 0)
        _scene = self.update_owner(painter)
        self.assertEqual((painter.strokeCount, painter.impactCount), (1, 1))

    def test_setBoundsAndScaleAreKept(self):
        painter = make_painter()
        _scene = self.update_owner(painter)
        self.assertEqual(tuple(painter.boundsMin), (0.0, 0.0, 0.0))
        self.assertEqual(tuple(painter.boundsMax), (64.0, 64.0, 64.0))
        self.assertEqual(painter.metresPerUnit, 1.0)


class TestPainterVisibility(PainterTestCase):
    """Strokes go into the bricks only while their painter is shown, and when the pool runs out of slots it takes the
    bricks of the painter hidden longest first."""

    def test_hiddenPainterKeepsItsStrokesWaiting(self):
        painter = make_painter()
        painter.ReportVisibility(False)
        self.impact(painter, brick_centre(2))
        self.assertEqual((painter.strokeCount, painter.brickCount), (1, 0))
        self.assertEqual(self.used("strokesWaiting"), 1)
        painter.ReportVisibility(True)
        self.pool.Update(NOW)
        self.assertEqual(painter.brickCount, 1)
        self.assertEqual(self.used("strokesWaiting"), 0)

    def test_waitingStrokeThatExpiresIsNeverPainted(self):
        painter = make_painter()
        painter.ReportVisibility(False)
        self.impact(painter, brick_centre(2))
        self.pool.Update(NOW + 61.0)
        painter.ReportVisibility(True)
        self.pool.Update(NOW + 62.0)
        self.assertEqual((painter.strokeCount, painter.brickCount, self.used("segmentsTotal")), (0, 0, 0))

    def test_fullPoolTakesTheBricksOfAHiddenPainter(self):
        self.setCapacities(2, 16, 4096, 16)
        hidden = make_painter()
        self.paint(hidden, brick_centre(1), brick_centre(2))
        self.assertEqual(hidden.brickCount, 2)
        hidden.ReportVisibility(False)
        shown = make_painter((APART, 0.0, 0.0))
        self.impact(shown, brick_centre(4))
        self.assertEqual((hidden.brickCount, shown.brickCount), (0, 1))
        self.assertEqual((self.used("droppedHiddenPainters"), self.used("evictedStainBricks")), (1, 0))
        # Its stroke is kept, waiting to go into the bricks again
        self.assertEqual((hidden.strokeCount, self.used("strokesWaiting")), (1, 1))

    def test_droppedPainterPaintsItsStrokesAgainOnceShown(self):
        self.setCapacities(5, 16, 4096, 16)
        hidden = make_painter()
        self.paint(hidden, brick_centre(1), brick_centre(5))
        hidden.ReportVisibility(False)
        shown = make_painter((APART, 0.0, 0.0))
        self.impact(shown, brick_centre(2))
        self.assertEqual(hidden.brickCount, 0)
        shown.Clear()
        hidden.ReportVisibility(True)
        self.pool.Update(NOW)
        self.assertEqual(hidden.brickCount, 5)

    def test_painterHiddenLongestLosesItsBricksFirst(self):
        self.setCapacities(2, 16, 4096, 16)
        first = make_painter()
        second = make_painter((APART, 0.0, 0.0))
        self.impact(first, brick_centre(1))
        self.impact(second, brick_centre(1))
        first.ReportVisibility(False)
        self.pool.Update(NOW + 1.0)
        second.ReportVisibility(False)
        self.pool.Update(NOW + 2.0)
        third = make_painter((2.0 * APART, 0.0, 0.0))
        self.impact(third, brick_centre(1), now=NOW + 2.0)
        self.assertEqual((first.brickCount, second.brickCount, third.brickCount), (0, 1, 1))


class TestPainterPoolCapacities(PainterTestCase):
    def test_capacitiesCantChangeWhilePainted(self):
        painter = make_painter()
        self.impact(painter, (20.0, 20.0))
        with self.assertRaises(RuntimeError):
            self.pool.SetCapacities(16, 16, 4096, 16)
        painter.Clear()
        self.pool.SetCapacities(16, 64, 4096, 32)
        stats = self.pool.GetStats()
        self.assertEqual(tuple(stats[name] for name in CAPACITY_STATS), (16, 64, 4096, 32))

    def test_invalidCapacities(self):
        for capacities in ((0, 16, 4096, 16), (16, 0, 4096, 16), (16, 1 << 20, 4096, 16)):
            with self.assertRaises(ValueError, msg=str(capacities)):
                self.pool.SetCapacities(*capacities)
        # More than 2^27 words of buffer: the most nodes take 2^26 words (64 each), and the table as many again
        with self.assertRaises(ValueError):
            self.pool.SetCapacities(16, (1 << 20) - 1, 1 << 26, 16)

    def test_settingCapacitiesDropsQueuedSegments(self):
        painter = make_painter()
        self.impact(painter, (20.0, 20.0))
        painter.Clear()
        self.pool.SetCapacities(16, 16, 4096, 16)
        self.assertEqual(self.pool.GetStats()["segmentsQueued"], 0)

    def test_fullStainSlotsEvictTheSoonestToExpire(self):
        self.setCapacities(2, 16, 4096, 16)
        painter = make_painter()
        # Expiring at NOW + 100, NOW + 30 and NOW + 60
        for i, stainTime in ((1, 100.0), (2, 30.0), (3, 60.0)):
            self.impact(painter, brick_centre(i), make_brush(stainTime=stainTime))
        self.assertEqual(self.used("evictedStainBricks"), 1)
        self.assertEqual(painter.brickCount, 2)
        # Brick 2 was the one evicted: at NOW + 40 the other two still hold stain
        self.pool.Update(NOW + 40.0)
        self.assertEqual(painter.brickCount, 2)

    def test_evictingAPagesLastBrickFreesThePage(self):
        self.setCapacities(1, 16, 4096, 16)
        painter = make_painter()
        self.impact(painter, brick_centre(1))
        # In the next page along x; takes brick 1's slot
        self.impact(painter, brick_centre(4))
        self.assertEqual(self.used("evictedStainBricks"), 1)
        self.assertEqual(painter.brickCount, 1)
        self.assertEqual(self.used("nodesUsed"), 1)

    def test_fullNodePoolDropsBricks(self):
        self.setCapacities(1024, 1, 4096, 16)
        painter = make_painter()
        self.impact(painter, brick_centre(1))
        # In the next page along x, with no node left for it
        self.impact(painter, brick_centre(4))
        self.assertEqual(self.used("droppedBricks"), 1)
        self.assertEqual(painter.brickCount, 1)

    def test_painterWhoseTableDoesntFitPaintsNothing(self):
        self.setCapacities(1024, 16, TABLE_WORDS + 4, 16)
        first = make_painter()
        second = make_painter((APART, 0.0, 0.0))
        self.impact(first, brick_centre(2))
        self.impact(second, brick_centre(2))
        self.assertEqual((first.brickCount, second.brickCount), (1, 0))
        self.assertEqual((second.strokeCount, second.impactCount), (0, 0))
        self.assertEqual(self.used("tableWordsUsed"), TABLE_WORDS)
        # Once there is room it paints
        del first
        self.impact(second, brick_centre(2))
        self.assertEqual(second.brickCount, 1)

    def test_stainTimes(self):
        for times in ((0.0, 10.0), (60.0, -1.0), (float("inf"), 10.0)):
            with self.assertRaises(ValueError, msg=str(times)):
                self.pool.SetStainTimes(*times)
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        # The bricks hold expiries on the clock that maxStainTime sets
        with self.assertRaises(RuntimeError):
            self.pool.SetStainTimes(300.0, 10.0)
        # The fade time can change at any time
        self.pool.SetStainTimes(600.0, 10.0)
        self.assertEqual(self.pool.stainFadeTime, 10.0)
        painter.Clear()
        self.pool.SetStainTimes(300.0, 10.0)
        self.assertEqual(self.pool.maxStainTime, 300.0)

    def test_strokesBeyondTheFrameBudgetWaitForTheNextUpdate(self):
        painter = make_painter()
        stroke = make_stroke(under(painter, brick_centre(2)))
        # 4096 strokes go into the bricks a frame
        for _ in range(4100):
            self.pool.PaintRay(stroke, self.brush)
        self.pool.Update(NOW)
        self.assertEqual(self.used("strokesWaiting"), 4)
        self.pool.Update(NOW)
        self.assertEqual(self.used("strokesWaiting"), 0)


class TestPainterTree(PainterTestCase):
    """Larger bounds keep the texel and get levels of nodes between the top-level table and the pages. Only nodes on
    the way to a painted brick exist."""

    def test_depthGrowsWithTheBoundsNotTheTexel(self):
        self.assertEqual(make_painter().depth, 1)
        large = make_large_painter()
        self.assertEqual(large.depth, 3)
        self.assertEqual(large.texelSize, 1.0)
        # 11429 bricks per axis: nodes over 1024 bricks a side under 12^3 top-level entries
        huge = make_painter()
        huge.texelSize = 0.25
        huge.boundsMax = (20000.0, 20000.0, 20000.0)
        self.assertEqual(huge.depth, 5)

    def test_boundsTooLargeForTheTexelPaintNothing(self):
        # Float positions resolve a texel over at most 2^20 of them
        painter = make_painter()
        painter.boundsMax = (2e6, 64.0, 64.0)
        self.assertEqual(painter.depth, 0)
        self.assertEqual(self.impact(painter, brick_centre(2)), 0)
        self.assertEqual((painter.strokeCount, painter.impactCount), (0, 0))

    def test_brickTakesANodeOnEachLevel(self):
        painter = make_large_painter()
        self.impact(painter, brick_centre(2))
        self.assertEqual(painter.brickCount, 1)
        self.assertEqual(self.used("nodesUsed"), 3)
        self.assertEqual(self.used("tableWordsUsed"), HEADER_WORDS + 9 ** 3 + MESH_ENTRY_WORDS)

    def test_bricksShareTheNodesAboveThem(self):
        painter = make_large_painter()
        self.impact(painter, brick_centre(2))
        # Another page (bricks 8-11) under the same nodes
        self.impact(painter, brick_centre(10))
        self.assertEqual(self.used("nodesUsed"), 4)
        # Under another top-level entry: a node on each level of its own
        self.impact(painter, brick_centre(70))
        self.assertEqual(self.used("nodesUsed"), 7)

    def test_smallStainOnAHugePainterTakesOneBrick(self):
        painter = make_painter()
        painter.texelSize = 0.25
        painter.boundsMax = (20000.0, 20000.0, 20000.0)
        # 1.75 units a brick; a stain of 0.5 under a brick's centre stays in it
        centre = 0.875 + 1.75 * 3000
        self.impact(painter, (centre, centre), make_brush(stainRadius=0.5))
        self.assertEqual(painter.brickCount, 1)
        self.assertEqual(self.used("nodesUsed"), 5)

    def test_expiryFreesTheNodesItEmpties(self):
        painter = make_large_painter()
        self.impact(painter, brick_centre(2), make_brush(stainTime=30.0))
        self.impact(painter, brick_centre(10))
        self.pool.Update(NOW + 31.0)
        # Brick 2's page went; the nodes above still hold brick 10's
        self.assertEqual((painter.brickCount, self.used("nodesUsed")), (1, 3))
        self.pool.Update(NOW + 61.0)
        self.assertEqual((painter.brickCount, self.used("nodesUsed")), (0, 0))

    def test_clearFreesEveryNode(self):
        painter = make_large_painter()
        self.impact(painter, brick_centre(2))
        self.impact(painter, brick_centre(70))
        self.assertEqual(self.used("nodesUsed"), 6)
        painter.Clear()
        for name in ("stainBricksUsed", "nodesUsed", "tableWordsUsed"):
            self.assertEqual(self.used(name), 0, name)

    def test_evictionFreesTheNodesItEmpties(self):
        self.setCapacities(1, 16, 4096, 16)
        painter = make_large_painter()
        self.impact(painter, brick_centre(2))
        # Under another top-level entry; takes brick 2's slot, which leaves its page and the nodes above it empty
        self.impact(painter, brick_centre(70))
        self.assertEqual(self.used("evictedStainBricks"), 1)
        self.assertEqual((painter.brickCount, self.used("nodesUsed")), (1, 3))

    def test_brickWithoutNodesForItsWayIsDroppedWhole(self):
        self.setCapacities(1024, 5, 4096, 16)
        painter = make_large_painter()
        self.impact(painter, brick_centre(2))
        # Needs three nodes, and two are free: none is taken
        self.impact(painter, brick_centre(70))
        self.assertEqual(self.used("droppedBricks"), 1)
        self.assertEqual((painter.brickCount, self.used("nodesUsed"), self.used("stainBricksUsed")), (1, 3, 1))
        # A brick under the nodes there is still takes a slot
        self.impact(painter, brick_centre(3))
        self.assertEqual(painter.brickCount, 2)


class TestPainterLod(PainterTestCase):
    """The texel is texelSize * 2^level, at the coarsest level whose texel spans at most the pool's texelPixels pixels
    at the reported metres per pixel. The painter goes finer at the next update, and coarser once it has wanted to for a
    second, with a quarter-level margin. Pool time only moves with pool.Update."""

    def becomeCoarser(self, painter, metresPerPixel, now):
        """Reports metresPerPixel, then updates at now and a second and a half later."""
        painter.ReportVisibility(True, metresPerPixel)
        self.pool.Update(now)
        self.pool.Update(now + 1.5)

    def test_levelFollowsTheMetresPerPixel(self):
        self.assertEqual(trinity.Tr2Painter().texel, 0.0)
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        self.assertEqual((painter.level, painter.texel), (0, 1.0))
        # log2(5) = 2.32: 4 m texels span under a pixel at 5 m a pixel
        self.becomeCoarser(painter, 5.0, NOW)
        self.assertEqual((painter.level, painter.texel), (2, 4.0))
        # At most level 8
        self.becomeCoarser(painter, 1e6, NOW + 2.0)
        self.assertEqual((painter.level, painter.texel), (8, 256.0))
        # Without a metres per pixel, level 0
        painter.ReportVisibility(True)
        self.pool.Update(NOW + 4.0)
        self.assertEqual((painter.level, painter.texel), (0, 1.0))

    def test_goesFinerAtOnceAndCoarserAfterASecond(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        painter.ReportVisibility(True, 5.0)
        self.pool.Update(NOW)
        self.pool.Update(NOW + 0.5)
        self.assertEqual(painter.level, 0)
        self.pool.Update(NOW + 1.5)
        self.assertEqual(painter.level, 2)
        # log2(2.5) = 1.32
        painter.ReportVisibility(True, 2.5)
        self.pool.Update(NOW + 1.6)
        self.assertEqual(painter.level, 1)

    def test_goingCoarserKeepsAQuarterLevelMargin(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        # log2(4.5) = 2.17, under a quarter level into level 2: from level 0 the painter goes to level 1, and stays
        self.becomeCoarser(painter, 4.5, NOW)
        self.pool.Update(NOW + 3.0)
        self.assertEqual(painter.level, 1)
        # Coming down from a coarser level, it stops at level 2
        self.becomeCoarser(painter, 100.0, NOW + 3.5)
        painter.ReportVisibility(True, 4.5)
        self.pool.Update(NOW + 5.5)
        self.assertEqual(painter.level, 2)

    def test_levelChangeKeepsTheStrokesAndPaintsThemAgain(self):
        painter = make_painter()
        self.paint(painter, brick_centre(1), brick_centre(5))
        self.assertEqual((painter.brickCount, painter.strokeCount), (5, 1))
        # 4 m texels, so 28 m a brick: the segment, from 10.5 to 38.5 along x, reaches bricks 0 and 1
        self.becomeCoarser(painter, 5.0, NOW)
        self.assertEqual((painter.level, painter.brickCount, painter.strokeCount), (2, 2, 1))
        expected = {"stainBricksUsed": 2, "nodesUsed": 1, "strokesWaiting": 0, "tableWordsUsed": TABLE_WORDS}
        for name, used in expected.items():
            self.assertEqual(self.used(name), used, name)
        painter.ReportVisibility(True)
        self.pool.Update(NOW + 2.0)
        self.assertEqual((painter.level, painter.brickCount, painter.strokeCount), (0, 5, 1))
        self.assertEqual(self.used("tableWordsUsed"), TABLE_WORDS)

    def test_hiddenPainterKeepsItsLevel(self):
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        self.becomeCoarser(painter, 5.0, NOW)
        self.assertEqual(painter.level, 2)
        painter.ReportVisibility(False, 1.0)
        self.pool.Update(NOW + 2.0)
        self.assertEqual(painter.level, 2)
        painter.ReportVisibility(False, 1e6)
        self.pool.Update(NOW + 2.5)
        self.pool.Update(NOW + 4.0)
        self.assertEqual(painter.level, 2)

    def test_texelPixelsScalesTheLevel(self):
        for value in (0.0, -1.0, float("inf"), float("nan")):
            with self.assertRaises(ValueError, msg=str(value)):
                self.pool.SetTexelPixels(value)
        self.assertEqual(self.pool.texelPixels, DEFAULT_TEXEL_PIXELS)
        painter = make_painter()
        self.impact(painter, brick_centre(2))
        # A texel may span 4 pixels, 5 m at 1.25 m a pixel: 4 m texels
        self.pool.SetTexelPixels(4.0)
        self.assertEqual(self.pool.texelPixels, 4.0)
        self.becomeCoarser(painter, 1.25, NOW)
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


class TestPainterPalette(PainterTestCase):
    """A brick's texels index a palette of 15 stains, each a type and the 5 s step of the stain clock it expires at
    (maxStainTime 600 / 120). A stain takes the entry that holds it, else an empty or expired one; when all 15 are live
    it shares the entry of its type that expires last, else takes the one that expires soonest. Each test paints one
    brick."""

    def paintStain(self, painter, now=NOW, **kwargs):
        self.impact(painter, brick_centre(2), make_brush(**kwargs), now=now)

    def test_sixteenthTypeEvictsAnEntry(self):
        painter = make_painter()
        for stainType in range(1, 16):
            self.paintStain(painter, stainType=stainType)
        self.assertEqual((self.used("paletteEvictions"), self.used("paletteMerges")), (0, 0))
        self.paintStain(painter, stainType=16)
        self.assertEqual((self.used("paletteEvictions"), self.used("paletteMerges")), (1, 0))
        self.assertEqual(painter.brickCount, 1)

    def test_sameTypeAtManyStepsSharesAnEntry(self):
        painter = make_painter()
        # Expiring 10 s apart, so at 16 steps of their own
        for i in range(1, 17):
            self.paintStain(painter, stainTime=10.0 * i)
        self.assertEqual((self.used("paletteMerges"), self.used("paletteEvictions")), (1, 0))
        self.assertEqual(painter.brickCount, 1)

    def test_expiredEntriesAreReusedWithoutEvicting(self):
        painter = make_painter()
        for stainType in range(1, 15):
            self.paintStain(painter, stainType=stainType, stainTime=10.0)
        # Keeps the brick until NOW + 100
        self.paintStain(painter, stainType=15, stainTime=100.0)
        self.pool.Update(NOW + 20.0)
        self.assertEqual(painter.brickCount, 1)
        # 14 new types take the 14 expired entries
        for stainType in range(16, 30):
            self.paintStain(painter, now=NOW + 20.0, stainType=stainType)
        self.assertEqual((self.used("paletteEvictions"), self.used("paletteMerges")), (0, 0))
        # The palette is full again
        self.paintStain(painter, now=NOW + 20.0, stainType=30)
        self.assertEqual(self.used("paletteEvictions"), 1)


if __name__ == "__main__":
    unittest.main()
