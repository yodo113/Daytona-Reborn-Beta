"""Compare Reborn's native ground answers against the supplied Dreamcast samples."""
import argparse
import csv
from pathlib import Path
import subprocess

from probe import Disc, check, scan
from surface_check import SurfaceIndex


def assess(lines, index, rows, count):
    samples = misses = stacked = wrong_level = off_surface = 0
    max_dy = max_error = 0.0
    points = (point for line in lines for point in line)
    for (x, y, z), row in zip(points, rows, strict=True):
        samples += 1
        heights = list(index.heights(x, z))
        check(bool(heights), "No independent reference surface")
        split = max(heights)-min(heights) > 3
        stacked += split
        poly, answer = row.split()
        if int(poly) == 0xffffffff:
            misses += 1
            continue
        check(0 <= int(poly) < count, "Invalid native polygon")
        expected = min(heights, key=lambda h: abs(y-h))
        h = float(answer)
        error = abs(h-expected)
        wrong_level += split and error > 3
        # The source trajectory need not lie exactly on the surface.
        # Compare to the independent triangle plane nearest its reference Y.
        off_surface += not error <= 0.01
        max_error = max(max_error, error)
        max_dy = max(max_dy, abs(y-h))
    return dict(samples=samples, stacked=stacked, misses=misses, wrong_level=wrong_level,
                over_0_01=off_surface, max_surface_delta=round(max_error, 7),
                max_path_delta=round(max_dy, 7))


def run(disc, binary, rom):
    for info, lines, _, mesh in scan(disc):
        source = info["source"]
        cs = info["id"]
        slot = str(cs) if cs < 3 and not info["mode"] else "-"
        blob = disc.read(*disc.entries[source])
        index = SurfaceIndex(mesh)
        # Test both the fault and the fix on the figure eight. 48 is the
        # next grid multiple above the lowest surface's depth (40.5).
        for lift in ((0, 48) if cs == 7 else (0,)):
            result = subprocess.run([binary, rom, slot, str(lift)], input=blob,
                                    capture_output=True, timeout=30)
            check(result.returncode == 0, source+" "+result.stderr.decode(errors="replace"))
            header, *rows = result.stdout.splitlines()
            road, faces, diff, outside, words = map(int, header.split())
            check(faces == info["faces"], "Surface count mismatch for "+source)
            yield dict(source=source, title=info["title"], lift=lift, control=cs == 7 and not lift,
                       steps=road, polygons=faces, stock_slot=slot, road_diff=diff if slot != "-" else "",
                       offroad_diff=outside if slot != "-" else "", list_words=words,
                       **assess(lines, index, rows, faces))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("track", "rom", "binary", "report"):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    with args.track.open("rb") as raw:
        results = list(run(Disc(raw), args.binary.resolve(), args.rom.resolve()))
    with args.report.open("x", newline="", encoding="utf8") as out:
        table = csv.DictWriter(out, fieldnames=list(results[0]))
        table.writeheader()
        table.writerows(results)
    for control in (True, False):
        group = [r for r in results if r["control"] == control]
        print("Control" if control else "Candidate", len(group), "layouts",
              {k: sum(r[k] for r in group) for k in
               ("samples", "stacked", "misses", "wrong_level", "over_0_01")})
    if any(r["misses"] or r["over_0_01"] for r in results if not r["control"]):
        raise SystemExit("Inspect the outlying samples before using the converted ground")


if __name__ == "__main__":
    main()
