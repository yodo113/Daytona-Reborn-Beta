"""Create a private Mac app from a player's own local Revision A archive."""
import hashlib
import os
from pathlib import Path
import platform
import plistlib
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build-mac"
APP = "Daytona Reborn.app"
CMAKE_URL = ("https://files.pythonhosted.org/packages/7f/09/516b0d709672bc430eb13278f0316acd34869269447744f5d136daeef689/"
             "cmake-3.31.6-py3-none-macosx_10_10_universal2.whl")
CMAKE_HASH = "da9d4fd9abd571fd016ddb27da0428b10277010b23bb21e3678f8b9e96e1686e"


def run(*args):
    subprocess.run(args, cwd=ROOT, check=True)


def toolchain(build):
    # Use a kit-local universal CMake. No package manager or system Python changes.
    tools = build / "tools"
    binary = tools / "cmake/data/bin/cmake"
    if not binary.is_file():
        print("Getting CMake 3.31.6 for this folder…")
        with tempfile.TemporaryDirectory(dir=build) as tmp:
            archive = Path(tmp) / "cmake.zip"
            run("/usr/bin/curl", "--fail", "--silent", "--show-error", "--retry", "2",
                "--output", archive, CMAKE_URL)
            if hashlib.sha256(archive.read_bytes()).hexdigest() != CMAKE_HASH:
                sys.exit("CMake download failed its integrity check. Please try again.")
            run("/usr/bin/ditto", "-x", "-k", archive, tools)
    os.environ["PATH"] = str(binary.parent) + os.pathsep + os.environ["PATH"]
    run(binary, "--version")
    run(sys.executable, "scripts/setup.py", "--no-build")
    run("cmake", "-S", ".", "-B", build, "-G", "Unix Makefiles", "-DCMAKE_BUILD_TYPE=Release",
        "-DM2_ROMSET=daytona", "-DM2_RAY_TRACING=OFF")


def select_rom():
    try:
        choice = subprocess.check_output(["/usr/bin/osascript", "-e",
            'POSIX path of (choose file with prompt "Select your own Daytona USA Revision A (1994) archive: daytona.zip or daytona.7z")'],
            text=True)
    except subprocess.CalledProcessError:
        sys.exit("Selection cancelled. Open START HERE.command when you are ready.")
    rom = Path(choice.rstrip("\n"))
    if not rom.is_file() or rom.name.lower() not in ("daytona.zip", "daytona.7z"):
        sys.exit("Choose daytona.zip or daytona.7z (1994 Revision A). Do not rename another set.")
    return rom


def build_game(rom):
    toolchain(BUILD)
    print("Checking your archive locally…")
    run("cmake", "--build", BUILD, "--target", "m2import", "--parallel", "4")
    # Always revalidate the selected set, including on a retry after a failed build.
    run(BUILD / "m2import", rom, BUILD / "rom_cache/daytona")
    print("Building the game. Keep this window open until the app appears.")
    run(sys.executable, "scripts/recompile.py", "--set", "daytona", "--build-dir", BUILD,
        "--game-only")
    return BUILD / "daytona"


def write_icon(destination):
    # Reuse the original PNG frames of the project's Windows icon.
    ico = (ROOT / "assets/windows/rua.ico").read_bytes()
    types = {16: b"icp4", 32: b"icp5", 64: b"icp6", 128: b"ic07", 256: b"ic08"}
    entries = []
    for index in range(struct.unpack_from("<H", ico, 4)[0]):
        side, size, pos = struct.unpack_from("<B7xII", ico, 6 + index * 16)
        kind = types.get(side or 256)
        if kind:
            png = ico[pos:pos + size]
            if not png.startswith(b"\x89PNG\r\n\x1a\n"):
                raise ValueError("Missing icon frame")
            entries.append(kind + struct.pack(">I", size + 8) + png)
    data = b"".join(entries)
    destination.write_bytes(b"icns" + struct.pack(">I", len(data) + 8) + data)


def stage(app, exe, rom):
    contents = app / "Contents"
    resources = contents / "Resources"
    resources.mkdir(parents=True)
    (contents / "MacOS").mkdir()
    shutil.copy2(exe, contents / "MacOS/daytona")
    plist = dict(CFBundleExecutable="daytona", CFBundlePackageType="APPL",
                 CFBundleIdentifier="com.retroupgradeatelier.daytona-reborn.macbeta",
                 CFBundleShortVersionString="0.16.5", CFBundleVersion="165.1",
                 CFBundleName="Daytona Reborn", CFBundleIconFile="rua.icns",
                 NSHighResolutionCapable=True, SDL_FILESYSTEM_BASE_DIR_TYPE="resource")
    (contents / "Info.plist").write_bytes(plistlib.dumps(plist))
    write_icon(resources / "rua.icns")
    (resources / "mac-beta.txt").write_text("Daytona Reborn 0.16.5 Mac test 1\n")
    shutil.copytree(ROOT / "lang", resources / "lang")
    for file in ("hud-preview.bmp", "sakura-branches.bin", "allee-lointaine.bin"):
        shutil.copy2(ROOT / "assets" / file, resources / file)
    run(sys.executable, "scripts/unpack_billboard.py", "assets/billboard/rua-96.rgba.zlib",
        resources / "rua-96.bin")
    if rom is not None:
        shutil.copyfile(rom, resources / rom.name.lower())


def verify(app):
    run("/usr/bin/plutil", "-lint", app / "Contents/Info.plist")
    run("/usr/bin/codesign", "--force", "--sign", "-", "--timestamp=none", app)
    run("/usr/bin/codesign", "--verify", "--strict", app)
    run(app / "Contents/MacOS/daytona", "--check-mac-bundle")


def main():
    if sys.platform != "darwin":
        sys.exit("Open this kit on a Mac.")
    folder = ROOT.parent
    destination = folder / APP
    if destination.exists() or destination.is_symlink():
        sys.exit("An app already exists. Open it, or move it to another folder before rebuilding.")
    print("Daytona Reborn 0.16.5 · Mac test 1 · macOS", platform.mac_ver()[0], platform.machine())
    rom = select_rom()
    BUILD.mkdir(exist_ok=True)
    exe = build_game(rom)
    with tempfile.TemporaryDirectory(dir=folder) as tmp:
        staged = Path(tmp) / APP
        stage(staged, exe, rom)
        verify(staged)
        staged.rename(destination)
    print("Ready! Open Daytona Reborn.app in Finder. Keep it private because it contains your game data.")
    run("/usr/bin/open", "-R", destination)


if __name__ == "__main__":
    try:
        main()
    except (OSError, subprocess.CalledProcessError) as error:
        sys.exit("Could not finish setup. Check the first error above.\n" + str(error))
