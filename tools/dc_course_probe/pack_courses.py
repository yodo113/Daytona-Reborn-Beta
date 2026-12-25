"""Prepare local solo layouts and their C++ catalogue. No menu code or disc executable is imported."""
import argparse
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor, as_completed
from contextlib import contextmanager
from pathlib import Path
import os
import re
import struct
import subprocess
import tempfile
from zlib import crc32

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


def unpack_us(archive, temp):
    """Only read the US cue and data track. No names or paths supplied by the archive."""
    tar = Path(os.environ["SystemRoot"]) / "System32/tar.exe" if os.name == "nt" else "bsdtar"

    def extract(name, limit):
        with (temp / name).open("xb") as out, subprocess.Popen(
                [tar, "-xOf", archive, name], stdout=subprocess.PIPE) as proc:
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
            (cue.name, 65536), ("Daytona USA (USA) (Track 3).bin", 1200000000))]
        for member in members:
            member.result()
    return cue


def check_cue(cue):
    check(cue.suffix.lower() == ".cue" and cue.stat().st_size <= 65536, "Expected US .cue or .7z")
    filename = None
    track = None
    for line in cue.read_text(encoding="utf-8-sig").splitlines():
        line = line.strip()
        if re.match(r'FILE\b', line, re.I):
            match = re.fullmatch(r'FILE\s+"([^"/\\:]+\.bin)"\s+BINARY', line, re.I)
            check(match is not None, "Expected local BIN files next to the cue")
            filename = cue.parent / match[1]
        if re.match(r'TRACK\s+0*3\b', line, re.I):
            check(track is None and filename and re.fullmatch(r'TRACK\s+0*3\s+MODE1/2352', line, re.I),
                  "Expected a single raw data track 3")
            track = filename
    check(track and track.is_file() and track.resolve().parent == cue.parent.resolve(),
          "Missing local Track 3")
    with track.open("rb") as stream:
        Disc(stream)  # Validate product, revision and ISO volume before any conversion.
    return track


def build(args):
    with staged_output(args.output, args.expected_catalog) as pack:
        cue = args.cue
        if not args.cache:
            if cue.suffix.lower() == ".7z":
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
