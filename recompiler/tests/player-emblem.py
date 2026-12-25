"""The kit's emblem recipe must point at a blank placeholder in GameAssembly.dll."""
import hashlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "web"))
from check_player import check_emblem, check_home, check_kit, check_windowed

PNG = b"\x89PNG\r\n\x1a\n" + bytes(range(200)) * 3


def player(dll, offset, size=len(PNG), digest=None):
    packed = io.BytesIO()
    with ZipFile(packed, "w") as z:
        z.writestr("game/GameAssembly.dll", dll)
        z.writestr("game/portable-emblem.json", json.dumps(
            {"offset": offset, "size": size, "sha256": digest or hashlib.sha256(PNG).hexdigest()}))
    return packed.getvalue()


class EmblemTest(unittest.TestCase):
    def test_blank_placeholder_passes(self):
        dll = b"code" * 100 + bytes(len(PNG)) + b"more" * 50
        check_emblem(player(dll, 400))

    def test_stale_offset_is_rejected(self):
        # The 0.3.10 and 0.3.11 kits: the adapter moved and still held the image.
        dll = b"code" * 150 + PNG + b"more" * 50
        with self.assertRaisesRegex(ValueError, "placeholder"):
            check_emblem(player(dll, 400))

    def test_embedded_image_is_rejected(self):
        dll = b"code" * 100 + bytes(len(PNG)) + b"more" * 50 + PNG
        with self.assertRaisesRegex(ValueError, "still contains"):
            check_emblem(player(dll, 400))

    def test_recipe_outside_the_library_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "placeholder"):
            check_emblem(player(b"code" * 10, 400))

    def test_kit_parts_are_joined(self):
        dll = b"code" * 150 + PNG
        packed = player(dll, 400)
        with tempfile.TemporaryDirectory() as tmp:
            kit = Path(tmp)
            parts = []
            for n, start in enumerate(range(0, len(packed), 300), 1):
                (kit / f"player.part{n:02d}").write_bytes(packed[start:start + 300])
                parts.append([f"player.part{n:02d}", ""])
            (kit / "player.json").write_text(json.dumps({"parts": parts}))
            with self.assertRaisesRegex(ValueError, "placeholder"):
                check_kit(kit)


def program(subsystem):
    """A minimal PE header with the given subsystem (2 windowed, 3 console)."""
    exe = bytearray(0x200)
    exe[:2] = b"MZ"
    exe[0x3c:0x40] = (0x80).to_bytes(4, "little")
    exe[0x80:0x84] = b"PE\0\0"
    exe[0x80 + 0x5c:0x80 + 0x5e] = subsystem.to_bytes(2, "little")
    return bytes(exe)


class LauncherTest(unittest.TestCase):
    def test_windowed_launcher_passes(self):
        check_windowed(program(2))

    def test_console_launcher_is_rejected(self):
        # reincomp 0.6.0 shipped a console launcher: a terminal opened beside the game.
        with self.assertRaisesRegex(ValueError, "console program"):
            check_windowed(program(3))

    def test_other_files_are_rejected(self):
        with self.assertRaisesRegex(ValueError, "not a Windows program"):
            check_windowed(b"#!/bin/sh\n")

    def test_kit_launcher_is_checked(self):
        dll = b"code" * 100 + bytes(len(PNG))
        with tempfile.TemporaryDirectory() as tmp:
            kit = Path(tmp)
            (kit / "player.part01").write_bytes(player(dll, 400))
            (kit / "player.json").write_text(json.dumps({"parts": [["player.part01", ""]]}))
            check_kit(kit)  # no launcher yet, as in assemble_kit
            (kit / "launcher.exe").write_bytes(program(3))
            with self.assertRaisesRegex(ValueError, "console program"):
                check_kit(kit)
            (kit / "launcher.exe").write_bytes(program(2))
            check_kit(kit)


class HomeFolderTest(unittest.TestCase):
    def test_paths_of_the_building_computer_are_rejected(self):
        home = Path("C:/Users/someone") if sys.platform == "win32" else Path("/home/someone")
        path = str(home / ".cargo/registry/crate/src/lib.rs")
        for text in (path, path.upper(), path.replace("\\", "\\\\"), path.replace("\\", "/")):
            for code in ("utf-8", "utf-16-le"):
                files = {"game/GameAssembly.dll": b"code" + text.encode(code) + b"more", "pods/VERSION": b"1.0.0"}
                with self.assertRaisesRegex(ValueError, r"home folder of this computer: game/GameAssembly\.dll$"):
                    check_home(files, files.get, home)
        files = {"game/GameAssembly.dll": b"cargo\\registry\\crate\\src\\lib.rs", "a.txt": b"C:\\Users\\<user>\\AppData"}
        check_home(files, files.get, home)
        check_home({"a.py": b""}, {"a.py": b"/root/x"}.get, Path("/root"))

    def test_the_whole_kit_is_searched(self):
        home = Path.home()
        if len(home.parts) < 3:
            self.skipTest("this home folder names nobody")
        named = str(home / "x.cpp").encode()
        dll = b"code" * 100 + bytes(len(PNG))
        with tempfile.TemporaryDirectory() as tmp:
            kit = Path(tmp)
            (kit / "player.part01").write_bytes(player(dll + named, 400))
            (kit / "player.json").write_text(json.dumps({"parts": [["player.part01", ""]]}))
            packed = kit / "kit.zip"
            with ZipFile(packed, "w") as z:
                for name in ("player.part01", "player.json"):
                    z.write(kit / name, name)
            for source in (packed, kit):
                with self.assertRaisesRegex(ValueError, "home folder"):
                    check_kit(source)
            packed.unlink()
            (kit / "player.part01").write_bytes(player(dll, 400))
            check_kit(kit)
            (kit / "link").mkdir()
            (kit / "link/host.o").write_bytes(named)
            with self.assertRaisesRegex(ValueError, "link/host.o"):
                check_kit(kit)


if __name__ == "__main__":
    unittest.main()
