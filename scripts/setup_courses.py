"""Optional solo courses for Windows setup. Only the local player supplies game data."""
from argparse import Namespace
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from zlib import crc32

ROOT = Path(__file__).resolve().parents[1]
REVISION = "c81296097ad3ae24840a27b9318955024ffd8c57"
REPOSITORY = "https://github.com/ppeltriaux/daytona-usa-extended.git"
NUMPY = "2.5.5"
# SHA-256 of the titles, lap counts and region checksums with LF endings.
# Verify before including the generated file in a C++ build.
CATALOG = "1d270079c51f888389aa97dd4a2e1999ce6308016c206e07a6145df10aceda51"
REGIONS = ("program", "main_data", "copro_data", "polygons", "textures")
SIZES = (2, 32, 8, 16, 16)  # MiB after m2import
DISC_ERROR = 13


def verify(folder):
    catalog = (folder / "reborn_courses.inc").read_text(encoding="ascii")
    if hashlib.sha256(catalog.encode("ascii")).hexdigest() != CATALOG:
        raise ValueError("The imported layouts do not match this version of the game.")
    for index, line in enumerate(catalog.splitlines(), 3):
        checks = re.findall(r"0x([0-9a-f]{8})u", line)
        if len(checks) != len(REGIONS):
            raise ValueError("Incomplete layout catalogue")
        for name, size, checksum in zip(REGIONS, SIZES, checks):
            path = folder / f"cs{index}" / (name + ".bin")
            if path.stat().st_size != size << 20 or crc32(path.read_bytes()) != int(checksum, 16):
                raise ValueError(f"Course {index+1}: invalid {name}")


def dependencies(build):
    repo = ROOT / "extern/daytona-extended"
    repo.mkdir(parents=True, exist_ok=True)
    git = ["git", "-C", str(repo)]
    if not (repo / ".git").is_dir():
        subprocess.run(git + ["init", "--quiet"], check=True)
    if subprocess.run(git + ["cat-file", "-e", REVISION + "^{commit}"], stderr=subprocess.DEVNULL).returncode:
        subprocess.run(git + ["fetch", "--depth=1", "--no-tags", REPOSITORY, REVISION], check=True)
    subprocess.run(git + ["checkout", "--quiet", "--detach", REVISION], check=True)
    if subprocess.check_output(git + ["status", "--porcelain", "--", "dtools", "LICENSE"]).strip():
        raise ValueError("Unexpected changes in the local converter")
    libraries = build / ("converter-python-" + NUMPY)
    if not libraries.exists():
        with tempfile.TemporaryDirectory(dir=build) as scratch:
            target = Path(scratch) / "packages"
            subprocess.run([sys.executable, "-I", "-m", "pip", "install", "--disable-pip-version-check",
                            "--only-binary=:all:", "--no-deps", "--target", str(target),
                            "numpy==" + NUMPY], check=True)
            target.rename(libraries)
    sys.path[:0] = [str(ROOT / "tools/dc_course_probe"), str(repo), str(libraries)]
    return repo


def prepare(build, disc, jobs=1, progress=None):
    if not disc.is_file() or disc.suffix.lower() not in (".cue", ".7z", ".zip", ".chd"):
        raise ValueError("Select your US Dreamcast disc MK-51037 V1.004 (.cue with Track 3, .7z, .zip or .chd).")
    if sys.version_info < (3, 12):
        raise ValueError("Python 3.12 or newer is required")
    print("Preparing five single-player courses from the local US disc.", flush=True)
    repo = dependencies(build)
    import pack_courses
    chips = build / "rom_cache/daytona"
    digest = hashlib.sha256()
    sources = [disc]
    if pack_courses.disc_kind(disc) == ".cue":
        sources.append(pack_courses.check_cue(disc))
    for source in sources:
        with source.open("rb") as stream:
            digest.update(hashlib.file_digest(stream, "sha256").digest())
    # The same disc can produce a different pack when the converter changes.
    folder = build / ("dc-" + digest.hexdigest()[:20] + "-" + CATALOG[:8])
    if not folder.exists():
        with tempfile.TemporaryDirectory(dir=build) as scratch:
            stage = Path(scratch) / "pack"
            pack_courses.build(Namespace(cue=disc, output=stage, chips=chips, cache=None,
                                         from_import=True, bench=False, expected_catalog=None,
                                         jobs=min(jobs, os.cpu_count() or 1), progress=progress))
            verify(stage)
            shutil.copyfile(repo / "LICENSE", stage / "LICENSE-converter.txt")
            stage.rename(folder)
    verify(folder)
    print("Five courses verified. Preparing the eight-track game.", flush=True)
    return folder


def install(folder, game_dir):
    destination = game_dir / "courses"
    if not destination.exists():
        with tempfile.TemporaryDirectory(dir=game_dir) as temp:
            staged = Path(temp) / "courses"
            shutil.copytree(folder, staged)
            verify(staged)
            staged.rename(destination)
    verify(destination)
