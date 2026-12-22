"""Source selection must distinguish revisions with the same release number."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import native_release


class BunkerPin(unittest.TestCase):
    def test_offline_sibling_and_changed_commit(self):
        with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, {}, clear=False):
            os.environ.pop("BUNKER_CHECKOUT", None)
            root, bunker, cache = (Path(tmp) / p for p in ("player", "bunker", "work"))
            root.mkdir()
            bunker.mkdir()

            def git(*args):
                return subprocess.check_output(
                    ["git", "-c", "user.name=Test", "-c", "user.email=test@example.org", *args],
                    cwd=bunker, text=True).strip()

            git("init", "-q")
            (bunker / "VERSION").write_text("1.0")
            git("add", "VERSION")
            git("commit", "-qm", "first")
            pin = {"release": "v1.0", "commit": git("rev-parse", "HEAD")}
            (root / "bunker.lock.json").write_text(json.dumps({"bunker": pin}))
            with patch.object(native_release, "ROOT", root):
                self.assertEqual(native_release.pinned_bunker(cache, offline=True), bunker)
                git("commit", "--allow-empty", "-qm", "second")
                with self.assertRaisesRegex(ValueError, "matching prepared"):
                    native_release.pinned_bunker(cache, offline=True)
                with self.assertRaisesRegex(ValueError, "pinned commit"):
                    native_release.pinned_bunker(cache, bunker, offline=True)
                os.environ["BUNKER_CHECKOUT"] = str(bunker)
                with self.assertRaisesRegex(ValueError, "pinned commit"):
                    native_release.pinned_bunker(cache, offline=True)
