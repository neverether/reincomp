"""Regression tests for building a portable update in the launcher or a standalone browser."""
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import queue
import shutil
import subprocess
import sys
import tempfile
from threading import Event
import time
import unittest
from unittest.mock import patch
import urllib.request
from urllib.parse import urlsplit

from update_player import apply_update, browser_job, rebuild


@unittest.skipUnless(sys.platform == "win32", "requires Windows file sharing")
class InstallUpdateTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.folder = Path(directory.name)
        self.exe = self.folder / "custom player.exe"
        self.exe.write_bytes(b"installed")
        self.stage = self.folder / ".bunker-update-123/player.exe"
        self.stage.parent.mkdir()
        self.stage.write_bytes(b"verified update")
        self.data = self.folder / ".bunker-player/data"
        self.data.mkdir(parents=True)
        self.error_log = self.data / "last-update-error.log"
        self.error_log.write_text("earlier failure")

    def apply(self, args=()):
        digest = hashlib.sha256(self.stage.read_bytes()).hexdigest()
        return apply_update(self.stage, self.exe, digest, 0, list(args))

    def test_temporary_lock_on_old_player(self):
        with self.exe.open("rb") as held, patch("update_player.subprocess.Popen") as restart:
            with patch("update_player.time.sleep", side_effect=lambda _: held.close()) as retry:
                self.apply(["-launcher"])
            retry.assert_called_once()
        self.assertEqual(self.exe.read_bytes(), b"verified update")
        self.assertFalse(self.error_log.exists())
        restart.assert_called_once_with([self.exe, "-launcher"], cwd=self.folder)

    def test_permanent_failure_restores_old_player(self):
        import ctypes
        rename = os.rename
        for code in (5, 32, 33):
            with self.subTest(code=code):
                def deny_stage(source, target):
                    if source == self.stage:
                        raise ctypes.WinError(code)
                    rename(source, target)

                with patch("update_player.os.rename", side_effect=deny_stage), patch("update_player.RENAME_TIMEOUT", 0), \
                     patch("update_player.subprocess.Popen") as restart, self.assertRaises(RuntimeError) as caught:
                    self.apply()
                message = str(caught.exception)
                self.assertIn(f"move new in failed (WinError {code})", message)
                self.assertIn("write to" if code == 5 else "holding the file open", message)
                self.assertEqual(self.exe.read_bytes(), b"installed")
                self.assertEqual(self.stage.read_bytes(), b"verified update")
                self.assertEqual(self.error_log.read_text(), "earlier failure")
                restart.assert_not_called()

    def test_stage_sharing_violation_keeps_old_name_during_retry(self):
        with self.stage.open("rb") as held, patch("update_player.subprocess.Popen"):
            def unlock(_):
                self.assertEqual(self.exe.read_bytes(), b"installed")
                held.close()

            with patch("update_player.time.sleep", side_effect=unlock) as retry:
                self.apply()
            retry.assert_called_once()
        self.assertEqual(self.exe.read_bytes(), b"verified update")

    def test_access_denied_moving_old_names_step_and_preserves_log(self):
        import ctypes
        with patch("update_player.os.rename", side_effect=ctypes.WinError(5)), \
             patch("update_player.time.sleep") as retry, self.assertRaises(RuntimeError) as caught:
            self.apply()
        self.assertIn("move old aside failed (WinError 5)", str(caught.exception))
        self.assertIn("write to", str(caught.exception))
        self.assertEqual(self.exe.read_bytes(), b"installed")
        self.assertEqual(self.error_log.read_text(), "earlier failure")
        retry.assert_not_called()

    def test_rollback_sharing_violation_recovers_original(self):
        import ctypes
        rename = os.rename

        def lock_both(source, target):
            if source == self.stage or source.name == "old.exe":
                raise ctypes.WinError(32)
            rename(source, target)

        with patch("update_player.os.rename", side_effect=lock_both), patch("update_player.RENAME_TIMEOUT", 0), \
             self.assertRaises(RuntimeError) as caught:
            self.apply()
        self.assertIn("move new in failed (WinError 32)", str(caught.exception))
        self.assertIn("rollback failed (WinError 32)", str(caught.exception))
        self.assertEqual(self.exe.read_bytes(), b"installed")

    def test_running_image_is_replaced_while_old_process_lives(self):
        system = Path(os.environ["SystemRoot"]) / "System32"
        shutil.copyfile(system / "ping.exe", self.exe)
        shutil.copyfile(system / "cmd.exe", self.stage)
        old = subprocess.Popen([self.exe, "-t", "127.0.0.1"], creationflags=subprocess.CREATE_NO_WINDOW,
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            new = self.apply(["/d", "/c", "echo updated>restarted.txt"])
            self.assertEqual(new.wait(timeout=10), 0)
            result = self.folder / "restarted.txt"
            self.assertEqual(result.read_text().strip(), "updated")
            self.assertIsNone(old.poll())
            self.assertEqual((self.stage.parent / "old.exe").read_bytes(), (system / "ping.exe").read_bytes())
        finally:
            old.terminate()
            old.wait(timeout=10)


class LauncherWebViewTest(unittest.TestCase):
    def test_existing_webview_builds_without_edge(self):
        result = b"portable update"
        digest = hashlib.sha256(result).hexdigest()
        kit = json.dumps(dict(bunkerVersion="1.2.3", preparedRuntimeFormat=1, files={})).encode()
        manifest = json.dumps(dict(sourceExeSHA256=digest, kitSHA256=hashlib.sha256(kit).hexdigest(), parts=[])).encode()
        files = {"windows/runtime/runtime.json": manifest, "windows/kit.json": kit, "bundles/notices.json": b'{"parts":[]}'}
        origin = "http://127.0.0.1:43210"
        pages = queue.Queue()

        def progress(line, **kwargs):
            if line.startswith("UPDATE_PAGE "):
                pages.put(line.removeprefix("UPDATE_PAGE "))

        cancel = Event()
        with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(max_workers=1) as pool, \
                patch("update_player.edge_path", side_effect=AssertionError("looked for Edge")), \
                patch("update_player.fetch", side_effect=lambda base, name, *args: files[name]), \
                patch("builtins.print", side_effect=progress):
            output = Path(tmp) / "player.exe"
            build = pool.submit(rebuild, Path(tmp), output, "1.2.3", hashlib.sha256(manifest).hexdigest(),
                                cancel=cancel, expected_exe=digest, launcher_origin=origin)
            try:
                page = pages.get(timeout=5)
                with urllib.request.urlopen(page, timeout=5) as response:
                    self.assertIn("frame-ancestors " + origin, response.headers["Content-Security-Policy"])
                    self.assertIn(b"start.js", response.read())
                with urllib.request.urlopen(page + "build.mjs", timeout=5) as response:
                    self.assertIn(b"compileWindows", response.read())
                request = urllib.request.Request(page + "result", data=result,
                                                 headers={"Origin": "http://" + urlsplit(page).netloc})
                with urllib.request.urlopen(request, timeout=5) as response:
                    self.assertEqual(response.status, 200)
                self.assertEqual(build.result(timeout=5), digest)
                self.assertEqual(output.read_bytes(), result)
            finally:
                cancel.set()


@unittest.skipUnless(sys.platform == "win32", "requires Windows job objects")
class BrowserJobTest(unittest.TestCase):
    def test_edge_handoff_and_cleanup(self):
        import _winapi

        with tempfile.TemporaryDirectory() as folder:
            ready = Path(folder) / "child.pid"
            # The browser stub exits immediately while its replacement keeps building.
            child = ("import os, sys, time; from pathlib import Path; "
                     "Path(sys.argv[1]).write_text(str(os.getpid())); time.sleep(60)")
            parent_pid = Path(folder) / "stub.pid"
            stub = ("import os, subprocess, sys; from pathlib import Path; "
                    "Path(sys.argv[1]).write_text(str(os.getpid())); "
                    "subprocess.Popen([sys.executable, '-c', *sys.argv[2:]])")
            with browser_job([sys.executable, "-c", stub, str(parent_pid), child, str(ready)]) as active:
                deadline = time.monotonic() + 10
                while not ready.exists() or not ready.stat().st_size:
                    self.assertLess(time.monotonic(), deadline, "replacement browser did not start")
                    time.sleep(.05)
                try:
                    parent = _winapi.OpenProcess(0x100000, False, int(parent_pid.read_text()))
                except OSError as error:
                    if error.winerror != 87:  # The exited PID no longer exists.
                        raise
                else:
                    self.addCleanup(_winapi.CloseHandle, parent)
                    self.assertEqual(_winapi.WaitForSingleObject(parent, 5000), _winapi.WAIT_OBJECT_0)
                self.assertTrue(active())
                handle = _winapi.OpenProcess(0x100000, False, int(ready.read_text()))
                self.addCleanup(_winapi.CloseHandle, handle)
            self.assertEqual(_winapi.WaitForSingleObject(handle, 5000), _winapi.WAIT_OBJECT_0)

    def test_process_tree_exited_before_result(self):
        with browser_job([sys.executable, "-c", "pass"]) as active:
            deadline = time.monotonic() + 10
            while active():
                self.assertLess(time.monotonic(), deadline, "exited browser still reported active")
                time.sleep(.05)


if __name__ == "__main__":
    unittest.main()
