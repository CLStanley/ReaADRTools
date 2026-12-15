#!/usr/bin/env python3
"""Run a GUI smoke command with an explicit display in private namespaces."""

import argparse
import os
from pathlib import Path
import re
import signal
import stat
import subprocess
import sys
import time


SERVER_NAMES = {"x", "xorg", "xwayland", "xvfb", "xephyr", "xnest",
                "xvnc", "xtigervnc", "xtightvnc", "xmir", "xwin"}

# Preserve only the fixture directory when it lives under /tmp. The mount
# source "." is the inherited working directory on the original mount.
PRIVATE_TMP = """
set -eu
mount -t tmpfs -o mode=1777,nosuid,nodev tmpfs /tmp
case "$PWD" in
  /tmp/*)
    mkdir -p "$PWD"
    mount --no-canonicalize --bind . "$PWD"
    cd "$PWD"
    ;;
esac
mkdir -m 1777 /tmp/.X11-unix
mkdir -m 700 /tmp/reaadr-runtime
exec "$@"
"""


def require_available(display, tmp=Path("/tmp"), proc=Path("/proc")):
    """Reject existing artifacts and live endpoints without touching them."""
    socket_dir = tmp / ".X11-unix"
    try:
        if not stat.S_ISDIR(socket_dir.lstat().st_mode):
            raise RuntimeError(f"cannot establish display availability: {socket_dir} is not a directory")
    except FileNotFoundError:
        pass
    socket_name = f"{socket_dir}/X{display[1:]}"
    for path in (Path(socket_name), tmp / f".X{display[1:]}-lock",
                 tmp / f".tX{display[1:]}-lock"):
        try:
            path.lstat()
        except FileNotFoundError:
            continue
        raise RuntimeError(f"display {display} is occupied: {path} exists")

    for line in (proc / "net/unix").read_text().splitlines():
        fields = line.split(maxsplit=7)
        if len(fields) == 8 and fields[7] in (socket_name, "@" + socket_name):
            raise RuntimeError(f"display {display} is occupied: Unix endpoint {fields[7]}")

    for process in proc.iterdir():
        if not process.name.isdecimal():
            continue
        try:
            name = (process / "comm").read_text().strip().lower().lstrip(".")
            name = re.split(r"[.-]", name, maxsplit=1)[0]
            if name not in SERVER_NAMES:
                continue
            args = (process / "cmdline").read_bytes().split(b"\0")
        except (FileNotFoundError, ProcessLookupError):
            continue
        if display.encode() in args:
            raise RuntimeError(f"display {display} is occupied: {name} (PID {process.name})")


class Interrupted(Exception):
    def __init__(self, signum):
        self.signum = signum


def handle_signal(signum, _frame):
    raise Interrupted(signum)


def stop_child(child):
    if child is None or child.poll() is not None:
        return
    child.terminate()
    try:
        child.wait(timeout=3)
    except subprocess.TimeoutExpired:
        child.kill()
        child.wait()


def run_session(display, command):
    """Supervise only children started by this invocation."""
    handlers = {
        signum: signal.signal(signum, handle_signal)
        for signum in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP)
    }
    child_env = os.environ.copy()
    for name in ("XAUTHORITY", "WAYLAND_DISPLAY", "WAYLAND_SOCKET", "DBUS_SESSION_BUS_ADDRESS"):
        child_env.pop(name, None)
    child_env.update(DISPLAY=display, TMPDIR="/tmp", XDG_RUNTIME_DIR="/tmp/reaadr-runtime",
                     XDG_SESSION_TYPE="x11", REAADR_GUI_SMOKE="1")
    for name in ("CONFIG", "DATA", "CACHE", "STATE"):
        child_env[f"XDG_{name}_HOME"] = f"/tmp/reaadr-runtime/{name.lower()}"
    server = client = None
    try:
        server = subprocess.Popen(
            ["Xvfb", display, "-screen", "0", "1600x1050x24", "-nolisten", "tcp", "-noreset"],
            env=child_env,
        )
        for _ in range(40):
            if server.poll() is not None:
                raise RuntimeError(f"Xvfb {display} exited during startup (status {server.returncode})")
            try:
                ready = subprocess.run(
                    ["xset", "q"], env=child_env, timeout=0.25,
                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                )
            except subprocess.TimeoutExpired:
                continue
            if ready.returncode == 0:
                break
            time.sleep(0.25)
        else:
            raise RuntimeError(f"Xvfb {display} did not become ready")

        client = subprocess.Popen(command, env=child_env)
        while True:
            if server.poll() is not None:
                raise RuntimeError(f"Xvfb {display} exited during the test (status {server.returncode})")
            try:
                status = client.wait(timeout=0.25)
                return status if status >= 0 else 128 - status
            except subprocess.TimeoutExpired:
                continue
    except Interrupted as exc:
        return 128 + exc.signum
    finally:
        for signum in handlers:
            signal.signal(signum, signal.SIG_IGN)
        try:
            try:
                stop_child(client)
            finally:
                stop_child(server)
        finally:
            for signum, handler in handlers.items():
                signal.signal(signum, handler)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("display", help="explicit display from :87 through :99")
    parser.add_argument("command", nargs=argparse.REMAINDER, help="smoke command and arguments")
    args = parser.parse_args()
    if not re.fullmatch(r":(?:8[7-9]|9[0-9])", args.display) or not args.command:
        parser.error("provide a display from :87 through :99 followed by a smoke command")

    require_available(args.display)
    cwd = Path.cwd()
    if cwd == Path("/tmp") or (cwd.is_relative_to("/tmp") and cwd.parts[2].startswith(".")):
        raise RuntimeError("run from the repository or a dedicated, non-hidden fixture directory under /tmp")
    helper = str(Path(__file__).resolve())
    os.environ["PWD"] = str(cwd)
    supervisor = (
        "import runpy, sys; "
        "sys.exit(runpy.run_path(sys.argv[1])['run_session'](sys.argv[2], sys.argv[3:]))"
    )
    # Private /tmp and network namespaces separate both forms of X11 socket
    # and the lock files, including during simultaneous launches on one number.
    # The PID namespace reaps any test descendants left behind by the client.
    os.execvp("unshare", [
        "unshare", "--user", "--map-root-user", "--mount", "--propagation", "private",
        "--net", "--pid", "--fork", "--kill-child", "--forward-signals",
        "sh", "-ec", PRIVATE_TMP, "reaadr-gui", sys.executable, "-c", supervisor,
        helper, args.display, *args.command,
    ])


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, RuntimeError, UnicodeError) as exc:
        sys.exit(f"Linux GUI smoke runner: {exc}")
