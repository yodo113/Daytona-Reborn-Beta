"""Add the optional courses to the local Windows installation, independently of Setup."""
import argparse
import contextlib
import ctypes
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import traceback
import zipfile

SCRIPTS = Path(__file__).resolve().parent
ROOT = SCRIPTS.parent
BUILD = ROOT / "build-daytona"
sys.path.insert(0, str(SCRIPTS))
import setup_courses as courses
import setup_progress


def check_disc(disc):
    if not disc.is_file() or disc.suffix.lower() not in {".zip", ".7z", ".cue", ".chd"}:
        raise ValueError("Select a local disc image")
    # Reject a mistaken arcade archive before downloading converter tools.
    sys.path.insert(0, str(ROOT / "tools/dc_course_probe"))
    try:
        import pack_courses
        kind = pack_courses.disc_kind(disc)
        if kind == ".cue":
            pack_courses.check_cue(disc)
        elif kind == ".zip":
            with zipfile.ZipFile(disc) as z:
                if sum(i.filename.lower().endswith(".cue") for i in z.infolist()) != 1:
                    raise ValueError("Missing or ambiguous CUE in ZIP")
        else:
            with disc.open("rb") as stream:
                if not stream.read(8).startswith(b"MComprHD" if kind == ".chd" else b"7z\xbc\xaf\x27\x1c"):
                    raise ValueError("Not a Dreamcast image")
    finally:
        sys.path.pop(0)


def remember(disc):
    roms = ROOT / "roms"
    roms.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=roms) as tmp:
        choice = Path(tmp) / "dreamcast-source.txt"
        choice.write_text(str(disc), encoding="utf-8")
        os.replace(choice, roms / choice.name)
    (roms / "arcade-only.txt").unlink(missing_ok=True)


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").digest()


def wait_for_game(game):
    # Wait only for the launcher that started this import.
    from ctypes import wintypes as wt
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.OpenProcess.argtypes = wt.DWORD, wt.BOOL, wt.DWORD
    kernel.OpenProcess.restype = wt.HANDLE
    kernel.WaitForSingleObject.argtypes = wt.HANDLE, wt.DWORD
    kernel.WaitForSingleObject.restype = wt.DWORD
    kernel.CloseHandle.argtypes = (wt.HANDLE,)
    handle = kernel.OpenProcess(0x00100000, False, os.getppid())
    if not handle:
        if ctypes.get_last_error() == 87:
            return  # parent already exited
        raise ctypes.WinError(ctypes.get_last_error())
    marker = game / ".dreamcast-ready"
    try:
        marker.touch()
        if kernel.WaitForSingleObject(handle, 0xffffffff) != 0:
            raise OSError("Cannot confirm launcher shutdown")
    finally:
        kernel.CloseHandle(handle)
        marker.unlink(missing_ok=True)


def activate(game, candidate, before):
    exe = game / "daytona.exe"
    if digest(exe) != before or not candidate.is_file():
        raise OSError("Installation changed during import")
    backup = game / "daytona-arcade-backup.exe"
    if not backup.exists():
        with tempfile.TemporaryDirectory(dir=game) as tmp:
            safe = Path(tmp) / backup.name
            shutil.copy2(exe, safe)
            if digest(safe) != before:
                raise OSError("Unable to verify original launcher backup")
            safe.rename(backup)
    if digest(backup) != before:
        raise OSError("Existing backup belongs to another version")
    os.replace(candidate, exe)


def add_to_arcade(game, disc, log):
    # A three-course build lacks the catalogue and the two display-list bounds.
    # Use the existing installer pipeline in a separate directory.
    before = digest(game / "daytona.exe")
    with tempfile.TemporaryDirectory(prefix="dc-", dir=BUILD) as tmp:
        cmd = [sys.executable, "-B", str(SCRIPTS / "recompile.py"), "--set", "daytona",
               "--build-dir", tmp, "--game-only", "--course-disc", str(disc)]
        result = subprocess.run(cmd, cwd=ROOT, stdin=subprocess.DEVNULL, stdout=log,
                                stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW)
        if result.returncode:
            return 13 if result.returncode == courses.DISC_ERROR else 16
        output = Path(tmp) / "Release"
        if not (output / "daytona.exe").is_file():
            output = Path(tmp)
        candidate = output / "daytona.exe"
        if not candidate.is_file() or not candidate.stat().st_size:
            return 16
        setup_progress.report("verify")
        courses.verify(output / "courses")
        courses.install(output / "courses", game)
        wait_for_game(game)
        try:
            activate(game, candidate, before)
        except OSError:
            ctypes.windll.user32.MessageBoxW(None, "Activation impossible. Voir dreamcast-import.log.",
                                            "Daytona Reborn", 0x10)
            raise
    return 0


def add_to_catalogue(game, disc, rom):
    cache = BUILD / "rom_cache/daytona"
    if not all((cache / (key + ".bin")).is_file() for key in courses.REGIONS):
        importer = game / "m2import.exe"
        if cache.exists() or not importer.is_file() or not rom.is_file():
            return 14
        cache.parent.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=cache.parent) as tmp:
            new = Path(tmp) / "daytona"
            subprocess.run([str(importer), str(rom), str(new)], cwd=ROOT, check=True,
                           creationflags=subprocess.CREATE_NO_WINDOW)
            new.rename(cache)
    setup_progress.report("convert")
    pack = courses.prepare(BUILD, disc, jobs=1,
                           progress=lambda done: setup_progress.report("convert", done, 5))
    setup_progress.report("verify")
    courses.install(pack, game)
    return 0


def run(args, log):
    game = args.game.resolve()
    dest = game / "courses"
    if args.verify or dest.exists():
        try:
            courses.verify(dest)
        except (OSError, ValueError):
            traceback.print_exc(file=log)
            return 14
        if args.verify:
            return 15
    setup_progress.report("prepare")
    disc = args.disc.resolve()
    try:
        check_disc(disc)
    except (ValueError, OSError, zipfile.BadZipFile):
        traceback.print_exc(file=log)
        return 13
    if args.catalogue:
        result = add_to_catalogue(game, disc, args.rom)
    else:
        result = add_to_arcade(game, disc, log)
    if result:
        return result
    courses.verify(dest)
    import support_manifest
    status = 0
    try:
        support_manifest.write(game, importing=True)
    except (OSError, KeyError, ValueError):
        traceback.print_exc(file=log)
        status = 18
    try:
        remember(disc)
    except OSError:
        traceback.print_exc(file=log)
        return 17
    return status


@contextlib.contextmanager
def import_progress():
    # The subprocess compiling the eight-track version inherits the same channel.
    os.environ["DAYTONA_PROGRESS"] = "1"
    os.environ["DAYTONA_IMPORT_PID"] = str(os.getpid())
    try:
        setup_progress.report("verify")
        yield
    finally:
        for suffix in ("", ".new"):
            with contextlib.suppress(OSError):
                Path(setup_progress.progress_path() + suffix).unlink()


def main():
    import msvcrt
    parser = argparse.ArgumentParser()
    parser.add_argument("--game", required=True, type=Path)
    parser.add_argument("--rom", required=True, type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--catalogue", action="store_true")
    mode.add_argument("--arcade-only", action="store_true")
    operation = parser.add_mutually_exclusive_group(required=True)
    operation.add_argument("--verify", action="store_true")
    operation.add_argument("--disc", type=Path)
    args = parser.parse_args()
    game = args.game.resolve()
    if game not in (BUILD, BUILD / "Release") or sys.version_info < (3, 12):
        return 11
    with (BUILD / ".courses.lock").open("a+b") as lock:
        lock.seek(0)
        try:
            msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError:
            return 12
        (game / ".dreamcast-ready").unlink(missing_ok=True)
        with import_progress(), (game / "dreamcast-import.log").open("w", encoding="utf8", buffering=1) as log:
            with contextlib.redirect_stdout(log), contextlib.redirect_stderr(log):
                try:
                    result = run(args, log)
                except (ValueError, zipfile.BadZipFile):
                    traceback.print_exc()
                    return 13
                except Exception:
                    traceback.print_exc()
                    return 16
    if not args.catalogue and not args.verify and result in (0, 17, 18):
        ctypes.windll.user32.MessageBoxW(None, "Les cinq circuits sont prêts. Relancez Daytona Reborn.",
                                        "Daytona Reborn", 0x40)
    return result


if __name__ == "__main__":
    sys.exit(main())
