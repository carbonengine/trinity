import unittest

import blue
import trinity

from ._util import TempRes


class TestVoxelData(unittest.TestCase):
    def assertAlmostEqual(self, first, second, places = None, msg = None, delta = None):
        if isinstance(first, tuple) and isinstance(second, tuple):
            for f, s in zip(first, second):
                super().assertAlmostEqual(f, s, places, msg, delta)
            return
        return super().assertAlmostEqual(first, second, places, msg, delta)

    def test_cannotCreateVoxelDataWithNoPayload(self):
        with self.assertRaises(ValueError):
            data = trinity.Tr2VoxelData((2, 2, 2), [])

    def test_canCreateVoxelDataWithPayload(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}, {"type": trinity.Tr2VoxelDataType.Float16, "elementCount": 2, "normalized": False}])
        self.assertEqual(data.payloadChannelCount, 2)

    def test_cannotCreateWithInvalidTypes(self):
        with self.assertRaises(ValueError):
            trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 5, "normalized": False}])
        with self.assertRaises(ValueError):
            trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.Boolean, "elementCount": 1, "normalized": True}])

    def test_unpopulatedDataIsZeroInitialized(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}, {"type": trinity.Tr2VoxelDataType.Float16, "elementCount": 2, "normalized": False}])
        self.assertEqual(data.GetPayloadData(0, (0, 0, 0)), 0)
        self.assertEqual(data.GetPayloadData(1, (0, 0, 0)), (0.0, 0.0))

    def test_canPopulateData(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}, {"type": trinity.Tr2VoxelDataType.Float16, "elementCount": 2, "normalized": False}])
        data.SetVoxels([0, 1], [((0, 0, 0), 7, (0.5, 0.2)), ((1, 0, 1), 8, (0.3, 0.7))])
        self.assertEqual(data.GetPayloadData(0, (0, 0, 0)), 7)
        
        self.assertAlmostEqual(data.GetPayloadData(1, (0, 0, 0)), (0.5, 0.2), places=2)
        self.assertEqual(data.GetPayloadData(0, (1, 0, 1)), 8)
        self.assertAlmostEqual(data.GetPayloadData(1, (1, 0, 1)), (0.3, 0.7), places=2)
        self.assertEqual(data.GetPayloadData(0, (1, 0, 0)), 0)
        self.assertEqual(data.GetPayloadData(1, (1, 0, 0)), (0.0, 0.0))

    def test_canUseBooleans(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.Boolean, "elementCount": 1, "normalized": False}])
        data.SetVoxels([0], [((0, 0, 0), False), ((1, 0, 1), True)])
        self.assertEqual(data.GetPayloadData(0, (0, 0, 0)), False)
        self.assertEqual(data.GetPayloadData(0, (1, 0, 1)), True)
        self.assertEqual(data.GetPayloadData(0, (1, 0, 0)), False)

    def test_canUseBooleans2(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.Boolean, "elementCount": 2, "normalized": False}])
        data.SetVoxels([0], [((0, 0, 0), (False, True)), ((1, 0, 1), (True, False))])
        self.assertEqual(data.GetPayloadData(0, (0, 0, 0)), (False, True))
        self.assertEqual(data.GetPayloadData(0, (1, 0, 1)), (True, False))
        self.assertEqual(data.GetPayloadData(0, (1, 0, 0)), (False, False))

    def test_canUseNormalizedInts(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": True}])
        data.SetVoxels([0], [((0, 0, 0), 0.5), ((1, 0, 1), 1.0)])
        self.assertAlmostEqual(data.GetPayloadData(0, (0, 0, 0)), 0.5, places=2)
        self.assertAlmostEqual(data.GetPayloadData(0, (1, 0, 1)), 1.0, places=2)
        self.assertAlmostEqual(data.GetPayloadData(0, (1, 0, 0)), 0.0, places=2)

    def test_populateOutsideBoundsFails(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}])
        with self.assertRaises(ValueError):
            data.SetVoxels([0], [((0, 0, 0), 1), ((3, 0, 1), 2)])

    def test_canAddVoxel(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}, {"type": trinity.Tr2VoxelDataType.Float16, "elementCount": 2, "normalized": False}])
        data.SetVoxels([0, 1], [((1, 1, 1), 7, (0.5, 0.2))])
        data.SetVoxels([0, 1], [((1, 0, 0), 3, (0.3, 0.7))])
        self.assertEqual(data.GetPayloadData(0, (1, 1, 1)), 7)
        self.assertEqual(data.GetPayloadData(0, (1, 0, 0)), 3)
        self.assertEqual(data.GetPayloadData(0, (0, 0, 0)), 0)

    def test_canChangeVoxel(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}, {"type": trinity.Tr2VoxelDataType.Float16, "elementCount": 2, "normalized": False}])
        data.SetVoxels([0, 1], [((1, 1, 1), 7, (0.5, 0.2))])
        data.SetVoxels([0, 1], [((1, 0, 0), 3, (0.3, 0.7)), ((1, 1, 1), 8, (0.6, 0.4))])
        self.assertEqual(data.GetPayloadData(0, (1, 1, 1)), 8)

    def test_canPersistData(self):
        with TempRes():
            data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}, {"type": trinity.Tr2VoxelDataType.Float16, "elementCount": 2, "normalized": False}])
            data.SetVoxels([0, 1], [((1, 1, 1), 7, (0.5, 0.2))])

            self.assertTrue(blue.resMan.SaveObject(data, "res:/test_voxeldata.red"))

            data1 = blue.resMan.LoadObject("res:/test_voxeldata.red")
            self.assertEqual(data.payloadChannelCount, data1.payloadChannelCount)
            self.assertEqual(data.width, data1.width)
            self.assertEqual(data.height, data1.height)
            self.assertEqual(data.depth, data1.depth)
            self.assertEqual(data1.GetPayloadData(0, (1, 1, 1)), 7)
            self.assertAlmostEqual(data1.GetPayloadData(1, (1, 1, 1)), (0.5, 0.2), places=2)

    def test_asyncAccess(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}])
        data.SetVoxels([0], [((1, 1, 1), 7)])
        accessor = trinity.Tr2VoxelDataTestAccessor(data, 0)
        # The accessor should have a snapshot of the data at the time of creation, so changing the data afterwards should not affect the accessor.
        self.assertEqual(accessor.GetData((1, 1, 1)), 7)
        data.SetVoxels([0], [((1, 1, 1), 8)])
        self.assertEqual(accessor.GetData((1, 1, 1)), 7)
        accessor = trinity.Tr2VoxelDataTestAccessor(data, 0)
        self.assertEqual(accessor.GetData((1, 1, 1)), 8)

    def test_setVoxelsWithNoChannelsFails(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}])
        with self.assertRaises(ValueError):
            data.SetVoxels([], [((1, 1, 1), 7)])

    def test_setVoxelsWithWrongChannelsFails(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}, {"type": trinity.Tr2VoxelDataType.Float16, "elementCount": 2, "normalized": False}])
        with self.assertRaises(IndexError):
            data.SetVoxels([2], [((1, 1, 1), 7)])

    def test_setVoxelsCanReorderChannels(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}, {"type": trinity.Tr2VoxelDataType.Int32, "elementCount": 2, "normalized": False}])
        data.SetVoxels([1, 0], [((1, 1, 1), (5, 2), 7)])
        self.assertEqual(data.GetPayloadData(0, (1, 1, 1)), 7)
        self.assertEqual(data.GetPayloadData(1, (1, 1, 1)), (5, 2))

    def test_setAllVoxelsWithNoChannelsFails(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}])
        with self.assertRaises(ValueError):
            data.SetAllVoxels([], [(x,) for x in range(2 * 2 * 2)])

    def test_setAllVoxelsWithWrongChannelsFails(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}, {"type": trinity.Tr2VoxelDataType.Float16, "elementCount": 2, "normalized": False}])
        with self.assertRaises(IndexError):
            data.SetAllVoxels([2], [(x,) for x in range(2 * 2 * 2)])

    def test_canSetAllVoxels(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}, {"type": trinity.Tr2VoxelDataType.Int32, "elementCount": 2, "normalized": False}])
        data.SetAllVoxels([0], [(x,) for x in range(2 * 2 * 2)])
        self.assertEqual(data.GetPayloadData(0, (0, 0, 0)), 0)
        self.assertEqual(data.GetPayloadData(0, (1, 0, 0)), 1)
        self.assertEqual(data.GetPayloadData(0, (1, 0, 1)), 5)
        data.SetAllVoxels([1], [((x,-x),) for x in range(2 * 2 * 2)])
        self.assertEqual(data.GetPayloadData(1, (1, 0, 0)), (1, -1))
        self.assertEqual(data.GetPayloadData(1, (1, 0, 1)), (5, -5))

    def test_setAllVoxelsCanReorderChannels(self):
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt8, "elementCount": 1, "normalized": False}, {"type": trinity.Tr2VoxelDataType.Int32, "elementCount": 2, "normalized": False}])
        data.SetAllVoxels([1, 0], [((x, -x), x) for x in range(2 * 2 * 2)])
        self.assertEqual(data.GetPayloadData(0, (1, 1, 1)), 7)
        self.assertEqual(data.GetPayloadData(1, (1, 0, 1)), (5, -5))


    @unittest.expectedFailure
    def test_canStoreLargeUInt16Values(self):
        # Known bug: SetVoxels keeps only the low byte of UInt16 values (256 is stored as 0)
        data = trinity.Tr2VoxelData((2, 2, 2), [{"type": trinity.Tr2VoxelDataType.UInt16, "elementCount": 1, "normalized": False}])
        data.SetVoxels([0], [((1, 1, 1), 256)])
        self.assertEqual(data.GetPayloadData(0, (1, 1, 1)), 256)

_FLOAT = {"type": trinity.Tr2VoxelDataType.Float, "elementCount": 1, "normalized": False}
_BOOL = {"type": trinity.Tr2VoxelDataType.Boolean, "elementCount": 1, "normalized": False}
_INT8_NORM = {"type": trinity.Tr2VoxelDataType.Int8, "elementCount": 1, "normalized": True}


def _channel(dataType, elementCount=1, normalized=False):
    return {"type": dataType, "elementCount": elementCount, "normalized": normalized}


def _coords(dims):
    w, h, d = dims
    return [(x, y, z) for z in range(d) for y in range(h) for x in range(w)]


def _isBoundary(occupied, dims, coord):
    """Reference implementation: a voxel is on the boundary if its 3x3x3 neighborhood (itself included) has
    both occupied and empty voxels. Voxels outside the volume count as empty."""
    w, h, d = dims
    values = set()
    for dz in (-1, 0, 1):
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                x, y, z = coord[0] + dx, coord[1] + dy, coord[2] + dz
                inside = 0 <= x < w and 0 <= y < h and 0 <= z < d
                values.add(inside and occupied((x, y, z)))
    return len(values) == 2


def _boxOccupancy(lo, hi):
    return lambda coord: all(lo <= c <= hi for c in coord)


class _RecordingSdf(object):
    """getSdf callable for PopulateSdf that records the coordinates it was called with."""
    def __init__(self, fn=lambda x, y, z: 0.0):
        self.fn = fn
        self.calls = []

    def __call__(self, x, y, z):
        self.calls.append((x, y, z))
        return self.fn(x, y, z)


class TestVoxelDataPopulateSdf(unittest.TestCase):
    def _occupancyData(self, dims, occupied, channel=_BOOL, occupiedValue=True, emptyValue=False):
        data = trinity.Tr2VoxelData(dims, [channel])
        data.SetVoxels([0], [(coord, occupiedValue if occupied(coord) else emptyValue) for coord in _coords(dims)])
        return data

    def _assertPopulated(self, sdfData, sdfChannel, dims, occupied, getSdf, sdfValue, places=5):
        expectedCalls = [coord for coord in _coords(dims) if _isBoundary(occupied, dims, coord)]
        self.assertEqual(sorted(getSdf.calls), sorted(expectedCalls))
        self.assertEqual(len(getSdf.calls), len(set(getSdf.calls)), "getSdf called more than once for some voxel")
        for coord in _coords(dims):
            if coord in expectedCalls:
                expected = sdfValue(*coord)
            else:
                expected = -1.0 if occupied(coord) else 1.0
            self.assertAlmostEqual(sdfData.GetPayloadData(sdfChannel, coord), expected, places=places, msg="voxel %r" % (coord,))

    def test_callsGetSdfOnlyOnBoundary(self):
        dims = (7, 7, 7)
        occupied = _boxOccupancy(2, 4)
        occupancy = self._occupancyData(dims, occupied)
        sdf = trinity.Tr2VoxelData(dims, [_FLOAT])
        getSdf = _RecordingSdf(lambda x, y, z: 0.5)
        self.assertIsNone(sdf.PopulateSdf(occupancy, 0, 0, getSdf))
        self._assertPopulated(sdf, 0, dims, occupied, getSdf, lambda x, y, z: 0.5)
        # Sanity check of the reference: interior, exterior and boundary voxels are all present
        self.assertNotIn((3, 3, 3), getSdf.calls)
        self.assertNotIn((0, 0, 0), getSdf.calls)
        self.assertIn((2, 2, 2), getSdf.calls)
        self.assertIn((1, 1, 1), getSdf.calls)

    def test_storesValuesReturnedByGetSdf(self):
        dims = (6, 5, 4)
        occupied = _boxOccupancy(1, 2)
        occupancy = self._occupancyData(dims, occupied)
        sdf = trinity.Tr2VoxelData(dims, [_FLOAT])
        value = lambda x, y, z: x * 0.01 + y * 0.1 + z * 1.0 - 2.0
        getSdf = _RecordingSdf(value)
        sdf.PopulateSdf(occupancy, 0, 0, getSdf)
        self._assertPopulated(sdf, 0, dims, occupied, getSdf, value)

    def test_voxelsOutsideVolumeCountAsEmpty(self):
        dims = (3, 3, 3)
        occupied = lambda coord: True
        occupancy = self._occupancyData(dims, occupied)
        sdf = trinity.Tr2VoxelData(dims, [_FLOAT])
        getSdf = _RecordingSdf(lambda x, y, z: 0.25)
        sdf.PopulateSdf(occupancy, 0, 0, getSdf)
        # Only the center voxel is surrounded by occupied voxels
        self.assertEqual(len(getSdf.calls), 26)
        self.assertNotIn((1, 1, 1), getSdf.calls)
        self.assertAlmostEqual(sdf.GetPayloadData(0, (1, 1, 1)), -1.0)
        self.assertAlmostEqual(sdf.GetPayloadData(0, (0, 0, 0)), 0.25)

    def test_emptyOccupancyNeverCallsGetSdf(self):
        dims = (4, 4, 4)
        occupancy = trinity.Tr2VoxelData(dims, [_BOOL])
        sdf = trinity.Tr2VoxelData(dims, [_FLOAT])
        getSdf = _RecordingSdf()
        sdf.PopulateSdf(occupancy, 0, 0, getSdf)
        self.assertEqual(getSdf.calls, [])
        for coord in _coords(dims):
            self.assertEqual(sdf.GetPayloadData(0, coord), 1.0)

    def test_singleOccupiedVoxel(self):
        dims = (5, 5, 5)
        occupied = lambda coord: coord == (2, 2, 2)
        occupancy = self._occupancyData(dims, occupied)
        sdf = trinity.Tr2VoxelData(dims, [_FLOAT])
        getSdf = _RecordingSdf(lambda x, y, z: -0.5)
        sdf.PopulateSdf(occupancy, 0, 0, getSdf)
        self.assertEqual(len(getSdf.calls), 27)
        self._assertPopulated(sdf, 0, dims, occupied, getSdf, lambda x, y, z: -0.5)

    def test_occupancyAndSdfInSameData(self):
        dims = (6, 6, 6)
        occupied = _boxOccupancy(1, 4)
        data = trinity.Tr2VoxelData(dims, [_FLOAT, _BOOL])
        data.SetVoxels([1], [(coord, occupied(coord)) for coord in _coords(dims)])
        getSdf = _RecordingSdf(lambda x, y, z: 0.125)
        data.PopulateSdf(data, 1, 0, getSdf)
        self._assertPopulated(data, 0, dims, occupied, getSdf, lambda x, y, z: 0.125)
        # Occupancy is untouched
        for coord in _coords(dims):
            self.assertEqual(data.GetPayloadData(1, coord), occupied(coord))

    def test_onlySdfChannelIsModified(self):
        dims = (4, 4, 4)
        occupied = _boxOccupancy(1, 2)
        occupancy = self._occupancyData(dims, occupied)
        sdf = trinity.Tr2VoxelData(dims, [_channel(trinity.Tr2VoxelDataType.UInt8), _FLOAT, _FLOAT])
        sdf.SetAllVoxels([0, 2], [(7, 3.0) for _ in _coords(dims)])
        sdf.PopulateSdf(occupancy, 0, 1, _RecordingSdf())
        for coord in _coords(dims):
            self.assertEqual(sdf.GetPayloadData(0, coord), 7)
            self.assertEqual(sdf.GetPayloadData(2, coord), 3.0)

    def test_overwritesPreviousSdfValues(self):
        dims = (5, 5, 5)
        occupied = _boxOccupancy(1, 3)
        occupancy = self._occupancyData(dims, occupied)
        sdf = trinity.Tr2VoxelData(dims, [_FLOAT])
        sdf.SetAllVoxels([0], [(42.0,) for _ in _coords(dims)])
        getSdf = _RecordingSdf(lambda x, y, z: 0.0)
        sdf.PopulateSdf(occupancy, 0, 0, getSdf)
        self._assertPopulated(sdf, 0, dims, occupied, getSdf, lambda x, y, z: 0.0)

    def test_canPopulateNormalizedInt8Sdf(self):
        dims = (5, 5, 5)
        occupied = _boxOccupancy(1, 3)
        occupancy = self._occupancyData(dims, occupied)
        sdf = trinity.Tr2VoxelData(dims, [_INT8_NORM])
        getSdf = _RecordingSdf(lambda x, y, z: 0.5)
        sdf.PopulateSdf(occupancy, 0, 0, getSdf)
        self._assertPopulated(sdf, 0, dims, occupied, getSdf, lambda x, y, z: 0.5, places=2)

    def test_integerOccupancyChannels(self):
        dims = (5, 5, 5)
        occupied = _boxOccupancy(1, 3)
        # Occupied values are chosen so that only some of the bytes are non-zero, to catch reading the wrong width
        cases = (
            (trinity.Tr2VoxelDataType.UInt8, 1),
            (trinity.Tr2VoxelDataType.Int8, -1),
            (trinity.Tr2VoxelDataType.UInt16, 257),  # 256 would hit the SetVoxels UInt16 truncation bug
            (trinity.Tr2VoxelDataType.Int16, -32768),
            (trinity.Tr2VoxelDataType.UInt32, 65536),
            (trinity.Tr2VoxelDataType.Int32, -2147483648),
        )
        for dataType, occupiedValue in cases:
            occupancy = self._occupancyData(dims, occupied, _channel(dataType), occupiedValue, 0)
            sdf = trinity.Tr2VoxelData(dims, [_FLOAT])
            getSdf = _RecordingSdf(lambda x, y, z: 0.5)
            try:
                sdf.PopulateSdf(occupancy, 0, 0, getSdf)
                self._assertPopulated(sdf, 0, dims, occupied, getSdf, lambda x, y, z: 0.5)
            except Exception as e:
                raise AssertionError("type %r: %s" % (dataType, e)) from e

    def test_getSdfExceptionPropagatesAndLeavesDataPartiallyUpdated(self):
        dims = (3, 3, 3)
        occupancy = self._occupancyData(dims, lambda coord: True)
        sdf = trinity.Tr2VoxelData(dims, [_FLOAT])
        sdf.SetAllVoxels([0], [(42.0,) for _ in _coords(dims)])

        class _Failure(Exception):
            pass

        def getSdf(x, y, z):
            if (x, y, z) == (0, 1, 0):
                raise _Failure()
            return 0.5

        with self.assertRaises(_Failure):
            sdf.PopulateSdf(occupancy, 0, 0, getSdf)
        # Voxels are processed in x, y, z order: the ones before the failing voxel are updated, the rest are not
        for coord in ((0, 0, 0), (1, 0, 0), (2, 0, 0)):
            self.assertEqual(sdf.GetPayloadData(0, coord), 0.5)
        for coord in ((0, 1, 0), (1, 1, 1), (2, 2, 2)):
            self.assertEqual(sdf.GetPayloadData(0, coord), 42.0)

    def test_doesNotModifyExistingSnapshots(self):
        dims = (4, 4, 4)
        occupancy = self._occupancyData(dims, _boxOccupancy(1, 2))
        sdf = trinity.Tr2VoxelData(dims, [_FLOAT])
        sdf.SetAllVoxels([0], [(42.0,) for _ in _coords(dims)])
        accessor = trinity.Tr2VoxelDataTestAccessor(sdf, 0)
        sdf.PopulateSdf(occupancy, 0, 0, _RecordingSdf(lambda x, y, z: 0.5))
        for coord in _coords(dims):
            self.assertEqual(accessor.GetData(coord), 42.0)
        self.assertEqual(sdf.GetPayloadData(0, (1, 1, 1)), 0.5)
        self.assertEqual(sdf.GetPayloadData(0, (0, 0, 0)), 0.5)
        self.assertEqual(trinity.Tr2VoxelDataTestAccessor(sdf, 0).GetData((1, 1, 1)), 0.5)

    def test_dimensionMismatchFails(self):
        occupancy = trinity.Tr2VoxelData((2, 2, 3), [_BOOL])
        sdf = trinity.Tr2VoxelData((2, 2, 2), [_FLOAT])
        getSdf = _RecordingSdf()
        with self.assertRaises(ValueError):
            sdf.PopulateSdf(occupancy, 0, 0, getSdf)
        self.assertEqual(getSdf.calls, [])

    def test_occupancyChannelOutOfRangeFails(self):
        occupancy = trinity.Tr2VoxelData((2, 2, 2), [_BOOL])
        sdf = trinity.Tr2VoxelData((2, 2, 2), [_FLOAT])
        with self.assertRaises(IndexError):
            sdf.PopulateSdf(occupancy, 1, 0, _RecordingSdf())

    def test_sdfChannelOutOfRangeFails(self):
        occupancy = trinity.Tr2VoxelData((2, 2, 2), [_BOOL])
        sdf = trinity.Tr2VoxelData((2, 2, 2), [_FLOAT])
        with self.assertRaises(IndexError):
            sdf.PopulateSdf(occupancy, 0, 1, _RecordingSdf())

    def test_invalidOccupancyChannelTypeFails(self):
        invalidChannels = (
            _FLOAT,
            _channel(trinity.Tr2VoxelDataType.Float16),
            _channel(trinity.Tr2VoxelDataType.Boolean, 2),
            _channel(trinity.Tr2VoxelDataType.UInt8, 2),
        )
        for channel in invalidChannels:
            occupancy = trinity.Tr2VoxelData((2, 2, 2), [channel])
            sdf = trinity.Tr2VoxelData((2, 2, 2), [_FLOAT])
            with self.assertRaises(ValueError, msg="channel %r" % (channel,)):
                sdf.PopulateSdf(occupancy, 0, 0, _RecordingSdf())

    def test_invalidSdfChannelTypeFails(self):
        invalidChannels = (
            _BOOL,
            _channel(trinity.Tr2VoxelDataType.UInt8),
            _channel(trinity.Tr2VoxelDataType.Int8),
            _channel(trinity.Tr2VoxelDataType.Float, 2),
        )
        occupancy = trinity.Tr2VoxelData((2, 2, 2), [_BOOL])
        for channel in invalidChannels:
            sdf = trinity.Tr2VoxelData((2, 2, 2), [channel])
            with self.assertRaises(ValueError, msg="channel %r" % (channel,)):
                sdf.PopulateSdf(occupancy, 0, 0, _RecordingSdf())

    def test_nonCallableGetSdfFails(self):
        occupancy = trinity.Tr2VoxelData((2, 2, 2), [_BOOL])
        sdf = trinity.Tr2VoxelData((2, 2, 2), [_FLOAT])
        with self.assertRaises(TypeError):
            sdf.PopulateSdf(occupancy, 0, 0, 1.0)

    def test_getSdfReturningNonFloatFails(self):
        dims = (2, 2, 2)
        occupancy = self._occupancyData(dims, lambda coord: coord == (0, 0, 0))
        sdf = trinity.Tr2VoxelData(dims, [_FLOAT])
        for result in (None, "0.5", (0.5,)):
            with self.assertRaises(TypeError, msg="result %r" % (result,)):
                sdf.PopulateSdf(occupancy, 0, 0, lambda x, y, z: result)
