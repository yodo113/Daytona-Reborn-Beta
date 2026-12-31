"""Import one complete vehicle family for this installation, from the player's own disc."""
from pathlib import Path
import argparse
import contextlib
import os
import shutil
import sys
import tempfile
import traceback
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import garage_models as models

GROUPS = {"saturn": range(1, 11), "dreamcast": range(11, 16), "championship": range(16, 25)}


def publish(stage, game, group):
    ids = GROUPS[group]
    target = game / "garage"
    names = [str(i) + ".car" for i in ids]
    for i, name in zip(ids, names):
        data = (stage / name).read_bytes()
        if (len(data) < 24 or data[:4] != b"RUC1" or int.from_bytes(data[8:12], "little") != i or
                zlib.crc32(data[8:]) != int.from_bytes(data[4:8], "little")):
            raise ValueError("Damaged car file")
    target.mkdir(exist_ok=True)
    if target.resolve().parent != game.resolve():
        raise ValueError("Garage is outside the installation")
    with tempfile.TemporaryDirectory(dir=game) as tmp:
        backup = Path(tmp)
        changed = []
        try:
            for name in names:
                dest = target / name
                if dest.is_symlink():
                    raise ValueError("Unexpected car link")
                if dest.exists():
                    shutil.copyfile(dest, backup / name)
                os.replace(stage / name, dest)
                changed.append(name)
        except BaseException:
            for name in reversed(changed):
                if (backup / name).exists():
                    os.replace(backup / name, target / name)
                else:
                    (target / name).unlink(missing_ok=True)
            raise


def convert(game, group, disc):
    if not disc.is_file():
        raise ValueError("Select one local disc")
    with tempfile.TemporaryDirectory(dir=game) as tmp:
        stage = Path(tmp)
        if group == "dreamcast":
            import add_courses
            import setup_courses
            add_courses.check_disc(disc)
            build = ROOT / "build-daytona"
            setup_courses.dependencies(build)
            models.dreamcast(disc, stage, build / ("converter-python-" + setup_courses.NUMPY))
        elif group == "saturn":
            models.saturn(disc, stage)
        elif group == "championship":
            models.championship(disc, stage)
        publish(stage, game, group)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--family", required=True, choices=GROUPS)
    ap.add_argument("--disc", required=True, type=Path)
    ap.add_argument("--game", required=True, type=Path)
    args = ap.parse_args()
    game = args.game.resolve()
    if not (game / "daytona.exe").is_file():
        return 11
    import msvcrt
    with (game / ".garage.lock").open("a+b") as lock:
        try:
            msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError:
            return 12
        with (game / "garage-import.log").open("w", encoding="utf8") as log:
            with contextlib.redirect_stdout(log), contextlib.redirect_stderr(log):
                try:
                    convert(game, args.family, args.disc.resolve())
                    print(args.family, "OK", len(GROUPS[args.family]))
                    return 0
                except Exception:
                    traceback.print_exc()
                    return 13


if __name__ == "__main__":
    sys.exit(main())
