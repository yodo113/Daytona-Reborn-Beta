"""Prepare an opt-in, game-only Magpie Experimental runtime from a local ZIP.

No downloads, driver settings, or changes to the user's existing installation.
The upstream binary and model files are not part of Daytona.
"""
import argparse
import hashlib
from pathlib import Path
import tempfile
import zipfile

SHA256 = "ddf1468e89892bee51b102dc91701adb5b3e085544a773c84eeb6130d2960253"
MARKER = "daytona-0.7.2-hotfix.marker"


def prepare(archive, game):
    game = game.resolve(strict=True)
    if game.suffix.lower() != ".exe" or not game.is_file():
        raise ValueError("Select the Daytona executable.")
    dest = game.parent / "Magpie-Daytona"
    if dest.exists():
        raise FileExistsError(f"Already present, left untouched: {dest}")
    with archive.open("rb") as f:
        h = hashlib.sha256()
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
        if h.hexdigest() != SHA256:
            raise ValueError("Expected Magpie Experimental x64 0.7.2 hotfix. SHA-256 mismatch.")
        f.seek(0)
        with tempfile.TemporaryDirectory(dir=game.parent) as stage:
            with zipfile.ZipFile(f) as z:
                z.extractall(stage)
            runtime = Path(stage) / "Magpie-Experimental-x64"
            for rel in ("Magpie.exe", "nvngx_dlssnr.dll", "effects/DLSSNR/DLSSNR_AI_Filter.hlsl"):
                if not (runtime / rel).is_file():
                    raise ValueError(f"Missing {rel}")
            (runtime / "config/v4e").mkdir(exist_ok=True, parents=True)
            (runtime / MARKER).write_text(SHA256 + "\n", encoding="ascii")
            runtime.rename(dest)
    return dest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("game", type=Path)
    args = parser.parse_args()
    print(prepare(args.archive, args.game))
