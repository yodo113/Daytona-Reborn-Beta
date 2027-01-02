"""Compare the two day and four night D3D12 garage shaders with their sources.
Use the x64 dxc.exe from the Windows 10.0.26100.0 SDK to match this build.
"""
from pathlib import Path
import argparse
import re
import subprocess
import tempfile

gpu = Path(__file__).resolve().parents[1] / "src/app/gpu"
ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument("--dxc", default="dxc")
args = ap.parse_args()
errors = []
with tempfile.TemporaryDirectory() as temp:
    for night in (False, True):
        header = (gpu / ("night_detail_gen.h" if night else "magic_shaders.h")).read_text("utf-8-sig")
        source = (gpu / ("night_detail.hlsl" if night else "magic_base.hlsl")).read_text("utf-8-sig")
        names = ("mf_glass_lamps", "mf_glass_night", "mf_lamps", "mf_night") if night else ("magic_day", "magic_plain")
        for name in names:
            shader = source
            if "glass" in name or name == "magic_day":
                poly = "float4 ps_poly(PolyOut i) : SV_Target"
                if shader.count(poly) != 1:
                    raise ValueError("Expected exactly one polygon entry")
                shader = shader.replace(poly, "float4 glassOriginal(PolyOut i)") + '\n#include "glazing.hlsl"\n'
                if night:
                    shader = "#define GLASS_NIGHT 1\n" + shader
            if name.endswith("_lamps"):
                shader = "#define M2_SOFT_LAMPS 1\n" + shader
            src = Path(temp) / (name + ".hlsl")
            src.write_text(shader, "utf8")
            out = src.with_suffix(".dxil")
            subprocess.run([args.dxc, "-Qstrip_debug", "-T", "ps_6_0", "-E", "ps_poly",
                            "-I", gpu, "-Fo", out, src], check=True)
            block = header.split(" " + name + "[] = {", 1)[1].split("};", 1)[0]
            ref = bytes.fromhex("".join(re.findall(r"0x([0-9a-fA-F]{2})", block)))
            result = out.read_bytes()
            print(name, len(result), len(ref), "OK" if result == ref else "DIFFERENT", flush=True)
            if result != ref:
                errors.append(name)
if errors:
    raise SystemExit("Shaders differ: " + ", ".join(errors))
