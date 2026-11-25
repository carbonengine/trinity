import unittest

import trinity

from ._painter import DEFAULT_CAPACITIES, TupleAlmostEqual, make_brush, make_painter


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


if __name__ == "__main__":
    unittest.main()
