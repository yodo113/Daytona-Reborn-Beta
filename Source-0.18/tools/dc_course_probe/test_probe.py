"""Synthetic checks. No disc or game files needed."""
import io
import struct
import unittest
from math import cos, sin, tau

from probe import Disc, TITLES, decode
from check_native import assess
from surface_check import SurfaceIndex, check_lines


def sample(refs_first=False):
    n = 32
    index = 32 + 8*(n+8)*28
    sections = index+64
    end = sections+164*n
    meta = end+8
    if refs_first:
        refs, surface = meta+12, meta+14
    else:
        surface, refs = meta+12, meta+76
    data = bytearray(meta+78)
    struct.pack_into("<8I", data, 0, 0, meta, refs+2, end, index, sections, surface, refs)
    struct.pack_into("<I", data, meta, n-1)
    for line in range(8):
        off = 32 + (7-line)*(n+8)*28
        struct.pack_into("<II", data, index+8*line, off, n)
        for i in range(n+8):
            angle = tau*(i%n)/n
            struct.pack_into("<3f", data, off+i*28, 12*cos(angle), line, 12*sin(angle))
    for i in range(n):
        angle = tau*i/n
        for j in range(1,7):
            radius = 4+2*j
            struct.pack_into("<3f", data, sections+164*i+4+20*j, radius*cos(angle), 0, radius*sin(angle))
    return data


class Tests(unittest.TestCase):
    def test_names(self):
        self.assertEqual(TITLES[3:5], ("Desert City", "National Park Speedway"))

    def test_ground_check(self):
        mesh = [(x, y, z) for y in (-20, 0) for x,z in [(-2,-2),(2,-2),(2,2),(-2,2)]]
        index = SurfaceIndex(mesh)
        lines = [[(1, -19.8, 0), (1, 0.02, 0)]]
        ok = assess(lines, index, [b"0 -20", b"1 -0"], 2)
        self.assertEqual((ok["stacked"], ok["wrong_level"], ok["over_0_01"]), (2, 0, 0))
        bad = assess(lines, index, [b"1 0", b"4294967295 0"], 2)
        self.assertEqual((bad["misses"], bad["wrong_level"], bad["over_0_01"]), (1, 1, 1))
        for rows in ([b"0 -20"], [b"0 -20", b"2 0"], [b"0 -20", b"1 0", b"1 0"]):
            with self.assertRaises(ValueError):
                assess(lines, index, rows, 2)

    def test_tables(self):
        for order in (True, False):
            lines, edges, mesh = decode(sample(order))
            self.assertEqual([len(l) for l in lines], [32]*8)
            self.assertEqual(len(edges), 64)
            self.assertEqual(len(mesh), 4)
            self.assertEqual(lines[5][1][1], 5)

    def test_invalid(self):
        with self.assertRaises(ValueError):
            Disc(io.BytesIO(bytes(2352)))
        buf = sample()
        header = struct.unpack_from("<8I", buf)
        for offset, value in [(16, 0xffffffff), (32, 0x7fc00000), (header[4]+4, 0),
                              (header[4]+8, 32), (header[5]+24, 0x7fc00000),
                              (header[6], 0x7f800000), (32 + 28*32, 0)]:
            bad = bytearray(buf)
            struct.pack_into("<I", bad, offset, value)
            with self.assertRaises(ValueError):
                decode(bad)
        with self.assertRaises(ValueError):
            decode(buf[:-2])

    def test_overpass(self):
        mesh = [(x, y, z) for y in (0, 10) for x,z in [(-2,-2),(2,-2),(2,2),(-2,2)]]
        self.assertEqual(sorted(SurfaceIndex(mesh).heights(1, -1)), [0, 10])
        row = check_lines(mesh, [[(1,9.75,-1),(-1,0,1),(9,0,8)]])
        self.assertEqual((row["hits"], row["split_layers"], row["max_dy"]), (2,2,0.25))


if __name__ == "__main__":
    unittest.main()
