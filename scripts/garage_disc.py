"""Saturn garage input. Read only local data, never extract archive paths or audio."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile

LIMIT = 40 * 1024 * 1024  # enough for the car files on either data track
MEDIA = {".bin", ".img", ".iso", ".mdf", ".raw"}
SIGNATURE = b"SEGA SEGASATURN"


def need(ok, detail):
    if not ok:
        raise ValueError(detail)


def cue_file(data):
    need(len(data) <= 131072, "Oversize cue sheet")
    try:
        text = data.decode("utf-8-sig")
    except UnicodeDecodeError:
        text = data.decode("cp1252")
    name = None
    for line in text.splitlines():
        m = re.match(r'^\s*FILE\s+(?:"([^"]+)"|(.+?))\s+BINARY\s*$', line, re.I)
        if m:
            name = m[1] or m[2]
        if re.match(r'^\s*TRACK\s+0*1\s+MODE[12]/', line, re.I):
            need(name and name not in (".", "..") and not re.search(r'[/\\:\x00]', name),
                 "The cue must name a local data file")
            need(Path(name).suffix.lower() in MEDIA, "Unsupported data track")
            return name
    raise ValueError("No first data track in cue")


def read_member(stream, limit):
    if limit is not None:
        return stream.read(limit)
    # A CHD needs random access to its map and hunks. Never materialise an
    # archive-provided path or load an entire mixed-mode disc into memory.
    with tempfile.TemporaryFile() as tmp:
        while chunk := stream.read(1024 * 1024):
            need(tmp.tell() + len(chunk) <= 1152 * 1024 * 1024, "Oversize Saturn CHD")
            tmp.write(chunk)
        return chd_track(tmp)


def tar_bytes(path, member, limit):
    tar = (Path(os.environ["SystemRoot"]) / "System32/tar.exe" if os.name == "nt"
           else shutil.which("bsdtar"))
    need(tar and Path(tar).is_file(), "Extract the archive locally and select its cue or data track")
    cmd = [tar, "-tf" if member is None else "-xOf", path.resolve()]
    if member is not None:
        need(not member.startswith(("-", "@", "/", "\\")) and ".." not in member.split("/")
             and not any(c in member for c in '\0:*?\\'), "Invalid archive member")
        # libarchive uses glob syntax even for an explicit filename.
        cmd += ["--", member.replace("[", "[[]")]
    if os.name == "nt":
        seven = Path(os.environ.get("ProgramFiles", r"C:\Program Files"))/"7-Zip"/"7z.exe"
        if seven.is_file():
            cmd = [seven, "l", "-slt", "-ba", "-sccUTF-8", "--", path.resolve()] if member is None else [
                seven, "x", "-so", "-bd", "-spd", "--", path.resolve(), member]
    with subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)) as proc:
        try:
            data = read_member(proc.stdout, limit)
            if limit is None or len(data) < limit:
                need(proc.wait(timeout=20) == 0, "Cannot open archive")
            if member is None and cmd[1] == "l":
                need(len(data) < limit, "Oversize listing")
                return b"\n".join(row[7:].replace(b"\\",b"/") for row in data.splitlines() if row.startswith(b"Path = "))
            return data
        finally:
            if proc.poll() is None:
                proc.kill()


def archive_track(names, read):
    need(len(names) < 4096, "Too many archive entries")
    cues = [n for n in names if n.lower().endswith(".cue")]
    tracks = [n for n in names if Path(n).suffix.lower() in MEDIA]
    chds = [n for n in names if n.lower().endswith(".chd")]
    if chds:
        need(len(chds) == 1 and not cues and not tracks, "Choose a single Saturn disc")
        return read(chds[0], None)
    if len(cues) == 1:
        name = cue_file(read(cues[0], 131073))
        parent = cues[0].rpartition("/")[0]
        key = (parent + "/" if parent else "") + name
        tracks = [t for t in tracks if t.casefold() == key.casefold()]
    elif len(tracks) > 1:
        tracks = [n for n in tracks if re.search(r'(?:track[ _.-]*|[ _.-])0*1\)?\.[^.]+$', n, re.I)]
    need(len(tracks) == 1 and len(cues) <= 1, "Select one disc with a single data track")
    return read(tracks[0], LIMIT)


def chd_track(stream):
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/dc_course_probe"))
    from chd import Chd, SECTOR
    disc = Chd(stream)
    start, frames, kind = disc.track(1)
    need(start == 0 and 0 < frames <= 450000 and kind in ("MODE1_RAW", "MODE1", "MODE2_RAW", "MODE2_FORM1"),
         "Not a Saturn data track")
    out = bytearray()
    for n in range(0, min(frames, LIMIT // SECTOR), disc.frames):
        raw = disc.sectors(n // disc.frames)[:(frames-n)*SECTOR]
        if kind in ("MODE1", "MODE2_FORM1"):
            raw = b"".join(raw[i:i+2048] for i in range(0, len(raw), SECTOR))
        out.extend(raw)
    return out


def sectors(raw):
    # A complete image can have an index-00 lead-in. Validate both the Saturn
    # boot record and the ISO primary descriptor before trusting the stride.
    at = raw.find(SIGNATURE, 0, 1024*1024)
    need(at >= 0, "Missing Saturn header")
    for stride in (2048, 2352, 2448, 2336):
        if raw[at+16*stride:at+16*stride+6] == b'\x01CD001':
            need(b"DAYTONA" in raw[at+96:at+208].upper(), "Expected a Daytona Saturn disc")
            return b''.join(raw[i:i+2048] for i in range(at, len(raw)-2047, stride))
    raise ValueError("Missing ISO volume")


def read_disc(path):
    path = path.resolve(strict=True)
    need(path.is_file(), "Choose a disc image")
    ext = path.suffix.lower()
    with path.open("rb") as f:
        sig = f.read(8)
    if sig == b"MComprHD":
        with path.open("rb") as stream:
            raw = chd_track(stream)
    elif sig.startswith(b"PK\x03\x04"):
        with ZipFile(path) as z:
            def read(name, limit):
                with z.open(name) as f:
                    return read_member(f, limit)
            raw = archive_track(z.namelist(), read)
    elif sig.startswith((b"7z\xbc\xaf\x27\x1c", b"Rar!\x1a\x07")):
        listing = tar_bytes(path, None, 524288)
        need(len(listing) < 524288, "Oversize archive listing")
        raw = archive_track(listing.decode("utf-8").splitlines(),
                            lambda name, limit: tar_bytes(path, name, limit))
    else:
        if ext in (".cue", ".ccd", ".mds"):
            if ext == ".cue":
                with path.open("rb") as f:
                    name = cue_file(f.read(131073))
            else:
                name = path.with_suffix(".img" if ext == ".ccd" else ".mdf").name
            candidate = (path.parent/name).resolve(strict=True)
            need(candidate.parent == path.parent and candidate.is_file(), "Missing local data track")
            path = candidate
        with path.open("rb") as f:
            raw = f.read(LIMIT)
    return sectors(raw)
