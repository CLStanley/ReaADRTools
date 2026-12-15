"""Regression tests for the Linux GUI smoke runner."""

import os
from pathlib import Path
import signal
import stat
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

import run_linux_gui as gui


class DisplayAvailabilityTests(unittest.TestCase):
    def setUp(self):
        sandbox = tempfile.TemporaryDirectory()
        self.addCleanup(sandbox.cleanup)
        self.tmp = Path(sandbox.name)
        self.sock = self.tmp / ".X11-unix" / "X87"
        self.sock.parent.mkdir()
        self.proc = self.tmp / "proc"
        (self.proc / "net").mkdir(parents=True)
        (self.proc / "net/unix").write_text("Num RefCount Protocol Flags Type St Inode Path\n")

    def check(self):
        gui.require_available(":87", self.tmp, self.proc)

    def test_available(self):
        self.check()

    def test_socket_file(self):
        self.sock.touch()
        real_lstat = Path.lstat

        def socket_lstat(path):
            if path == self.sock:
                return os.stat_result((stat.S_IFSOCK,) + (0,) * 9)
            return real_lstat(path)

        with patch.object(Path, "lstat", socket_lstat):
            with self.assertRaisesRegex(RuntimeError, "occupied"):
                self.check()
        self.assertTrue(self.sock.exists())

    def test_dangling_symlink(self):
        self.sock.symlink_to(self.tmp / "missing")
        with self.assertRaisesRegex(RuntimeError, "occupied"):
            self.check()
        self.assertTrue(self.sock.is_symlink())

    def test_existing_lock(self):
        lock = self.tmp / ".X87-lock"
        lock.write_text("999999")
        with self.assertRaisesRegex(RuntimeError, "occupied"):
            self.check()
        self.assertEqual(lock.read_text(), "999999")

    def test_existing_temporary_lock(self):
        lock = self.tmp / ".tX87-lock"
        lock.touch()
        with self.assertRaisesRegex(RuntimeError, "occupied"):
            self.check()
        self.assertTrue(lock.exists())

    def test_listener_without_filesystem_entry(self):
        (self.proc / "net/unix").write_text(f"0: 2 0 00010000 0001 01 33 @{self.sock}\n")
        with self.assertRaisesRegex(RuntimeError, "Unix endpoint"):
            self.check()

    def test_display_server_without_artifacts(self):
        process = self.proc / "123"
        process.mkdir()
        (process / "comm").write_text("Xwayland\n")
        (process / "cmdline").write_bytes(b"Xwayland\0:87\0")
        with self.assertRaisesRegex(RuntimeError, "xwayland"):
            self.check()

    def test_unavailable_proc_information(self):
        (self.proc / "net/unix").unlink()
        with self.assertRaises(OSError):
            self.check()


class CleanupTests(unittest.TestCase):
    def setUp(self):
        sandbox = tempfile.TemporaryDirectory()
        self.addCleanup(sandbox.cleanup)
        self.root = Path(sandbox.name)
        env = patch.dict(os.environ, {"PATH": f"{self.root}:{os.environ['PATH']}",
                                      "SMOKE_LEDGER": str(self.root / "ledger")})
        env.start()
        self.addCleanup(env.stop)
        self.write_executable("Xvfb", """
trap 'echo server-stopped >> "$SMOKE_LEDGER"; exit 0' TERM
echo server-started >> "$SMOKE_LEDGER"
while :; do sleep 0.05; done
""")
        self.write_executable("xset", 'test -s "$SMOKE_LEDGER"')
        self.client = self.write_executable("client", """
test "$DISPLAY" = :87
echo client-started >> "$SMOKE_LEDGER"
exit "${1:-0}"
""")

    def write_executable(self, name, source):
        path = self.root / name
        path.write_text("#!/bin/sh\nset -eu\n" + source)
        path.chmod(0o700)
        return str(path)

    def ledger(self):
        return (self.root / "ledger").read_text().splitlines()

    def test_successful_client(self):
        self.assertEqual(gui.run_session(":87", [self.client]), 0)
        self.assertEqual(self.ledger(), ["server-started", "client-started", "server-stopped"])

    def test_failed_client(self):
        self.assertEqual(gui.run_session(":87", [self.client, "42"]), 42)
        self.assertEqual(self.ledger(), ["server-started", "client-started", "server-stopped"])

    def test_xvfb_startup_failure(self):
        self.write_executable("Xvfb", 'echo failed >> "$SMOKE_LEDGER"; exit 12')
        self.write_executable("xset", "exit 1")
        with self.assertRaisesRegex(RuntimeError, "startup .*12"):
            gui.run_session(":87", [self.client])
        self.assertEqual(self.ledger(), ["failed"])

    def test_interruption(self):
        client = self.write_executable("client", """
trap 'echo client-stopped >> "$SMOKE_LEDGER"; exit 0' TERM
echo client-started >> "$SMOKE_LEDGER"
while :; do sleep 0.05; done
""")
        supervisor = subprocess.Popen([
            sys.executable, "-B", "-c", "import sys, run_linux_gui as g; sys.exit(g.run_session(':87', sys.argv[1:]))",
            client,
        ], cwd=Path(gui.__file__).parent)
        try:
            deadline = time.monotonic() + 4
            while time.monotonic() < deadline:
                if (self.root / "ledger").exists() and "client-started" in self.ledger():
                    break
                time.sleep(0.02)
            else:
                self.fail("test client did not start")
            supervisor.send_signal(signal.SIGTERM)
            self.assertEqual(supervisor.wait(timeout=5), 143)
            self.assertEqual(self.ledger(), [
                "server-started", "client-started", "client-stopped", "server-stopped",
            ])
        finally:
            if supervisor.poll() is None:
                supervisor.kill()
                supervisor.wait()


@unittest.skipUnless(os.getenv("REAADR_TEST_REAL_XVFB") == "1", "requires private Linux namespaces and Xvfb")
class NamespaceTests(unittest.TestCase):
    def test_concurrent_sessions_and_occupied_number(self):
        # Keep private servers alive while checking that their resources
        # are absent from the host and their display numbers cannot be reused.
        with tempfile.TemporaryDirectory(prefix="reaadr-gui-test-") as sandbox:
            root = Path(sandbox)
            paths = [Path("/tmp/.X11-unix/X1"), Path("/tmp/.X1-lock"),
                     Path("/tmp/.X11-unix/X87"), Path("/tmp/.X87-lock"),
                     Path("/tmp/.X11-unix/X88"), Path("/tmp/.X88-lock")]

            def snapshot():
                result = []
                for path in paths:
                    try:
                        info = path.lstat()
                        result.append((info.st_dev, info.st_ino, info.st_mode))
                    except FileNotFoundError:
                        result.append(None)
                return result

            before = snapshot()
            children = []
            client = """
set -eu
test "$DISPLAY" = "$2"
xset q >/dev/null
stat -c '%d:%i' "/tmp/.X11-unix/X${DISPLAY#:}" > "$1"
while [ ! -e finish ]; do sleep 0.05; done
"""
            try:
                for marker, display in (("first", ":87"), ("second", ":88")):
                    children.append(subprocess.Popen([
                        sys.executable, gui.__file__, display, "sh", "-ec", client, "smoke", marker, display,
                    ], cwd=root))
                deadline = time.monotonic() + 15
                while time.monotonic() < deadline:
                    markers = [root / "first", root / "second"]
                    if all(path.exists() and path.stat().st_size for path in markers):
                        break
                    self.assertTrue(all(child.poll() is None for child in children))
                    time.sleep(0.05)
                else:
                    self.fail("concurrent Xvfb sessions did not become ready")
                self.assertNotEqual((root / "first").read_text(), (root / "second").read_text())
                self.assertEqual(snapshot(), before)
                collision = subprocess.run(
                    [sys.executable, gui.__file__, ":87", "true"], cwd=root,
                    capture_output=True, text=True, timeout=5,
                )
                self.assertEqual(collision.returncode, 1)
                self.assertIn("display :87 is occupied", collision.stderr)
                (root / "finish").touch()
                for child in children:
                    self.assertEqual(child.wait(timeout=5), 0)
                self.assertEqual(snapshot(), before)
            finally:
                for child in children:
                    if child.poll() is None:
                        child.terminate()
                        child.wait(timeout=10)


if __name__ == "__main__":
    unittest.main()
