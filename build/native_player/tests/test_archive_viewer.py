"""Local Archive checks. BUNKER_CHECKOUT may point at the prepared release pin.
Set ARCHIVE_DUMP to an extracted revisions/0 for model and motion integration tests.
"""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

NATIVE = Path(__file__).resolve().parents[1]
ROOT = NATIVE.parents[1]
BUNKER = Path(os.environ.get("BUNKER_CHECKOUT", ROOT.parent / "bunker")).resolve()
SOURCE = BUNKER / "android/app/src/main/python"
SERVER = BUNKER / "server"
sys.path.insert(0, str(ROOT / "build"))
import native_release as release
from prepare_mobile_mods import stage_mobile_archive


@unittest.skipUnless((SOURCE / "archive").is_dir(), "requires the pinned Bunker checkout")
class Viewer(unittest.TestCase):
    def test_mobile_stages_sources_before_regenerating(self):
        with tempfile.TemporaryDirectory() as temp:
            tree = Path(temp)
            app = tree / "android/app/src/main/python"
            web = tree / "overlays/python/web"
            assets = tree / "overlays/server/mobile/unityasset"
            shutil.copytree(SOURCE / "archive", app / "archive")
            shutil.copytree(BUNKER / "overlays/python/web", web)
            shutil.copytree(BUNKER / "overlays/server/mobile/unityasset", assets)
            self.assertTrue(stage_mobile_archive(tree))
            self.assertFalse((app / "web").exists())
            self.assertIn("window.BunkerTimeline(", (app / "archive/static/programme.js").read_text("utf-8"))
            self.assertIn("window.BunkerTimeline(", (web / "static/js/content.js").read_text("utf-8"))
            self.assertTrue((assets / "humanoid.go").exists())
            shutil.copytree(web, app / "web")
            shutil.copytree(assets, tree / "server/mobile/unityasset")
            self.assertFalse(stage_mobile_archive(tree))

    def test_prepare_twice(self):
        with tempfile.TemporaryDirectory() as temp:
            app = Path(temp) / "app"
            shutil.copytree(SOURCE, app, ignore=shutil.ignore_patterns("__pycache__", "*.pyc"))
            release.prepare_desktop_app(app)
            release.prepare_desktop_app(app)
            self.assertEqual((app / "web/static/js/content.js").read_text("utf-8").count("window.BunkerTimeline("), 1)
            env = dict(os.environ, PYTHONPATH=os.pathsep.join(map(str, (app, app / "tools"))))
            subprocess.run([sys.executable, "-B", str(NATIVE / "archive_3d/tests/verify_staged.py")],
                           check=True, env=env, cwd=temp)

    @unittest.skipUnless(shutil.which("go") and (SERVER / "mobile/unityasset").exists(),
                         "requires Go and the prepared server")
    def test_converter(self):
        with tempfile.TemporaryDirectory() as temp:
            work = Path(temp)
            sources = release.archive_3d_overlay(SERVER, work)
            sources[SERVER / "mobile/unityasset/rig_test.go"] = NATIVE / "archive_3d/tests/rig_test.go"
            overlay = work / "viewer.json"
            overlay.write_text(json.dumps({"Replace": {str(k): str(v) for k, v in sources.items()}}), encoding="utf-8")
            subprocess.run(["go", "test", "-overlay=" + str(overlay), "-run", "^TestArchive",
                            "./mobile/unityasset"], check=True, cwd=SERVER, env=dict(os.environ, CGO_ENABLED="0"))


if __name__ == "__main__":
    unittest.main()
