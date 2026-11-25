"""Helpers the painter tests share."""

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


def plane_triangles(z=SURFACE_Z):
    """Two triangles covering make_painter's bounds at height z, three corners each."""
    corners = [(0.0, 0.0, z), (64.0, 0.0, z), (64.0, 64.0, z), (0.0, 0.0, z), (64.0, 64.0, z), (0.0, 64.0, z)]
    return [tuple(float(c) for c in corner) for corner in corners]


class TupleAlmostEqual(object):
    """assertAlmostEqual comparing tuples element by element."""

    def assertAlmostEqual(self, first, second, places=None, msg=None, delta=None):
        if isinstance(first, tuple) and isinstance(second, tuple):
            self.assertEqual(len(first), len(second))
            for f, s in zip(first, second):
                self.assertAlmostEqual(f, s, places, msg, delta)
            return
        return super().assertAlmostEqual(first, second, places, msg, delta)
