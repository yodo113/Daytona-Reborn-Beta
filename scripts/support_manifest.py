"""Local build baseline for the Windows support utility. No disc or user paths."""
import hashlib
import os
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/windows-assistance/installed.sha256"
BINARIES = ("daytona.exe", "Daytona-CheckUpdate.exe", "Daytona-DualScreen.exe")
SCRIPTS = ("scripts/nvidia_vibrance.py", "scripts/setup_courses.py", "scripts/add_courses.py")


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest().upper()


def write(game, importing=False):
    if importing and not MANIFEST.is_file():
        return
    if importing:
        # Retain the installer's reference for all files not changed by import.
        old = dict(line.split("|") for line in MANIFEST.read_text("ascii").splitlines())
        entries = {key: old[key] for key in BINARIES[1:] + SCRIPTS}
    else:
        entries = {key: sha(game / key) for key in BINARIES[1:]}
        entries.update({key: sha(ROOT / key) for key in SCRIPTS})
    entries["daytona.exe"] = sha(game / "daytona.exe")
    if (game / "courses").is_dir():
        import setup_courses
        setup_courses.verify(game / "courses")
        entries["courses/reborn_courses.inc"] = sha(game / "courses/reborn_courses.inc")
        for i in range(3, 8):
            for part in setup_courses.REGIONS:
                key = f"courses/cs{i}/{part}.bin"
                entries[key] = sha(game / key)
    with tempfile.TemporaryDirectory(dir=MANIFEST.parent) as tmp:
        output = Path(tmp) / MANIFEST.name
        output.write_text("".join(f"{key}|{value}\n" for key, value in entries.items()), "ascii")
        os.replace(output, MANIFEST)


if __name__ == "__main__":
    sys.path.insert(0, str(ROOT / "scripts"))
    write(Path(sys.argv[1]).resolve())
