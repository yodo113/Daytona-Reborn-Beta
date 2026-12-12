"""Link and check a Mac app with inert test entry points. No ROM or gameplay."""
import ctypes
import os
import platform
import subprocess
import tempfile
from pathlib import Path

from check_metal import check_targets
from prepare import APP, ROOT, run, stage, toolchain, verify

# These symbols only satisfy the linker. Abort on any actual execution.
PROBES = {
    "daytona/gen_table.cpp": """
#include "runtime/gen_support.h"
#include <cstdlib>
namespace gen {
bool has_code(uint32_t) { return false; }
void run(Env &) { std::abort(); }
uint64_t native_instructions() { return 0; }
}
""",
    "daytona_tgp/tgp_gen.cpp": """
#include "runtime/tgp.h"
#include <cstdlib>
namespace rt::tgpgen {
const uint32_t program_crc32 = 0, program_words = 0;
void run(Tgp &, uint64_t) { std::abort(); }
}
""",
    "daytona_snd/snd_gen.cpp": """
#include "runtime/snd_gen_support.h"
#include <cstdlib>
namespace sndgen {
bool has_code(uint32_t) { return false; }
void run(Env &) { std::abort(); }
uint64_t native_instructions() { return 0; }
}
""",
}


def main():
    with tempfile.TemporaryDirectory(prefix="Mac test ") as temp:
        build = Path(temp).resolve()
        for file, source in PROBES.items():
            path = build / "gen" / file
            path.parent.mkdir(parents=True)
            path.write_text(source)
        toolchain(build)
        check_targets(ROOT / "extern/imgui/backends/imgui_impl_sdlgpu3.cpp")
        run("cmake", "--build", build, "--target", "m2import", "m2recomp", "m2tgprecomp",
            "m2sndrecomp", "daytona", "--parallel", "4")
        invalid = build / "invalid.zip"
        invalid.write_bytes(b"invalid")
        if subprocess.run([build / "m2import", invalid, build / "invalid-cache"]).returncode != 1:
            raise RuntimeError("Expected a clean rejection of an invalid archive")
        app = build / APP
        stage(app, build / "daytona", None)
        verify(app)
        binary = app / "Contents/MacOS/daytona"
        run("lipo", binary, "-verify_arch", platform.machine())
        print(f"Verified native executable for {platform.machine()}.")
        moved = build / "Moved app"
        moved.mkdir()
        moved_app = app.rename(moved / APP)
        run("/usr/bin/codesign", "--verify", "--strict", moved_app)
        moved_binary = moved_app / "Contents/MacOS/daytona"
        run(moved_binary, "--check-mac-bundle")
        # SDL can report an MSL backend even on a VM with no Metal device.
        metal = ctypes.CDLL("/System/Library/Frameworks/Metal.framework/Metal")
        metal.MTLCreateSystemDefaultDevice.restype = ctypes.c_void_p
        if not metal.MTLCreateSystemDefaultDevice():
            print("::warning::No Metal device. Skipped runtime pipeline creation.")
        else:
            for night in ("0", "1"):
                subprocess.run([moved_binary, "--check-mac-metal"], check=True, timeout=180,
                               env=dict(os.environ, M2_NIGHTONA=night))
                print(f"Metal pipelines created with M2_NIGHTONA={night}")
        print("Mac test: linked, packaged, signed and resolved resources after a move. No game data.")


if __name__ == "__main__":
    main()
