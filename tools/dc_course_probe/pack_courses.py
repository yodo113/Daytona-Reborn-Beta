"""Prepare local solo layouts and their C++ catalogue. No menu code or disc executable is imported."""
import argparse
import math
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor, as_completed
from contextlib import contextmanager
from pathlib import Path
import os
import re
import shutil
import struct
import subprocess
import tempfile
from zipfile import BadZipFile, ZipFile
from zlib import crc32

from chd import extract_track3
from probe import Disc, check
from prepare_pixie import REGIONS, UNCHANGED, verify_program

# Disc id, NOT an arcade RaceCourse. The first three menu rows remain native.
TRACKS = {
    # title, laps, timing gates incl. finish, US road header (last section, step count)
    3: ("Desert City", 4, 3, (464, 527)),
    4: ("National Park Speedway", 4, 3, (425, 485)),
    5: ("Circuit Pixie", 8, 1, (129, 214)),
    6: ("Rin Rin Rink", 6, 2, (499, 588)),
    7: ("Mermaid Lake", 6, 3, (499, 596)),
}
BASE = 0x02000000


# Extra layouts run in independent images of arcade slot zero. Its eight
# waypoint lists live together in the data half of the program ROM, behind
# the three original pointer tables. Do not change the pointers or any code.
PIT_OFFSET = 0x30EC0
PIT_SIZE = 8 * 7 * 16


def with_pit_stalls(raw, stalls, shift):
    check(len(raw) >= PIT_OFFSET + PIT_SIZE and
          struct.unpack_from("<I", raw, 0xE758)[0] == 0x230E50 and
          struct.unpack_from("<I", raw, 0x30E50)[0] == 0x230E60 and
          struct.unpack_from("<8I", raw, 0x30E60) ==
          tuple(0x200000 + PIT_OFFSET + k * 7 * 16 for k in range(8)),
          "Unexpected slot zero pit layout")
    check(len(stalls) == 8 and all(len(row) == 7 for row in stalls), "Incomplete pit routes")
    data = bytearray(raw)
    pos = PIT_OFFSET
    for row in stalls:
        for x, z, speed in row:
            check(-10000 < x + shift < 10000 and -10000 < z < 10000 and 0 <= speed <= 500,
                  "Invalid pit waypoint")
            struct.pack_into("<3fI", data, pos, x + shift, z, speed, 0)
            pos += 16
    return bytes(data)


# The crew is spawned from a separate set of data, even in a solo race.
# Keep the six original animation and tool bindings. Move each base, turn
# each worker towards the car and put their feet on the converted surface.
CREW_BASE = 0x36F68
CREW_POSE = 0x370F8


def with_pit_crew(raw, height):
    check(len(raw) >= CREW_POSE + 6 * 32 and
          struct.unpack_from("<I", raw, 0x36F58)[0] == 0x200000 + CREW_BASE and
          struct.unpack_from("<I", raw, 0x370E8)[0] == 0x200000 + CREW_POSE,
          "Unexpected slot zero crew layout")
    data = bytearray(raw)
    for k in range(8):
        start = PIT_OFFSET + k * 7 * 16
        lane_x, lane_z = struct.unpack_from("<2f", raw, start + 2 * 16)
        x, z = struct.unpack_from("<2f", raw, start + 4 * 16)
        end_x, end_z = struct.unpack_from("<2f", raw, start + 5 * 16)
        dx, dz = end_x - x, end_z - z
        length = math.hypot(dx, dz)
        check(length > 1, "Missing pit exit direction")
        dx, dz = dx / length, dz / length
        side = dx * (z - lane_z) - dz * (x - lane_x)
        # The game coasts about 70 cm past the final braking marker.
        x, z = x + .70 * dx, z + .70 * dz
        y = height(x, z)
        struct.pack_into("<3f", data, CREW_BASE + 16 * k, x, y, z)
        # Solo uses stall zero. All eight stalls share the six poses.
        if k:
            continue
        yaw = round(math.atan2(dz, dx) * 32768 / math.pi)
        for j in range(6):
            entry = CREW_POSE + 32 * j
            forward, up, across, facing = struct.unpack_from("<3fh", raw, entry + 12)
            if side < 0:
                across = -across
                # Actor yaw is measured from the forward axis. Mirroring
                # across it swaps the left and right quarter turns.
                facing = -facing
            ox, oz = dx * forward - dz * across, dz * forward + dx * across
            lift = height(x + ox, z + oz) - y
            check(abs(lift) < .5, "Crew outside the pit surface")
            struct.pack_into("<3fH", data, entry + 12, ox, up + lift, oz, (facing + yaw) & 0xffff)
    return bytes(data)


def place_crew(b, layout, raw):
    ground = b.tgp.decode_ground(layout, 0)

    def height(x, z):
        hit = b.tgp.query(ground, x, 0, z)
        check(hit is not None, "No ground under pit stall")
        return hit[0]

    return with_pit_crew(raw, height)


def time_tables(b, raw, ident, lengths, passes):
    """Slot zero's original timing assumes zero intermediate checkpoints."""
    data = bytearray(raw)

    def offset(addr):
        check(BASE <= addr <= BASE + len(data) - 4 and addr % 4 == 0, "Invalid data pointer")
        return addr - BASE

    def get(addr):
        return struct.unpack_from("<I", data, offset(addr))[0]

    def put(addr, value):
        struct.pack_into("<I", data, offset(addr), value)

    steps = get(b.C.record_address(0) + 4)
    check((get(steps), get(steps + 4)) == TRACKS[ident][3], "Mismatched road data")
    lo, size = b.tgp.DATA_FREE
    need = 4 * 4 * sum(1 + n * passes for n in lengths)
    free = re.search(bytes([255]) + b'{%d,}' % (need + 3), raw[lo:lo + size])
    check(free is not None, "No room for timing data")
    cursor = (lo + free.start() + 3) & ~3
    for mode, laps in enumerate(lengths):
        counts = get(0x02805234 + 4 * mode)
        check(get(counts) == (8, 20, 80)[mode], "Not the expected Revision A lap table")
        put(counts, laps)
        levels = get(get(0x02805228 + 4 * mode))
        for difficulty in range(4):
            start, lap = b.RACE_TIMES[ident][mode, difficulty]
            check(len(lap) == passes, "Wrong number of checkpoints")
            words = b.race_table(start, lap, 1 + laps * passes)
            put(levels + 4 * difficulty, BASE + cursor)
            struct.pack_into("<%dI" % len(words), data, cursor, *words)
            cursor += 4 * len(words)
    return data


@contextmanager
def staged_output(output, expected=None):
    """Keep both the current install and any unfinished conversion out of the result."""
    check(not os.path.lexists(output), "Use a fresh output directory")
    catalog = expected.read_text(encoding="ascii") if expected else None
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".reborn-", dir=output.parent) as scratch:
        pack = Path(scratch) / "courses"
        pack.mkdir()
        yield pack
        generated = (pack / "reborn_courses.inc").read_text(encoding="ascii")
        check(len(generated.splitlines()) == len(TRACKS), "Unfinished course catalogue")
        check(catalog is None or catalog == generated, "Courses do not match this build")
        check(not os.path.lexists(output), "Output was created during conversion")
        pack.rename(output)


CUE_LIMIT, TRACK_LIMIT = 65536, 1200000000


def disc_kind(path):
    """".zip", ".7z" or ".chd" by what the file holds, as a disc may carry the other's name; else its extension."""
    with path.open("rb") as stream:
        start = stream.read(8)
    if start[:6] == b"7z\xbc\xaf\x27\x1c":
        return ".7z"
    if start == b"MComprHD":
        return ".chd"
    return ".zip" if start[:4] == b"PK\x03\x04" else path.suffix.lower()


def track_name(text):
    """The file of data track 3 in a cue sheet: a plain name, never a path."""
    filename = track = None
    for line in text.splitlines():
        line = line.strip()
        if re.match(r'FILE\b', line, re.I):
            match = re.fullmatch(r'FILE\s+"([^"/\\:]+\.bin)"\s+BINARY', line, re.I)
            check(match is not None, "Expected local BIN files next to the cue")
            filename = match[1]
        if re.match(r'TRACK\s+0*3\b', line, re.I):
            check(track is None and filename and re.fullmatch(r'TRACK\s+0*3\s+MODE1/2352', line, re.I),
                  "Expected a single raw data track 3")
            track = filename
    check(track, "Missing local Track 3")
    return track


def unpack_zip(archive, temp):
    """The cue sheet and its data track, wherever they are in the archive."""
    try:
        with ZipFile(archive) as disc:
            cues = [m for m in disc.infolist() if m.filename.lower().endswith(".cue")]
            check(len(cues) == 1, "Expected one .cue in this .zip: it is not the Dreamcast disc")
            check(cues[0].file_size <= CUE_LIMIT, "Unexpected cue sheet")
            sheet = disc.read(cues[0])
            name = track_name(sheet.decode("utf-8-sig"))
            track = cues[0].filename.rpartition("/")[0]
            track = (track + "/" if track else "") + name
            members = [m for m in disc.infolist() if m.filename.lower() == track.lower()]
            check(len(members) == 1, "Missing in this .zip: " + name)
            check(members[0].file_size <= TRACK_LIMIT, "Unexpected member size: " + name)
            # Keep member names away from Windows devices and reserved paths.
            check(not Path(name).is_reserved() and not any(ord(c)<32 or c in '<>|?*' for c in name), "Invalid track name")
            with disc.open(members[0]) as source, (temp / name).open("xb") as out:
                shutil.copyfileobj(source, out, 1024 * 1024)
    except (BadZipFile, NotImplementedError, RuntimeError) as exc:  # damaged, exotic or with a password
        raise ValueError(f"Cannot read this .zip: {exc}") from exc
    cue = temp / "disc.cue"
    cue.write_bytes(sheet)
    return cue


def unpack_chd(disc, temp):
    """Data track 3 of a GD-ROM image, with a cue sheet for it."""
    with (temp / "track03.bin").open("xb") as out:
        extract_track3(disc, out)
    cue = temp / "disc.cue"
    cue.write_text('FILE "track03.bin" BINARY\n  TRACK 03 MODE1/2352\n    INDEX 01 00:00:00\n', encoding="ascii")
    return cue


def unpack_us(archive, temp):
    """Only read the US cue and data track. No names or paths supplied by the archive."""
    if os.name == "nt":
        read = [Path(os.environ["SystemRoot"]) / "System32/tar.exe", "-xOf"]
    elif tar := shutil.which("bsdtar"):
        read = [tar, "-xOf"]
    else:
        seven = next(filter(None, map(shutil.which, ("7z", "7zz", "7za", "7zr"))), None)
        check(seven is not None, "Nothing here opens .7z files: extract the disc, then choose its .cue")
        read = [seven, "x", "-so", "-bd"]

    def extract(name, limit):
        with (temp / name).open("xb") as out, subprocess.Popen(
                [*read, archive, name], stdout=subprocess.PIPE) as proc:
            try:
                while chunk := proc.stdout.read(1024 * 1024):
                    check(out.tell() + len(chunk) <= limit, "Unexpected member size: " + name)
                    out.write(chunk)
                check(proc.wait() == 0 and out.tell(), "Missing or damaged archive member: " + name)
            finally:
                if proc.poll() is None:
                    proc.kill()

    cue = temp / "Daytona USA (USA).cue"
    # Each member needs a full pass over the solid archive: read both at once.
    with ThreadPoolExecutor(2) as pool:
        members = [pool.submit(extract, name, limit) for name, limit in (
            (cue.name, CUE_LIMIT), ("Daytona USA (USA) (Track 3).bin", TRACK_LIMIT))]
        for member in members:
            member.result()
    return cue


def check_cue(cue):
    check(cue.suffix.lower() == ".cue" and cue.stat().st_size <= CUE_LIMIT, "Expected US .cue, .chd, .zip or .7z")
    track = cue.parent / track_name(cue.read_text(encoding="utf-8-sig"))
    check(track.is_file() and track.resolve().parent == cue.parent.resolve(),
          "Missing local Track 3")
    with track.open("rb") as stream:
        Disc(stream)  # Validate product, revision and ISO volume before any conversion.
    return track


def build(args):
    with staged_output(args.output, args.expected_catalog) as pack:
        cue = args.cue
        if not args.cache:
            kind = disc_kind(cue)
            if kind == ".chd":
                print("Reading US disc image", flush=True)
                cue = unpack_chd(cue, pack.parent)
            elif kind == ".zip":
                print("Reading US disc archive", flush=True)
                cue = unpack_zip(cue, pack.parent)
            elif kind == ".7z":
                print("Reading US disc archive", flush=True)
                cue = unpack_us(cue, pack.parent)
            check_cue(cue)
        convert(args, cue, pack)


def read_stock(args):
    from dtools.convert import build as b
    if not getattr(args, "from_import", False):
        return b.RomSet.from_zip(args.rom)
    # m2import validates both ZIP and 7z sets. Only the populated prefixes
    # of the five interleaved regions are inputs to the converter.
    from dtools.arcade.romset import REGION_SIZES
    images = {}
    for name, field in REGIONS.items():
        with (args.chips / (name + ".bin")).open("rb") as stream:
            images[field] = stream.read(REGION_SIZES[field])
    return b.RomSet(**images, extra={})


def convert_course(args, cue, pack, ident):
    """One course, in its own process: returns its catalogue line."""
    from dtools.convert import build as b
    stock = read_stock(args)
    title, normal, passes, _ = TRACKS[ident]
    # Longer races use the same multipliers as Beginner, Advanced and Expert.
    lengths = (normal, normal * 5 // 2, normal * 10)
    layout = None
    if not args.cache:
        with tempfile.TemporaryDirectory(dir=pack.parent) as cache, b.DcDisc.open(cue) as dc:
            old_cache = os.environ.get("DAYTONA_OUT")
            # Keep National Park's original dense road strips on this target.
            old_eps = b.REMESH.pop(4, None)
            try:
                os.environ["DAYTONA_OUT"] = cache
                from dtools.dc.exe import pit_stalls
                stalls = pit_stalls(dc.read(b.EXE_NAME), ident)
                layout = b.converted_set(stock, dc, ident, slot=0, scenery="model", road_copy=True)
            finally:
                if old_eps is not None:
                    b.REMESH[4] = old_eps
                if old_cache is None:
                    os.environ.pop("DAYTONA_OUT", None)
                else:
                    os.environ["DAYTONA_OUT"] = old_cache
    dest = pack / f"cs{ident}"
    dest.mkdir()
    checks = []
    for name, field in REGIONS.items():
        filename = name + ".bin"
        original = (args.chips / filename).read_bytes()
        base = getattr(stock, field)
        check(original.startswith(base), f"Wrong base for {name}")
        if layout is not None:
            region = getattr(layout, field)
            check(len(region) == len(base), f"Wrong size for {name}")
            raw = region + original[len(region):]
        else:
            raw = (args.cache / dest.name / filename).read_bytes()
            check(len(raw) == len(original), f"Wrong size for cached {name}")
        if name == "program":
            verify_program(original, raw)
            if layout is not None:
                raw = with_pit_stalls(raw, stalls, b.SHIFT.get(ident, 0.0))
                raw = place_crew(b, layout, raw)
            else:
                area = slice(PIT_OFFSET, PIT_OFFSET + PIT_SIZE)
                crew = slice(CREW_BASE, CREW_BASE + 8 * 16)
                check(raw[area] != original[area] and raw[crew] != original[crew],
                      "Cache lacks Dreamcast pit routes or crew. Rebuild from disc.")
        if name == "main_data":
            raw = time_tables(b, raw, ident, lengths, passes)
        (dest / filename).write_bytes(raw)
        checks.append("0x%08xu" % crc32(raw))
    if args.bench:
        for name in UNCHANGED:
            (dest / (name + ".bin")).write_bytes((args.chips / (name + ".bin")).read_bytes())
    return '    {"%s", {%s}, {%s}},' % (title, ", ".join(map(str, lengths)), ", ".join(checks))


def convert(args, cue, pack):
    progress = getattr(args, "progress", None) or (lambda done: None)
    jobs = max(1, min(len(TRACKS), getattr(args, "jobs", None) or 1))
    # What a worker process needs: a callback cannot be sent to it.
    plain = argparse.Namespace(**{k: v for k, v in vars(args).items() if k != "progress"})
    print(f"Preparing {len(TRACKS)} courses, {jobs} at a time", flush=True)
    progress(0)
    with ProcessPoolExecutor(jobs) as pool:
        work = {pool.submit(convert_course, plain, cue, pack, ident): ident for ident in TRACKS}
        try:
            for done, course in enumerate(as_completed(work), 1):
                course.result()
                print("Prepared", TRACKS[work[course]][0], flush=True)
                progress(done)
        except BaseException:
            pool.shutdown(wait=True, cancel_futures=True)
            raise
    entries = [course.result() for course in work]  # in course order
    # Generate last, so the optional build cannot accept an unfinished pack.
    (pack / "reborn_courses.inc").write_text("\n".join(entries) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for param in ("rom", "cue", "chips", "output"):
        parser.add_argument(param, type=Path)
    parser.add_argument("--cache", type=Path, help="Reuse local untimed converted cs3..cs7 sets")
    parser.add_argument("--expected-catalog", type=Path, help="Require an exact match for this private build")
    parser.add_argument("--bench", action="store_true", help="Include unmodified ROM regions for m2run")
    parser.add_argument("--jobs", type=int, default=1, help="Courses converted at the same time")
    build(parser.parse_args())
