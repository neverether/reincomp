"""Easy Setup regression tests for both editions and their shared installation, without game files."""
from contextlib import redirect_stdout
from fnmatch import fnmatchcase
import io
import json
from pathlib import Path
import re
import sys
import tempfile
import unittest
import unittest.mock
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "build"))
from game_regions import PROFILES
from recomplauncher import package, prepare

PLATFORMS = ("windows", "linux")
EDITIONS = (("global", "jp"), ("jp", "global"))


class EasySetup(unittest.TestCase):
    def test_remembered_inputs_and_commands(self):
        for platform in PLATFORMS:
            for region, other in EDITIONS:
                with self.subTest(platform=platform, region=region):
                    game = PROFILES[region]
                    profile = package.launcher_profile(platform, region)
                    setup = profile["prepare"]
                    self.assertIn(game["label"], profile["name"])
                    self.assertIn(game["label"], setup["label"])
                    apk, master, resources = profile["inputs"]
                    self.assertEqual(apk["role"], "game")
                    self.assertEqual(apk["formats"], [{"type": "file", "extensions": ["apk", "apkm", "xapk", "apks"]}])
                    self.assertIn(game["masterName"], master["label"])
                    for field, kind in ((apk, "apk"), (master, "master")):
                        self.assertIn(game["label"], field["label"])
                        dump, = field["dumps"]
                        self.assertEqual(dump["size"], game[kind + "Size"])
                        self.assertEqual(dump["crc32"], game[kind + "CRC32"])

                    # The launcher keys remembered selections by ID, including pre-fix selections.
                    ids = [apk["id"], master["id"], resources["id"]]
                    previous = package.launcher_profile(platform, other)
                    saved = {"game", "master", *(item["id"] for item in previous["inputs"])}
                    self.assertEqual(saved.intersection(ids), {"resources"})
                    self.assertEqual(len(set(ids)), 3)
                    self.assertEqual(setup["args"][-3:], ["{input:" + key + "}" for key in ids])
                    self.assertEqual(setup["done"][0], "{data}/ready-jp" if region == "jp" else "{data}/ready")
                    self.assertTrue(setup["done"][-1].endswith("/" + prepare.MASTER))
                    if platform == "linux":
                        state = "{data}/jp/.reincomp-jp/" if region == "jp" else "{data}/.reincomp/"
                        self.assertTrue(all(path.startswith(state) for path in setup["done"][1:] + profile["saves"]))
                        self.assertEqual(setup["program"], [f"runtime/{package.VERSION}/python/bin/python3"])
                    else:
                        self.assertEqual(setup["program"], ["pods/python/python.exe"])
                        self.assertEqual(profile["start"]["program"], ["launcher.exe"])

    def test_region_validation(self):
        for platform in PLATFORMS:
            for region, other in EDITIONS:
                game, alt = PROFILES[region], PROFILES[other]
                recipe = package.setup_recipe(platform, region, dict(game, metadata={}))
                with self.subTest(platform=platform, region=region):
                    with patch.object(prepare, "digest", side_effect=[game["apkSHA256"], game["masterSHA256"]]):
                        self.assertEqual(prepare.check_inputs(recipe, "apk", "master"), game["masterName"])

                    def rejected(apk_hash, master_hash):
                        with patch.object(prepare, "digest", side_effect=[apk_hash, master_hash]):
                            with self.assertRaises(ValueError) as error:
                                prepare.check_inputs(recipe, "apk", "master")
                        self.assertIn(game["label"], str(error.exception))
                        return str(error.exception)

                    message = rejected(alt["apkSHA256"], alt["masterSHA256"])
                    self.assertIn("Both files are " + alt["label"], message)
                    self.assertIn(package.archive_name(platform, other), message)
                    self.assertIn("The APK is " + alt["label"], rejected(alt["apkSHA256"], game["masterSHA256"]))
                    message = rejected(game["apkSHA256"], alt["masterSHA256"])
                    self.assertIn("master data is " + alt["label"], message)
                    self.assertIn(game["masterName"], message)
                    for message in (rejected("bad", game["masterSHA256"]), rejected(game["apkSHA256"], "bad")):
                        self.assertNotIn(alt["label"], message)
                        self.assertNotIn("Add a build", message)

    def test_recomplauncher_installs_the_global_archive(self):
        # Issue 36: the launcher's list names reincomp-*-<platform>-x64.*, and without a usable name
        # it takes the file with the most system and processor words, the last of equals.
        for platform, ending in (("windows", "-windows-x64.zip"), ("linux", "-linux-x64.tar.gz")):
            with self.subTest(platform=platform):
                name, jp = package.archive_name(platform, "global"), package.archive_name(platform, "jp")
                self.assertTrue(fnmatchcase(name, "reincomp-*" + ending))
                self.assertFalse(fnmatchcase(jp, "reincomp-*" + ending))
                words = re.split("[^a-z0-9]+", jp.replace("x86_64", "x64"))
                self.assertIn(platform, words)
                self.assertFalse({"x64", "amd64", "win64", "64bit"}.intersection(words))

    def test_wrong_region_rejected_before_import_or_reusing_ready_state(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            recipe = package.setup_recipe("windows", "jp", dict(PROFILES["jp"], metadata={}))
            (root / "recipe.json").write_text(json.dumps(recipe))
            (root / "ready-jp").write_text("existing installation")
            hashes = [PROFILES["global"][kind + "SHA256"] for kind in ("apk", "master")]
            with (patch.object(prepare, "SETUP", root), patch.object(prepare, "DATA", root),
                  patch.object(prepare, "digest", side_effect=hashes), redirect_stdout(io.StringIO()),
                  self.assertRaisesRegex(ValueError, "Both files are Global")):
                prepare.prepare("game.apk", "master", root / "missing.7z")
            self.assertEqual((root / "ready-jp").read_text(), "existing installation")


def filled(arguments, files):
    """RecompLauncher's own rule: an argument naming a file that was not chosen is left out."""
    result = []
    for argument in arguments:
        for name, path in files.items():
            argument = argument.replace("{input:" + name + "}", path)
        if "{input:" not in argument:
            result.append(argument)
    return result


class BothEditions(unittest.TestCase):
    def test_each_edition_is_a_game_with_its_own_files_and_saves(self):
        for platform in PLATFORMS:
            with self.subTest(platform=platform):
                profile = package.launcher_profile(platform, "both")
                single = {region: package.launcher_profile(platform, region) for region in PROFILES}
                self.assertEqual([game["id"] for game in profile["games"]], ["global", "jp"])
                listed = [field["id"] for field in profile["inputs"]]
                self.assertEqual(listed, ["game-global", "master-global", "game-jp", "master-jp", "resources"])
                for game in profile["games"]:
                    own = single[game["id"]]
                    self.assertEqual(game["name"], own["name"])
                    self.assertEqual(game["args"], ["--edition=" + game["id"]])
                    # The dump is listed by neither game, which is how both are asked for it.
                    self.assertEqual(game["inputs"], [field["id"] for field in own["inputs"][:2]])
                    self.assertEqual(len(game["saves"]), 3)
                # An installation from before this one keeps its files, saves, settings and program.
                for key in ("saves", "config", "settings", "start"):
                    self.assertEqual(profile[key], single["global"][key])
                self.assertEqual(profile["games"][0]["saves"], single["global"]["saves"])
                self.assertEqual(profile["inputs"][:2] + profile["inputs"][-1:], single["global"]["inputs"])
                saves = profile["games"][1]["saves"]
                state = "{data}/jp/.reincomp-jp/save/" if platform == "linux" else "{install}/jp/data/server/"
                self.assertTrue(all(path.startswith(state) for path in saves))
                self.assertFalse(set(saves).intersection(profile["saves"]))
                # RecompLauncher asks for every file of this list whichever game is played.
                self.assertNotIn("done", profile["prepare"])
                first, second = profile["folders"]["logs"]
                self.assertEqual(first["if"], first["path"])
                self.assertNotIn("if", second)

    def test_setup_is_told_only_the_chosen_game_s_files(self):
        arguments = package.launcher_profile("windows", "both")["prepare"]["args"]
        with tempfile.TemporaryDirectory() as tmp:
            for region in PROFILES:
                with self.subTest(region=region):
                    files = {f"game-{region}": f"{tmp}/a.apk", f"master-{region}": f"{tmp}/m.bin.e", "resources": f"{tmp}/dump.7z"}
                    chosen = prepare.chosen_files(filled(arguments, files)[3:])
                    self.assertEqual(sorted(chosen), sorted([f"apk-{region}", f"master-{region}", "resources"]))
                    self.assertEqual(chosen[f"apk-{region}"], Path(tmp, "a.apk").resolve())
            with self.assertRaises(ValueError):
                prepare.chosen_files(["--resources"])

    def run_setup(self, root, files):
        calls = []
        own = lambda *args: calls.append(("own", *args))
        other = lambda command: calls.append(("other", *command)) or unittest.mock.Mock(returncode=0)
        with (patch.object(prepare, "SETUP", root / "setup"), patch.object(prepare, "INSTALL", root),
              patch.object(prepare, "prepare_own", own), patch.object(prepare.subprocess, "run", other),
              patch.object(prepare, "WINDOWS", True), redirect_stdout(io.StringIO())):
            prepare.prepare_editions(files)
        return calls

    def test_the_other_edition_is_completed_and_sets_itself_up(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            recipe = package.setup_recipe("windows", "global", dict(PROFILES["global"], metadata={}), True)
            self.assertEqual(recipe["editions"], ["global", "jp"])
            self.assertNotIn("archive", recipe["alternative"])
            for name, text in (("setup/recipe.json", json.dumps(recipe)), ("game/shared.dll", "both"),
                               ("setup/prepare.py", "script"), ("jp/setup/shared.json", '["game/shared.dll", "setup/prepare.py"]'),
                               ("jp/game/GuestRuntime.dll", "japanese"), ("jp/game/shared.dll", "an older release's")):
                (root / name).parent.mkdir(parents=True, exist_ok=True)
                (root / name).write_text(text)
            apk, master, dump = Path("a.apk"), Path("m.bin.e"), Path("dump.7z")

            self.assertEqual(self.run_setup(root, {"apk-global": apk, "master-global": master, "resources": dump}),
                             [("own", apk, master, dump)])
            self.assertFalse((root / "jp/setup/prepare.py").exists())

            jp = root / "jp"
            calls = self.run_setup(root, {"apk-jp": apk, "master-jp": master, "resources": dump})
            self.assertEqual(calls, [("other", jp / "pods/python/python.exe", "-I", "-B", jp / "setup/prepare.py", apk, master, dump)])
            self.assertEqual((jp / "game/shared.dll").read_text(), "both")
            self.assertEqual((jp / "setup/prepare.py").read_text(), "script")
            self.assertEqual((jp / "game/GuestRuntime.dll").read_text(), "japanese")
            # A second run leaves the copies alone.
            (jp / "setup/prepare.py").chmod(0o444)
            self.run_setup(root, {"apk-jp": apk, "master-jp": master, "resources": dump})

            for files in ({"resources": dump}, {"apk-jp": apk, "master-jp": master}, {"apk-jp": apk, "resources": dump}):
                with self.assertRaises(ValueError):
                    self.run_setup(root, files)

    def test_the_other_edition_s_files_point_at_its_game(self):
        game, alt = PROFILES["global"], PROFILES["jp"]
        recipe = package.setup_recipe("windows", "global", dict(game, metadata={}), True)
        with patch.object(prepare, "digest", side_effect=[alt["apkSHA256"], alt["masterSHA256"]]):
            with self.assertRaises(ValueError) as error:
                prepare.check_inputs(recipe, "apk", "master")
        self.assertIn("Open " + package.launcher_profile("windows", "jp")["name"] + " in RecompLauncher", str(error.exception))
        self.assertNotIn("Add a build", str(error.exception))

    def test_the_download_holds_shared_files_once(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder, other = Path(tmp, "install"), Path(tmp, "jp")
            for root, runtime in ((folder, "global"), (other, "japanese")):
                for name, text in (("game/GuestRuntime.dll", runtime), ("game/UnityPlayer.dll", "unity"),
                                   ("setup/prepare.py", "script"), ("setup/recipe.json", runtime)):
                    (root / name).parent.mkdir(parents=True, exist_ok=True)
                    (root / name).write_text(text)
            package.share(folder, other, "jp")
            kept = sorted(path.relative_to(folder / "jp").as_posix() for path in (folder / "jp").rglob("*") if path.is_file())
            self.assertEqual(kept, ["game/GuestRuntime.dll", "setup/recipe.json", "setup/shared.json"])
            self.assertEqual(json.loads((folder / "jp/setup/shared.json").read_text()), ["game/UnityPlayer.dll", "setup/prepare.py"])
            self.assertEqual((folder / "game/GuestRuntime.dll").read_text(), "global")

    def test_linux_starts_the_chosen_edition(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            recipe = package.setup_recipe("linux", "global", dict(PROFILES["global"], metadata={}), True)
            runtimes = {"global": root / "runtime/9/launcher", "jp": root / "jp/runtime" / recipe["version"] / "launcher"}
            for path in (root / "setup/recipe.json", *runtimes.values(), root / "data/.reincomp/server-ports.json"):
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(json.dumps(recipe) if path.name == "recipe.json" else '{"assetPort": 9000}')
            started = []
            with (patch.object(prepare, "SETUP", root / "setup"), patch.object(prepare, "INSTALL", root),
                  patch.object(prepare, "DATA", root / "data"), patch.object(prepare.os, "chdir", started.append),
                  patch.object(prepare.os, "execv", lambda program, args: started.append((program, args[1:]))),
                  patch.object(prepare.sys, "executable", str(root / "runtime/9/python/bin/python3"))):
                prepare.linux_play(["--", "--launcher", "--edition=global"])
                with self.assertRaisesRegex(ValueError, "Set up the Japanese"):
                    prepare.linux_play(["--", "--edition=jp"])
                (root / "data/jp/.reincomp-jp").mkdir(parents=True)
                prepare.linux_play(["--", "-screen-fullscreen", "1", "--edition=jp"])
                with self.assertRaisesRegex(ValueError, "no kr edition"):
                    prepare.linux_play(["--", "--edition=kr"])
            self.assertEqual(started, [root / "data", (runtimes["global"].resolve(), ["--launcher", "--"]),
                                       root / "data/jp", (runtimes["jp"], ["--no-launcher", "--", "-screen-fullscreen", "1"])])
            self.assertEqual((root / "data/jp/.reincomp-jp/server-ports.json").read_text(), '{"assetPort": 9000}')


if __name__ == "__main__":
    unittest.main()
