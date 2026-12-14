"""Capture ordinary controls from m2run and verify a native Circuit Pixie replay.

Use the private Revision A build and data described in README.md. No runtime
code is patched here. The verifier only reads the traces after the race.
"""
import argparse
import csv
from itertools import groupby
import json
from math import dist, isfinite
from pathlib import Path
import struct

from probe import check


def controls(trace, path):
    with trace.open(newline="") as f:
        rows = list(csv.DictReader(f))
    frames = [int(r["frame"]) for r in rows]
    check(frames and frames == list(range(frames[0], frames[-1]+1)), "Nonconsecutive control trace")
    with path.open("x", encoding="ascii") as out:
        print("frames", frames[-1]+1, file=out)
        for key in ("steer", "accel", "brake"):
            for value, group in groupby(rows, key=lambda r: int(r[key])):
                check(0 <= value <= 255, "Invalid board input")
                span = list(group)
                print(f"{span[0]['frame']}-{span[-1]['frame']} {key}={value}", file=out)


def audit(ram, reference, start, stride=20):
    # RAM is recorded after tick f. Control and HUD traces use frame f+1.
    size = 4+65536
    trail, passed = [], []
    matched = 0
    with ram.open("rb") as full, reference.open("rb") as sampled:
        tick = 0
        while data := full.read(size):
            check(len(data) == size and struct.unpack_from("<I", data)[0] == tick, "Broken full trace")
            if tick % stride == 0:
                check(sampled.read(size) == data, f"Replay differs at tick {tick}")
                matched += 1
            tick += 1
            if tick < start:
                continue
            check(struct.unpack_from("<II", data, 4+0x1434) == (129, 214), "Not the Pixie road layout")
            seg = struct.unpack_from("<H", data, 4+0x52ac)[0]
            pos = struct.unpack_from("<3f", data, 4+0x519c)
            check(seg < 130 and all(map(isfinite, pos)), "Bad segment or coordinates")
            lap, hud = data[4+0x51ef], data[4+0x10e0]
            if trail:
                prev = trail[-1]
                check(dist(prev[2], pos) < 3, f"Position jumped at frame {tick}")
                check((seg-prev[1]) % 130 in (0, 1), f"Skipped section at frame {tick}")
                if (prev[1], seg) == (129, 0):
                    check(prev[2][0] >= 0 > pos[0] and 140 < pos[2] < 172, "Wrong side of the oval")
                    check(lap == len(passed), "Car lap did not match the line crossing")
                    passed.append(len(trail))
            trail.append((tick, seg, pos, lap, hud))
        check(not sampled.read(1), "Extra reference samples")
    check(len(passed) >= 2, "No full lap after the start line")
    laps = []
    for number, (a, b) in enumerate(zip(passed, passed[1:]), 1):
        route = trail[a:b]
        check([k for k, _ in groupby(pt[1] for pt in route)] == list(range(130)), "Incomplete loop")
        check(b+1 < len(trail) and trail[b+1][4] == number, "HUD did not advance")
        laps.append(dict(lap=number, start=trail[a][0], crossing=trail[b][0],
                         counter_frame=trail[b+1][0], sections=130,
                         distance=round(sum(dist(p[2],q[2]) for p,q in zip(route,trail[a+1:b+1])), 3)))
    return dict(frames=tick, identical_snapshots=matched, laps=laps)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    sub = cli.add_subparsers(dest="action", required=True)
    write = sub.add_parser("controls")
    write.add_argument("trace", type=Path)
    write.add_argument("output", type=Path)
    verify = sub.add_parser("verify")
    verify.add_argument("ram", type=Path)
    verify.add_argument("sampled", type=Path)
    verify.add_argument("--start", type=int, default=838)
    args = cli.parse_args()
    if args.action == "controls":
        controls(args.trace, args.output)
    else:
        print(json.dumps(audit(args.ram, args.sampled, args.start), indent=2))
