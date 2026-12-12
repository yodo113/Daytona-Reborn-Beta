"""Check the exact Metal sources shipped with the renderer, without a ROM."""
import ast
import platform
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HEADER = ROOT / "src/app/gpu/shaders_gen.h"
# Shader inputs must match the SDL_GPU bindings for the base scene.
BINDINGS = {
    "vs_poly": (1, 0, 0), "ps_poly": (4, 0, 0),
    "vs_quad": (1, 0, 0), "ps_quad": (0, 1, 1),
    "ps_tiles_back": (2, 0, 0), "ps_tiles_front": (2, 0, 0),
}


NIGHT = {
    "vs_glow": (0, 0, 0), "ps_glow_gather": (1, 1, 1),
    "ps_glow_emit": (1, 1, 1), "ps_glow_flare": (1, 1, 1),
    "ps_glow_add": (0, 1, 1), "ps_tiles_back": (3, 0, 0), "ps_poly": (7, 0, 0),
}


def sources(header, bindings=BINDINGS):
    for name, counts in bindings.items():
        declaration = f"static const char k_{name}_msl[] ="
        if header.count(declaration) != 1:
            raise ValueError(f"Missing or duplicate Metal source for {name}")
        body = header.split(declaration, 1)[1].split('";', 1)[0] + '"'
        code = ast.literal_eval("(" + body + ")")
        stage = "vertex" if name.startswith(("vs_", "night_vs_")) else "fragment"
        if not re.search(rf"\b{stage}\s+\w+\s+main0\(", code):
            raise ValueError(f"{name} must export {stage} main0")
        for kind, count in zip(("buffer", "texture", "sampler"), counts):
            slots = sorted(int(i) for i in re.findall(rf"\[\[{kind}\((\d+)\)\]\]", code))
            if slots != list(range(count)):
                raise ValueError(f"{name} has unexpected {kind} slots {slots}")
        yield name, code


def check_targets(path):
    # Revisit the MacFamily1 opt-in before adding any sRGB render targets.
    token = r"\bSDL_GPU_(?:TEXTUREFORMAT_\w*SRGB\w*|SWAPCHAINCOMPOSITION_SDR_LINEAR)\b"
    if re.search(token, path.read_text(encoding="utf-8")):
        raise ValueError(f"Review MacFamily1 sRGB compatibility in {path.name}")


def main():
    for path in (ROOT / "src/app").rglob("*"):
        if path.suffix in {".cpp", ".h", ".hpp", ".inl", ".mm"}:
            check_targets(path)
    shaders = dict(sources(HEADER.read_text(encoding="utf-8")))
    shaders.update(sources(HEADER.with_name("night_msl.h").read_text(encoding="utf-8"),
                           {"night_" + key: value for key, value in NIGHT.items()}))
    print(f"Checked entry points and resource slots for {len(shaders)} Metal shaders.")
    if platform.system() != "Darwin":
        print("Metal compilation skipped outside macOS.")
        return
    if subprocess.run(["xcrun", "--sdk", "macosx", "metal", "--version"]).returncode:
        print("::warning::Metal compiler unavailable. Only source checks ran.")
        return
    with tempfile.TemporaryDirectory(prefix="Metal checks ") as folder:
        for name, code in shaders.items():
            source = Path(folder) / (name + ".metal")
            source.write_text(code, encoding="utf-8")
            subprocess.run(["xcrun", "--sdk", "macosx", "metal", "-c", source,
                            "-o", source.with_suffix(".air")], check=True)
            print(f"Compiled {name} for Metal.")


if __name__ == "__main__":
    main()
