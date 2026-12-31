"""Progress of a player's install, read by the installer window.

The installer sets DAYTONA_PROGRESS=1; one line "step;done;total" is then kept
in setup-progress.txt. total 0: running, length unknown. Steps, in order:
tools, vs (setup.ps1), fetch, prepare, convert, build (here), finish.
"""

import os
import threading
import time
import xml.etree.ElementTree as ET

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FILE = os.path.join(ROOT, "setup-progress.txt")
NS = "{http://schemas.microsoft.com/developer/msbuild/2003}"


def progress_path():
    # The game may be importing while another install is in progress.
    pid = os.environ.get("DAYTONA_IMPORT_PID", "")
    if pid.isascii() and pid.isdecimal() and len(pid) <= 10:
        return os.path.join(ROOT, "build-daytona", ".dreamcast-progress-" + pid)
    return FILE


def report(step, done=0, total=0):
    if os.environ.get("DAYTONA_PROGRESS") != "1":
        return
    try:
        path = progress_path()
        with open(path + ".new", "w", encoding="ascii") as f:
            f.write(f"{step};{done};{total}\n")
        os.replace(path + ".new", path)
    except OSError:
        pass  # being read right now: the next report replaces it


def _projects(build, targets):
    """The Visual Studio projects of these targets and all they depend on:
    {object folder: number of files to compile}."""
    found, todo = {}, [os.path.join(build, t + ".vcxproj") for t in targets]
    seen = set()
    while todo:
        path = os.path.normpath(todo.pop())
        if path.lower() in seen or not os.path.exists(path):
            continue
        seen.add(path.lower())
        root = ET.parse(path).getroot()
        count = sum(1 for e in root.iter(NS + "ClCompile") if e.get("Include"))
        name = os.path.splitext(os.path.basename(path))[0]
        if count:
            found[os.path.join(os.path.dirname(path), name + ".dir")] = count
        todo += [e.get("Include") for e in root.iter(NS + "ProjectReference") if e.get("Include")]
    return found


class Watch:
    """Reports the files compiled so far while a build of these targets runs."""

    def __init__(self, step, build, targets):
        self.step, self.stop = step, threading.Event()
        try:
            self.projects = _projects(build, targets)
        except (OSError, ET.ParseError):
            self.projects = {}
        self.total = sum(self.projects.values())
        # The game code was just written again: its objects left by an
        # interrupted build are stale and must not count as done.
        self.start = time.time() - 2
        self.generated = {os.path.splitext(f)[0] for _, _, files in os.walk(os.path.join(build, "gen"))
                          for f in files if f.endswith(".cpp")}
        self.thread = threading.Thread(target=self._loop, daemon=True)

    def count(self):
        done = 0
        for folder, most in self.projects.items():
            done += min(most, sum(self._built(path, f) for path, _, files in os.walk(folder) for f in files))
        return done

    def _built(self, path, name):
        if not name.endswith(".obj"):
            return False
        if os.path.splitext(name)[0] not in self.generated:
            return True
        try:
            return os.path.getmtime(os.path.join(path, name)) >= self.start
        except OSError:
            return False

    def _loop(self):
        while True:
            report(self.step, self.count(), self.total)
            if self.stop.wait(1):
                return

    def __enter__(self):
        self.thread.start()
        return self

    def __exit__(self, *_):
        self.stop.set()
        self.thread.join()
