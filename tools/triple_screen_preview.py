"""Capture a single race frame from three camera angles on Windows."""
import argparse
import math
import os
from pathlib import Path
import subprocess
import tempfile
import uuid

from PIL import Image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("rom", type=Path)
    parser.add_argument("output", type=Path, help="output PNG")
    parser.add_argument("--inputs", type=Path, help="optional recorded driving inputs")
    parser.add_argument("--frame", type=int, default=1650)
    parser.add_argument("--zoom", type=float, default=1.6)
    parser.add_argument("--gap", type=int, default=40, help="simulated bezel width in pixels")
    args = parser.parse_args()
    if args.frame < 1 or not 0.1 < args.zoom < 10 or not 0 <= args.gap <= 640:
        parser.error("invalid frame, zoom or bezel size")
    width, height = 1280, 720
    half_fov = (683 / 2) / (248 * args.zoom)
    angle = math.degrees(2 * math.atan(half_fov * (1 + args.gap / width)))
    game, rom = args.game.resolve(strict=True), args.rom.resolve(strict=True)
    profile_root = Path(os.environ["APPDATA"]) / "daytona-recomp"
    profile_root.mkdir(exist_ok=True)
    combined = Image.new("RGB", (3 * width + 2 * args.gap, height))
    with tempfile.TemporaryDirectory() as frames:
        for index, yaw in enumerate((-angle, 0, angle)):
            name = "camera-trial-" + uuid.uuid4().hex
            with tempfile.TemporaryDirectory(prefix="daytona-" + name, dir=profile_root) as profile:
                profile = Path(profile)
                (profile / "launcher.ini").write_text(
                    "aspect=16:9\nrenderer=hardware\nfullscreen=0\nmute=1\nhdr10=0\ninterpolate=0\n",
                    encoding="utf-8",
                )
                shown = Path(frames) / f"view-{index}.bmp"
                env = dict(os.environ, M2_CAPTURE_DISPLAYED=str(shown),
                           M2_INSTANCE_REFERENCE="poses", M2_VIEW_YAW=str(yaw),
                           M2_VIEW_ZOOM=str(args.zoom), M2_CAR_CONE_ALL="1", SDL_AUDIO_DRIVER="dummy")
                cmd = [str(game), "--rom", str(rom), "--profile", profile.name.removeprefix("daytona-"),
                       "--gpu", "direct3d12", "--window", f"{width}x{height}", "--start-solo", "1",
                       "--frames", str(args.frame), "--capture-raster", str(Path(frames) / "raster.bmp")]
                if args.inputs:
                    cmd.extend(["--inputs", str(args.inputs.resolve(strict=True))])
                subprocess.run(cmd, cwd=game.parent, env=env, timeout=240, check=True)
                with Image.open(shown) as view:
                    if view.size != (width, height):
                        raise ValueError(f"Unexpected captured size {view.size}")
                    combined.paste(view, (index * (width + args.gap), 0))
    combined.save(args.output, format="PNG")


if __name__ == "__main__":
    main()
