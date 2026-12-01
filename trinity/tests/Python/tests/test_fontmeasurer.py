# Copyright © 2026 CCP ehf.

import unittest

import trinity


class TestFontMeasurer(unittest.TestCase):
    def test_initValues(self):
        # Keep every measurer alive so each one gets fresh memory; an uninitialized limit shows up as non-zero
        measurers = [trinity.Tr2FontMeasurer() for _ in range(20)]
        self.assertEqual([m.limit for m in measurers], [0] * 20)
