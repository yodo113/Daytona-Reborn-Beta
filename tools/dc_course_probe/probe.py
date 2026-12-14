"""Read-only Daytona US Dreamcast course probe. Requires the player's raw Track 3."""
import argparse
import base64
import csv
import json
import math
from pathlib import Path
import struct


# IDs are disc order. See README for the US selection-screen mapping.
TITLES = ("Three Seven Speedway", "Sea-Side Street Galaxy", "Dinosaur Canyon",
          "Desert City", "National Park Speedway", "Circuit Pixie", "Rin Rin Rink",
          "Mermaid Lake")
MODES = ("", "M", "R", "MR")


def check(ok, message):
    if not ok:
        raise ValueError(message)


class Disc:
    """One version only. Do not execute or extract any files by name from the disc."""
    def __init__(self, stream):
        self.stream = stream
        self.size = stream.seek(0, 2)
        check(self.size % 2352 == 0, "Expected raw 2352-byte sectors")
        ip = self.read(45000, 80)
        check(ip[:16] == b"SEGA SEGAKATANA " and ip[64:80] == b"MK-51037  V1.004",
              "Expected US MK-51037 V1.004, high density Track 3")
        pvd = self.read(45016, 2048)
        check(pvd[:7] == b"\x01CD001\x01" and pvd[40:72].rstrip() == b"DAYTONA1",
              "Unexpected ISO volume")
        root = self.read(u32(pvd, 158), u32(pvd, 166))
        self.entries = {}
        offset = 0
        while offset < len(root):
            n = root[offset]
            if n == 0:
                offset += 2048 - offset % 2048
                continue
            entry = root[offset:offset+n]
            check(34 <= n == len(entry) and 33 + entry[32] <= n, "Invalid root entry")
            if not entry[25] & 2:
                name = entry[33:33+entry[32]].decode("ascii").split(";")[0]
                check(name not in self.entries, "Repeated file")
                self.entries[name] = (u32(entry, 2), u32(entry, 10))
            offset += n

    def read(self, lba, size):
        start = (lba - 45000) * 2352
        sectors = (size + 2047) // 2048
        check(0 < size <= 2**21 and 0 <= start <= self.size - 2352*sectors,
              "Bad sector range")
        self.stream.seek(start)
        raw = self.stream.read(2352*sectors)
        check(len(raw) == 2352*sectors, "Truncated track")
        return b"".join(raw[j+16:j+2064] for j in range(0, len(raw), 2352))[:size]


def u32(buf, offset):
    return struct.unpack_from("<I", buf, offset)[0]


def validate(points):
    check(all(abs(v) < 10000 for p in points for v in p), "Non-finite or implausible XYZ")


def steps(points):
    lengths = [math.dist(p, q) for p, q in zip(points, points[1:] + points[:1])]
    check(min(lengths) > .01 and max(lengths) < 30, "Discontinuous path")
    return lengths


def decode(buf):
    check(len(buf) >= 32, "Missing course header")
    _, meta, tail, section_end, index, sections, surfaces, refs = struct.unpack_from("<8I", buf)
    check(32 < index and index+64 == sections < section_end < meta and
          meta+12 == min(surfaces, refs) and refs < tail <= len(buf) and
          surfaces < len(buf) and (tail-refs) % 2 == 0, "Invalid block bounds")
    n = u32(buf, index+4)
    check(30 <= n <= 2000 and section_end-sections == n*164 and
          u32(buf, meta) == n-1, "Inconsistent sections")
    lines, offsets = [], set()
    for k in range(8):
        start, count = struct.unpack_from("<II", buf, index+8*k)
        end = start + n*28
        check(count == n and 32 <= start and end+224 <= index and
              start not in offsets and (start-32) % ((n+8)*28) == 0, "Bad path index")
        offsets.add(start)
        check(buf[start:start+224] == buf[end:end+224], "Missing loop padding")
        line = [struct.unpack_from("<3f", buf, start + j*28) for j in range(n)]
        validate(line)
        steps(line)
        lines.append(line)
    # Slots vary on CS1/CS2. Empty XYZ triples are padding in this revision.
    # The outer samples are an envelope, not confirmed track limits.
    envelope, mid = [], []
    for k in range(n):
        cross = [struct.unpack_from("<3f", buf, sections + 164*k + 4 + slot*20)
                 for slot in range(8)]
        cross = [p for p in cross if any(p)]
        validate(cross)
        check(4 <= len(cross) <= 8 and 6 < math.dist(cross[0], cross[-1]) < 40,
              "Unrecognized section")
        envelope.extend([cross[0], cross[-1]])
        mid.append(tuple((a+b)/2 for a, b in zip(cross[0], cross[-1])))
    steps(mid)
    # CS1 stores the 64-byte records AFTER the index lists.
    end = refs if surfaces < refs else len(buf)
    check((end-surfaces) % 64 == 0, "Invalid surface stride")
    faces = (end-surfaces)//64
    check(faces == 1+max(k for (k,) in struct.iter_unpack("<H", buf[refs:tail])),
          "Surface index out of range")
    mesh = [struct.unpack_from("<3f", buf, i+j) for i in range(surfaces, end, 64)
            for j in (0, 12, 24, 36)]
    validate(mesh)
    return lines, envelope, mesh


def export_obj(path, mesh):
    # Preserve source orientation, repeated vertices and degenerate faces.
    with path.open("w", encoding="ascii") as out:
        out.write("# Diagnostic surface samples in game coordinates. No materials.\n")
        for x, y, z in mesh:
            out.write(f"v {x:.9g} {y:.9g} {z:.9g}\n")
        for i in range(1, len(mesh), 4):
            out.write(f"f {i} {i+1} {i+2} {i+3}\n")


def scan(disc):
    for number, title in enumerate(TITLES):
        for mode in MODES:
            stem = f"CS{number}{mode}"
            name = f"CSDAT{number}{mode}.BIN" if mode else f"CS_DATA{number}.BIN"
            for file in (name, stem+"_POL.BIN", stem+"_TEX.BIN"):
                check(file in disc.entries and disc.entries[file][1] > 0, "Missing "+file)
            lines, envelope, mesh = decode(disc.read(*disc.entries[name]))
            y = [p[1] for p in lines[0]]
            yield dict(id=number, title=title, mode=mode, source=name, n=len(y),
                       faces=len(mesh)//4, length=round(sum(steps(lines[0])), 2),
                       relief=round(max(y)-min(y), 2)), lines, envelope, mesh


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("track", type=Path)
    cli.add_argument("output", type=Path, help="new directory outside the source tree")
    cli.add_argument("--obj", action="store_true", help="also export base variant surface samples")
    args = cli.parse_args()
    with args.track.open("rb") as raw:
        data = list(scan(Disc(raw)))
    args.output.mkdir(parents=True, exist_ok=False)
    with (args.output/"inventory.csv").open("w", newline="", encoding="utf8") as f:
        table = csv.DictWriter(f, fieldnames=list(data[0][0]))
        table.writeheader()
        for info, _, _, mesh in data:
            table.writerow(info)
            if args.obj and not info["mode"]:
                export_obj(args.output/f"CS{info['id']}.obj", mesh)
    records = []
    for info, lines, envelope, mesh in data:
        block = b"".join(struct.pack("<3f", *v) for group in (envelope, *lines, mesh) for v in group)
        records.append(dict(**info, raw=base64.b64encode(block).decode("ascii")))
    template = Path(__file__).with_name("viewer.html").read_text(encoding="utf8")
    (args.output/"Circuits.html").write_text(template.replace("/*RECORDS*/[]", json.dumps(records)), encoding="utf8")
    print(len(records), "layouts,", sum(r["n"] for r in records), "sections,",
          sum(r["faces"] for r in records), "surface records")


if __name__ == "__main__":
    main()
