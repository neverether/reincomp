"""The packer takes a Bunker window only when it was built from this checkout's code (issue 33)."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import bunker_runtime
import bundle_webkit


class BunkerWindow(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.window = Path(folder.name)
        (self.window / "webkit").mkdir()
        self.source = self.window / "webkit/SOURCE"

    def test_a_window_of_this_checkout_is_taken(self):
        self.source.write_text(bundle_webkit.source_digest() + "\n", encoding="utf-8")
        bunker_runtime.check_window(self.window)

    def test_a_window_that_does_not_say_what_it_was_built_from_is_refused(self):
        with self.assertRaisesRegex(ValueError, "unknown code"):
            bunker_runtime.check_window(self.window)

    def test_a_window_of_other_code_stops_the_packer_before_it_builds_anything(self):
        self.source.write_text("0" * 64 + "\n", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "built from other code"):
            bunker_runtime.add_bunker(self.window / "runtime", self.window / "bunker", self.window / "work", window=self.window)

    def test_the_digest_follows_every_source_and_not_its_line_endings(self):
        read, before = Path.read_bytes, bundle_webkit.source_digest()
        with mock.patch.object(Path, "read_bytes", lambda p: read(p).replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")):
            self.assertEqual(bundle_webkit.source_digest(), before)
        for name in ("game.c", "pad.h", "pad_devices.h", "view.c", "main.c", "stub.c", "build.sh", "desktop-cursor.h", "bundle_webkit.py"):
            with self.subTest(name), mock.patch.object(Path, "read_bytes", lambda p: read(p) + (b"\n" if p.name == name else b"")):
                self.assertNotEqual(bundle_webkit.source_digest(), before)


if __name__ == "__main__":
    unittest.main()
