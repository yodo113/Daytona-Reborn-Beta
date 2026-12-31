#!/usr/bin/env python3
"""Recompile the game's i960 code, its TGP program and the sound board's 68000
program to native C++ and build them. Same steps on Linux, macOS and Windows.

  recompile.py [--set daytona93|daytona] [--build-dir build] [--config Release] [--fast_inaccuracy]

Needs the user's ROM set at roms/<set>.zip or roms/<set>.7z (git-ignored):
daytona93 (Daytona USA Deluxe '93, the default) or daytona (Revision A,
1994; give it its own build directory, e.g. --build-dir build-daytona).
Everything
derived from it (images, generated C++) goes under the build directory,
which is git-ignored: never commit it.

--fast_inaccuracy turns on every recompiler speed option
for slow targets, above all the PS Vita:
  i960 (tools/m2recomp/main.cpp)
  1. the lockstep bookkeeping (interrupt and event checks, instruction count)
     once per basic block instead of before every instruction: no longer
     exact against MAME (interrupts are taken a few instructions later);
  2. direct chaining: the generated gen::run moves from chunk to chunk itself
     instead of returning to GameLoop on each transfer between chunks.
  TGP (tools/m2tgprecomp/main.cpp)
  3. for calls without an instruction budget (the game's): the instruction
     count once per basic block and no budget test at each branch. Results
     and counts stay those of the default output (the TGP has no interrupts).
The lockstep and trace comparisons need the default output. Off by default;
run again without it to go back.
"""

import argparse
import os
from pathlib import Path
import subprocess
import sys

import setup_progress

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


# Exit status for "the ROM set was rejected", so setup.py can tell it from a
# failure to recompile or build (which exit 1, with the tool's own errors).
ROM_REJECTED_EXIT = 3


def run(cmd, **kw):
    print("+ " + " ".join(cmd), flush=True)
    subprocess.run(cmd, check=True, cwd=ROOT, **kw)


def free_memory():
    """Free memory in bytes (Windows)."""
    import ctypes

    class Memory(ctypes.Structure):
        _fields_ = [("size", ctypes.c_ulong), ("load", ctypes.c_ulong)] + [
            (n, ctypes.c_ulonglong) for n in ("total", "free", "page", "free_page", "virtual", "free_virtual", "extended")]

    memory = Memory(size=ctypes.sizeof(Memory))
    ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(memory))
    return memory.free


def use_all_cores():
    """MSBuild compiles the files of one project one after the other, and the
    game is one project: let it use every core, with 1 GB of free memory per
    compiler so that a small PC does not swap."""
    if os.name != "nt":
        return
    jobs = max(1, min(os.cpu_count() or 1, free_memory() >> 30))
    print(f"Compiling {jobs} files at a time", flush=True)
    os.environ.update(UseMultiToolTask="true", EnforceProcessCountAcrossBuilds="true", MultiProcMaxCount=str(jobs))


def tool(build, config, name):
    """Path of a built tool: single-config generators put it in the build
    directory, Visual Studio in build/<config>/."""
    exe = name + (".exe" if os.name == "nt" else "")
    for p in (os.path.join(build, exe), os.path.join(build, config, exe)):
        if os.path.exists(p):
            return p
    sys.exit(f"recompile: {name} was not built in {build}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--set", default="daytona93", choices=["daytona93", "daytona"])
    ap.add_argument("--build-dir", default="build")
    ap.add_argument("--config", default="Release")
    ap.add_argument("--course-disc", type=Path, help="Use a selected local disc without changing the installed ROM choice")
    ap.add_argument("--fast_inaccuracy", action="store_true",
                    help="recompiler speed options (i960 block bookkeeping and direct chunk chaining, TGP block counting): faster (PS Vita), "
                         "not interrupt-exact against MAME")
    ap.add_argument("--game-only", action="store_true",
                    help="build only the game, not m2run, m2native, m2gpushot and the tests")
    args = ap.parse_args()
    build = os.path.join(ROOT, args.build_dir)
    cache = os.path.join(build, "rom_cache", args.set)
    roms = [os.path.join(ROOT, "roms", args.set + "." + ext) for ext in ("zip", "7z")]
    roms = [r for r in roms if os.path.exists(r)]

    if args.game_only:
        use_all_cores()
    build_cmd = ["cmake", "--build", build, "--config", args.config]
    if args.course_disc and os.name == "nt":
        # Use the same VS instance and toolset as the first install.
        from setup import configure_and_build
        configure_and_build(build, args.set, compile_all=False)
    # the build directory is for one ROM set (CMake's M2_ROMSET)
    run(["cmake", "-S", ".", "-B", build, "-DM2_ROMSET=" + args.set, "-DM2_EXTRA_COURSES="] +
        (["-DPython3_EXECUTABLE=" + Path(sys.executable).as_posix()] if os.name == "nt" else []))
    if not all(os.path.exists(os.path.join(cache, f)) for f in ("tgp_program.bin", "sound_program.bin", "pcm1.bin")):
        if not roms:
            sys.exit(f"recompile: put your ROM set at roms/{args.set}.zip (or .7z) first")
        if args.game_only:
            tools = ["m2import", "m2recomp", "m2tgprecomp", "m2sndrecomp"]
            with setup_progress.Watch("prepare", build, tools):
                run(build_cmd + ["--parallel", "--target"] + tools)
        else:
            run(build_cmd + ["--target", "m2import"])
        setup_progress.report("convert")
        if subprocess.run([tool(build, args.config, "m2import"), roms[0], cache], cwd=ROOT).returncode:
            sys.exit(ROM_REJECTED_EXIT)  # m2import printed which file is missing or wrong
    run(build_cmd + ["--target", "m2recomp", "m2tgprecomp", "m2sndrecomp"])

    courses = None
    program = os.path.join(cache, "program.bin")
    choice = Path(ROOT) / "roms/dreamcast-source.txt"
    if args.set == "daytona" and (args.course_disc or choice.is_file()):
        import setup_courses
        try:
            disc = args.course_disc or Path(choice.read_text(encoding="utf-8-sig").strip())
            # Reading the disc, one step per course, then the game code.
            setup_progress.report("convert", 0, 7)
            courses = setup_courses.prepare(Path(build), disc, jobs=max(1, free_memory() >> 30) if os.name == "nt" else 1,
                                            progress=lambda done: setup_progress.report("convert", 1 + done, 7))
            # The Pixie program has the two verified display-list bounds used
            # by all five layouts. Sound and TGP still use the arcade cache.
            program = str(courses / "cs5/program.bin")
        except Exception as exc:
            print(f"Dreamcast import: {exc}", file=sys.stderr)
            sys.exit(setup_courses.DISC_ERROR)

    gen = os.path.join(build, "gen", args.set)
    if os.path.isdir(gen):
        for f in os.listdir(gen):
            os.remove(os.path.join(gen, f))
    os.makedirs(gen, exist_ok=True)
    recomp = [tool(build, args.config, "m2recomp"), program, gen,
              "--seeds", os.path.join("seeds", args.set + ".txt")]
    hooks = os.path.join("seeds", args.set + "_hooks.txt")
    if os.path.exists(os.path.join(ROOT, hooks)):
        recomp += ["--hooks", hooks]
    if args.fast_inaccuracy:
        recomp += ["--fast_inaccuracy"]
    run(recomp)
    tgp = os.path.join(build, "gen", args.set + "_tgp")
    os.makedirs(tgp, exist_ok=True)
    run([tool(build, args.config, "m2tgprecomp"), os.path.join(cache, "tgp_program.bin"),
         os.path.join(tgp, "tgp_gen.cpp")] + (["--fast_inaccuracy"] if args.fast_inaccuracy else []))

    snd = os.path.join(build, "gen", args.set + "_snd")
    os.makedirs(snd, exist_ok=True)
    run([tool(build, args.config, "m2sndrecomp"), os.path.join(cache, "sound_program.bin"),
         os.path.join(snd, "snd_gen.cpp")])

    run(["cmake", "-S", ".", "-B", build, "-DM2_EXTRA_COURSES=" + (courses.as_posix() if courses else "")])
    if args.game_only:
        targets = ["daytona"] + (["test_extra_courses"] if courses else [])
        with setup_progress.Watch("build", build, targets):
            run(build_cmd + ["--parallel", "--target"] + targets)
    else:
        run(build_cmd + ["--parallel"])  # the game (daytona, m2run) and the check tools
    if courses:
        if os.environ.get("DAYTONA_IMPORT_PID"):
            setup_progress.report("verify")
        # Run directly: ctest is not on every player's PATH, even when cmake is.
        run([tool(build, args.config, "test_extra_courses")])
        try:
            setup_courses.install(courses, Path(tool(build, args.config, "daytona")).parent)
        except (OSError, ValueError) as exc:
            print(f"Dreamcast installation: {exc}", file=sys.stderr)
            sys.exit(setup_courses.DISC_ERROR)


if __name__ == "__main__":
    main()
