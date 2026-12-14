"""Geometry-only consistency check. No changes to the arcade physics."""
import argparse
from collections import defaultdict
import csv
from math import floor
from pathlib import Path
from statistics import median

from probe import Disc, scan


class SurfaceIndex:
    # Bucket triangles in XZ. At a bridge consider every height under each
    # point. The closest layer here uses its supplied reference Y, not vehicle Y.
    def __init__(self, mesh):
        self.grid = defaultdict(list)
        for i in range(0, len(mesh), 4):
            p, q, r, s = mesh[i:i+4]
            for a, b, c in [(p, q, r), (p, r, s)]:
                x, y, z = a
                ux, uy, uz = (t-u for t, u in zip(b, a))
                vx, vy, vz = (t-u for t, u in zip(c, a))
                area = ux*vz-uz*vx
                if abs(area) < 1e-6:
                    continue
                rec = (x, y, z, ux, uy, uz, vx, vy, vz, 1/area)
                for j in range(floor(min(x, b[0], c[0])/16), floor(max(x, b[0], c[0])/16)+1):
                    for k in range(floor(min(z, b[2], c[2])/16), floor(max(z, b[2], c[2])/16)+1):
                        self.grid[j, k].append(rec)

    def heights(self, px, pz):
        for x, y, z, ux, uy, uz, vx, vy, vz, inv in self.grid.get((floor(px/16), floor(pz/16)), ()):
            u = ((px-x)*vz - (pz-z)*vx)*inv
            v = ((pz-z)*ux - (px-x)*uz)*inv
            if u >= -1e-6 and v >= -1e-6 and u+v <= 1.000001:
                yield y+uy*u+vy*v


def check_lines(mesh, lines):
    index = SurfaceIndex(mesh)
    errors = []
    multi = hits = total = 0
    for line in lines:
        for x, y, z in line:
            total += 1
            heights = list(index.heights(x, z))
            if not heights:
                continue
            if max(heights) - min(heights) > 3:
                multi += 1
            errors.append(min(abs(h-y) for h in heights))
            hits += 1
    errors.sort()
    return dict(samples=total, hits=hits, split_layers=multi,
                median_dy=round(median(errors), 5) if errors else "",
                p99_dy=round(errors[int(.99*len(errors))], 5) if errors else "",
                max_dy=round(max(errors), 5) if errors else "")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("track", type=Path)
    parser.add_argument("csv", type=Path)
    args = parser.parse_args()
    with args.track.open("rb") as raw, args.csv.open("x", newline="", encoding="utf8") as out:
        table = None
        for meta, lines, _, mesh in scan(Disc(raw)):
            row = dict(source=meta["source"], **check_lines(mesh, lines))
            if table is None:
                table = csv.DictWriter(out, fieldnames=list(row))
                table.writeheader()
            table.writerow(row)
            if not meta["mode"]:
                print(*row.values())
