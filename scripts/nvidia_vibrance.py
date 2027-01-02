"""Request only RTX Dynamic Vibrance for the foreground Daytona launcher.

Private pipes to the locally installed NVIDIA app. Exit codes form the sole
interface to SDL. Never persist a preference or replay a previous request.
"""
import ctypes
import json
import math
import os
from pathlib import Path
import queue
import re
import subprocess
import sys
import threading
import time

ON, OFF, ABSENT, FOCUS, UNSUPPORTED, REFUSED, UNCERTAIN, UNTRUSTED = range(40, 48)
# Windows SDL returns the full process exit code. Keep it separate from
# normal exit statuses and pass only the wait time, never server messages.
WAIT_BASE = 10000


class Declined(Exception):
    pass


class Throttled(Exception):
    def __init__(self, seconds):
        self.seconds = seconds
        super().__init__(seconds)


def response_error(code, message):
    text = str(message).casefold()
    if code in (-32029, 429) or re.search(r"rate[ -]limit|too many (?:tool calls|requests)", text):
        hint = re.search(r"(?:try again in|retry after|retry-after:?)\s*(\d{1,8}(?:\.\d+)?)\s*(ms|s|min|m)\w*\b", text)
        seconds = 30
        if hint:
            unit = {"ms": .001, "s": 1, "min": 60, "m": 60}[hint[2]]
            seconds = max(1, math.ceil(float(hint[1]) * unit))
        if seconds > 86400:
            raise ValueError("Unexpected retry interval")
        raise Throttled(seconds)
    if code in (401, 403) or re.search(r"\b(?:denied|declined|forbidden|unauthorized|not authorized|permission required)\b", text):
        raise Declined()
    raise ValueError("Unconfirmed NVIDIA response")


def installed_server():
    # Resolve from the Windows known folder, never from PATH, cwd or the game.
    buf = ctypes.create_unicode_buffer(32768)
    if ctypes.windll.shell32.SHGetFolderPathW(None, 0x26, None, 0, buf):
        return None
    path = Path(buf.value) / "NVIDIA Corporation/NVIDIA app/McpServer/NvAppMcpServer.exe"
    return path if path.is_file() else None


def signed(path):
    buf = ctypes.create_unicode_buffer(32768)
    if not ctypes.windll.kernel32.GetSystemDirectoryW(buf, len(buf)):
        return False
    ps = Path(buf.value) / "WindowsPowerShell/v1.0/powershell.exe"
    cmd = ("$s=Get-AuthenticodeSignature -LiteralPath $env:DAYTONA_NV_CHECK;"
           "if($s.Status -eq 'Valid' -and "
           "$s.SignerCertificate.GetNameInfo('SimpleName',$false) -eq 'NVIDIA Corporation'){exit 0};exit 1")
    return subprocess.run(
        [str(ps), "-NonInteractive", "-NoProfile", "-Command", cmd],
        cwd=ps.parent, env=dict(os.environ, DAYTONA_NV_CHECK=str(path),
                                PSModulePath=str(ps.parent / "Modules")),
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        timeout=6, creationflags=subprocess.CREATE_NO_WINDOW).returncode == 0


def foreground(pid):
    user = ctypes.windll.user32
    user.GetForegroundWindow.restype = ctypes.c_void_p
    hwnd = user.GetForegroundWindow()
    current = ctypes.c_ulong(0)
    if hwnd:
        user.GetWindowThreadProcessId(ctypes.c_void_p(hwnd), ctypes.byref(current))
    return bool(hwnd) and current.value == pid


class Overlay:
    """A single bounded request, with no background server kept after exit."""
    def __init__(self, path):
        self.path = path

    def __enter__(self):
        self.inbox = queue.Queue()
        self.seq = 0
        self.deadline = time.monotonic() + 9
        self.proc = subprocess.Popen(
            [str(self.path)], cwd=self.path.parent, stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
            creationflags=subprocess.CREATE_NO_WINDOW)
        def read():
            try:
                for line in self.proc.stdout:
                    self.inbox.put(line)
            finally:
                self.inbox.put(None)
        threading.Thread(target=read, daemon=True).start()
        return self

    def __exit__(self, *_):
        try:
            self.proc.stdin.close()
            self.proc.wait(1)
        except (OSError, subprocess.TimeoutExpired):
            self.proc.terminate()
            self.proc.wait(2)

    def rpc(self, method, args, notify=False):
        msg = {"jsonrpc": "2.0", "method": method, "params": args}
        if not notify:
            self.seq += 1
            msg["id"] = self.seq
        self.proc.stdin.write((json.dumps(msg) + "\n").encode())
        self.proc.stdin.flush()
        if notify:
            return
        while time.monotonic() < self.deadline:
            line = self.inbox.get(timeout=max(0, self.deadline - time.monotonic()))
            if not line:
                break
            answer = json.loads(line)
            if answer.get("id") != self.seq:
                continue
            if "error" in answer:
                error = answer["error"]
                response_error(error.get("code"), error.get("message", ""))
            return answer["result"]
        raise TimeoutError()

    def ready(self):
        self.rpc("initialize", {"protocolVersion": "2025-11-25", "capabilities": {},
                                "clientInfo": {"name": "DaytonaReborn", "version": "0.18.6"}})
        self.rpc("notifications/initialized", {}, True)
        tools = {t["name"]: t for t in self.rpc("tools/list", {})["tools"]}
        config = tools.get("nvapp_overlay_configure_filters", {}).get("inputSchema", {})
        props = config.get("properties", {})
        return ("nvapp_overlay_get_current_game_info" in tools
                and "nvapp_overlay_get_status" in tools
                and "rtx_dvc" in props.get("filter", {}).get("enum", [])
                and props.get("enable", {}).get("type") == "boolean"
                and set(config.get("required", ())) <= {"enable", "filter"})

    def call(self, tool, **args):
        result = self.rpc("tools/call", {"name": "nvapp_overlay_" + tool, "arguments": args})
        if result.get("isError"):
            response_error(None, " ".join(p.get("text", "") for p in result.get("content", [])))
        if tool == "configure_filters":
            return  # Acknowledgement is never evidence of the new state.
        if "structuredContent" in result:
            return result["structuredContent"]
        return json.loads(result["content"][0]["text"])


def request(api, pid, action, focused=foreground, wait=time.sleep):
    # Read-only detection can finish while a window is loading, but
    # neither read nor write may use another game's overlay state.
    changing = action != "status"

    def target():
        if changing and not focused(pid):
            return False
        game = api.call("get_current_game_info")
        return (game.get("running") is True and str(game.get("processId")) == str(pid)
                and (not changing or focused(pid)))

    if action not in ("status", "on", "off") or not api.ready():
        return UNSUPPORTED
    if not target():
        if changing:
            return FOCUS
        # The overlay may still be recognizing a newly opened window.
        for delay in (0.75, 2.0):
            wait(delay)
            if target():
                break
        else:
            return FOCUS
    current = api.call("get_status").get("rtxDvc")
    if type(current) is not bool:
        return UNSUPPORTED
    if not target():
        return FOCUS
    if action == "status" or current == (action == "on"):
        return ON if current else OFF
    # The official API targets the active game only. Check PID + OS foreground
    # immediately before the one write. No deferred activation and no retries.
    desired = action == "on"
    api.call("configure_filters", filter="rtx_dvc", enable=desired)
    for delay in (0.08, 0.20, 0.42, 0.70):
        wait(delay)
        if not target():
            return UNCERTAIN
        if api.call("get_status").get("rtxDvc") is desired:
            return (ON if desired else OFF) if target() else UNCERTAIN
    return UNCERTAIN


def hdr_status(api, pid):
    """Read-only assistance probe. Require the same process on both sides."""
    if not api.ready():
        return UNSUPPORTED
    def matches():
        active = api.call("get_current_game_info")
        return active.get("running") is True and str(active.get("processId")) == str(pid)
    if not matches():
        return FOCUS
    result = api.call("get_status").get("rtxHdr")
    if not matches():
        return FOCUS
    if type(result) is not bool:
        return UNSUPPORTED
    return ON if result else OFF


def main(argv):
    if sys.platform != "win32" or len(argv) != 2 or argv[0] not in ("status", "hdr-status", "on", "off"):
        return UNSUPPORTED
    try:
        pid = int(argv[1])
        if pid <= 0 or (argv[0] != "hdr-status" and pid != os.getppid()):
            return FOCUS
        if argv[0] in ("on", "off") and not foreground(pid):
            return FOCUS
        path = installed_server()
        if path is None:
            return ABSENT
        if not signed(path):
            return UNTRUSTED
        if argv[0] in ("on", "off") and not foreground(pid):
            return FOCUS
        with Overlay(path) as api:
            if argv[0] == "hdr-status":
                return hdr_status(api, pid)
            return request(api, pid, argv[0])
    except Throttled as limit:
        return WAIT_BASE + limit.seconds
    except Declined:
        return REFUSED
    except (OSError, ValueError, IndexError, KeyError, AttributeError, TypeError,
            queue.Empty, subprocess.SubprocessError):
        return UNCERTAIN


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
