"""Split downloads of the game (.apkm, .xapk, .apks or two .apk files), without game files."""
from contextlib import redirect_stderr, redirect_stdout
import io
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "build"))
import from_apk
import game_apk
import game_regions
import native_release
import portable


def google_apk(files, signature=b""):
    """An APK as Google Play lays it out: uncompressed files start at a multiple of 4 bytes, libraries at one of 4096."""
    out, listing = bytearray(), bytearray()
    for file, data, stored in files:
        name, deflate = file.encode(), zlib.compressobj(9, zlib.DEFLATED, -15)
        packed = data if stored else deflate.compress(data) + deflate.flush()
        head = struct.pack("<5H3IH", 0, 0x800, 0 if stored else 8, 0x2821, 0x221, zlib.crc32(data), len(packed), len(data), len(name))
        padding = -(len(out) + 30 + len(name)) % (4096 if name.endswith(b".so") else 4) if stored else 0
        listing += b"PK\1\2\0\0" + head + struct.pack("<4H2I", 0, 0, 0, 0, 0, len(out)) + name
        out += b"PK\3\4" + head + struct.pack("<H", padding) + name + bytes(padding) + packed
    out += signature
    return bytes(out + listing + struct.pack("<4s4H2IH", b"PK\5\6", 0, 0, len(files), len(files), len(listing), len(out), 0))


BEFORE = [("META-INF/a.version", b"1.0", True), (game_apk.DATA, b"metadata" * 900, False), ("classes.dex", b"dex" * 501, True)]
LIBRARIES = [(game_apk.CODE, b"il2cpp" * 3000, True), ("lib/arm64-v8a/libunity.so", b"unity" * 1111, True)]
AFTER = [("res/icon.png", b"icon" * 333, True), ("resources.arsc", b"arsc" * 2001, True), ("stamp-cert-sha256", b"stamp", False)]
MANIFEST = google_apk([("AndroidManifest.xml", b"<manifest/>" * 9, False)], b"signature of the complete APK")[:-22]
COMPLETE = google_apk([("AndroidManifest.xml", b"<manifest/>" * 9, False), *BEFORE, *LIBRARIES, *AFTER],
                      b"signature of the complete APK")
BASE = google_apk([("AndroidManifest.xml", b"<manifest requiredSplitTypes/>" * 40, False), *BEFORE, *AFTER], b"signature of base")
ARM64 = google_apk([("AndroidManifest.xml", b"<manifest split/>", False), *LIBRARIES, ("META-INF/MANIFEST.MF", b"MF", False)],
                   b"signature of arm64")
# The parts of the other edition, and of another version of the game.
OTHER_BASE = google_apk([("AndroidManifest.xml", b"<manifest/>", False), (game_apk.DATA, b"other metadata", False)])
OTHER_ARM64 = google_apk([("AndroidManifest.xml", b"<manifest split/>", False), (game_apk.CODE, b"other il2cpp", True)])
OLD_ARM64 = google_apk([("AndroidManifest.xml", b"<manifest split/>", False), (game_apk.CODE, b"old il2cpp", True)])


class OneWay(bytearray):
    """Only written to, never moved back: the ZIP then notes each file's size behind it, as in .apkm downloads."""

    def write(self, data):
        self += data
        return len(data)

    def flush(self):
        pass


def container(method=ZIP_DEFLATED, **apks):
    out = OneWay() if method == ZIP_DEFLATED else io.BytesIO()
    with ZipFile(out, "w", method) as z:
        z.writestr("info.json", "{}")
        for name, data in apks.items():
            z.writestr(name.replace("__", "/") + ".apk", data)
    return bytes(out) if method == ZIP_DEFLATED else out.getvalue()


PARTS = tuple(zlib.crc32(files[at][1]) for files, at in ((BEFORE, 1), (LIBRARIES, 0)))
OTHER_PARTS = zlib.crc32(b"other metadata"), zlib.crc32(b"other il2cpp")


class SplitDownload(unittest.TestCase):
    """Most downloads of the game hold the two parts that Google Play installs."""

    def complete(self, chosen, data, **beside):
        """What a build uses when chosen is picked: the APK's bytes, or the message."""
        with tempfile.TemporaryDirectory() as tmp, patch.object(game_apk, "REGIONS", {"global": OTHER_PARTS, "jp": PARTS}):
            root = Path(tmp)
            for name in ("picked", "work"):
                (root / name).mkdir()
            for name, content in {chosen: data, **{key + ".apk": value for key, value in beside.items()}}.items():
                (root / "picked" / name).write_bytes(content)
            before = sorted(path.name for path in (root / "picked").iterdir())
            try:
                path = game_apk.complete_apk(root / "picked" / chosen, root / "work", {"jp": MANIFEST}.get)
                result = path.read_bytes()
                self.assertEqual(path.parent.name, "picked" if result == data else "work")
            except ValueError as error:
                result = str(error)
            self.assertEqual(sorted(path.name for path in (root / "picked").iterdir()), before)
            self.assertLessEqual([path.name for path in (root / "work").iterdir()], ["game.apk"])
            return result

    def test_every_kind_gives_the_original(self):
        for name, chosen in {
            "complete": ("game.apk", COMPLETE),
            "apkm": ("game.apkm", container(base=BASE, split_config_arm64_v8a=ARM64)),
            "xapk": ("game.xapk", container(ZIP_STORED, config_arm64_v8a=ARM64, com_game=BASE)),
            "apks": ("game.apks", container(splits__base_en=google_apk([("AndroidManifest.xml", b"<manifest/>", False)]),
                                            splits__base_master=BASE, splits__base_arm64_v8a=ARM64)),
            "complete inside": ("game.xapk", container(game=COMPLETE)),
        }.items():
            with self.subTest(name):
                self.assertEqual(self.complete(*chosen), COMPLETE)

    def test_loose_parts_find_each_other_in_their_folder(self):
        for name, chosen, beside in (
            ("base", BASE, {"split_config.arm64_v8a": ARM64}),
            ("arm64", ARM64, {"base": BASE}),
            ("among other files", BASE, {"old": OLD_ARM64, "damaged": b"PK", "split": ARM64}),
            ("beside the other edition", BASE, {"a_base": OTHER_BASE, "a_split": OTHER_ARM64, "split": ARM64}),
            ("beside the complete APK", ARM64, {"game": COMPLETE}),
        ):
            with self.subTest(name):
                self.assertEqual(self.complete("chosen.apk", chosen, **beside), COMPLETE)

    def test_one_part_says_what_is_missing(self):
        for name, chosen, beside in (
            ("chosen.apk", BASE, {}), ("chosen.apk", ARM64, {}), ("chosen.apk", BASE, {"other": OTHER_ARM64}),
            ("chosen.apkm", container(base=BASE), {"split": ARM64}),
        ):
            with self.subTest(name=name, beside=[*beside]):
                self.assertIn("only one part of the game", self.complete(name, chosen, **beside))

    def test_damaged_downloads(self):
        apkm = container(base=BASE, split_config_arm64_v8a=ARM64)
        for name, data in (("cut.apkm", apkm[:-200]), ("cut.apk", BASE[:-200]), ("changed.apkm", apkm[:300] + b"changed" + apkm[307:])):
            with self.subTest(name):
                self.assertTrue(self.complete(name, data).startswith(f"{name} is damaged."))

    def test_other_files_are_left_to_the_usual_check(self):
        for name, data in (("master.bin.e", b"master data" * 99), ("old.apk", OLD_ARM64), ("old.apkm", container(base=OLD_ARM64))):
            with self.subTest(name):
                self.assertEqual(self.complete(name, data, split=ARM64), data)


class CommandLine(unittest.TestCase):
    """Both builds take a split download and work with the complete APK."""

    def start(self, module, options, region, *parts):
        """Start main() with the first of the parts. Returns the APK that reaches the build."""
        seen = []

        def build(args, *_):
            seen.append(args.apk.read_bytes())

        def check_pair(apk, _master):
            if apk.read_bytes() != COMPLETE:
                raise ValueError("Not the original")
            return region

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "tools.json").write_text("{}")
            (root / "bunker/web/originals").mkdir(parents=True)
            (root / f"bunker/web/originals/{region}.bin").write_bytes(MANIFEST)
            for number, part in enumerate(parts):
                (root / f"{number}.apk").write_bytes(part)
            arguments = ["build", "--apk", root / "0.apk", "--master", root / "tools.json", "--out", root / "out"]
            for option in options:
                arguments += ["--" + option, root]
            with (patch.object(sys, "argv", [str(argument) for argument in arguments]), redirect_stdout(io.StringIO()),
                  patch.object(game_apk, "REGIONS", {region: PARTS}), patch.object(game_regions, "check_pair", check_pair),
                  patch.object(native_release, "pinned_bunker", return_value=root / "bunker"),
                  patch.object(from_apk, "japanese_install", build), patch.object(module, "build", build)):
                module.main()
            self.assertEqual(list((root / "out").iterdir()), [])
        return seen

    def test_builds_work_with_the_original(self):
        builds = [(from_apk, ("assets",))]
        if os.name == "nt":  # The portable build runs on Windows only.
            builds.append((portable, ("unity-player", "llvm", "cxx", "go", "node", "native")))
        for module, options in builds:
            for region in ("global", "jp"):
                with self.subTest(build=module.__name__, region=region):
                    self.assertEqual(self.start(module, options, region, BASE, ARM64), [COMPLETE])
                    self.assertEqual(self.start(module, options, region, COMPLETE), [COMPLETE])
                    message = io.StringIO()
                    with redirect_stderr(message), self.assertRaises(SystemExit):
                        self.start(module, options, region, ARM64)
                    self.assertIn("only one part of the game", message.getvalue())


if __name__ == "__main__":
    unittest.main()
