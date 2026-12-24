"""The list of the game's shaders that the launcher has built before a start (shader_library.py, launcher/shaders.go)."""
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest

SCRIPT = Path(__file__).resolve().parents[1]/"shader_library.py"
sys.path.insert(0, str(SCRIPT.parent))
try:
    import lz4.block
    import shader_library
except ImportError:
    shader_library = None

VERTEX = b"#version 300 es\n\nin highp vec4 in_POSITION0;\nin mediump vec2 in_TEXCOORD1;\nin highp vec2 in_TEXCOORD0;\nvoid main(){}\n"
FRAGMENT = b"#version 310 es\n\nlayout(location = 0) out vec4 color;\nvoid main(){color = vec4(%d);}\n"


def words(names):
    return struct.pack("<I", len(names)) + b"".join(
        struct.pack("<I", len(name)) + name.encode().ljust((len(name) + 3) // 4 * 4, b"\0") for name in names)


def record(number, options=(), own=(), vertex=VERTEX, geometry=b""):
    """One program as Unity 2019 stores it."""
    text = b"#ifdef VERTEX\n" + vertex + b"\n#endif\n#ifdef FRAGMENT\n" + FRAGMENT % number + b"\n#endif\n" + geometry
    return (shader_library.HEADER + struct.pack("<5I", 8, 0, 0, 0, 0) + words(options) + words(own) +
            struct.pack("<I", len(text)) + text + b"\0" * (-len(text) % 4))


def shader(name, *blocks, platform=9):
    packed = [lz4.block.compress(block, store_size=False) for block in blocks]
    return SimpleNamespace(
        m_ParsedForm=SimpleNamespace(m_Name=name), platforms=[4, platform],
        offsets=[[0], [sum(map(len, packed[:n])) for n in range(len(packed))]],
        compressedLengths=[[len(packed[0])], [*map(len, packed)]],
        decompressedLengths=[[len(blocks[0])], [*map(len, blocks)]], compressedBlob=b"".join(packed))


def numbers(*what):
    """Which records the game can use."""
    return [int(fragment.partition(b"vec4(")[2].partition(b")")[0]) for _, fragment in shader_library.shader_programs(shader(*what))]


@unittest.skipIf(shader_library is None, "needs UnityPy and lz4")
class ShaderPrograms(unittest.TestCase):
    def test_texts_are_those_the_player_hands_to_the_driver(self):
        for platform in (9, 15):
            (vertex, fragment), = shader_library.shader_programs(shader("Applibot/Particles/Standard", record(1), platform=platform))
            self.assertEqual(vertex, VERTEX.replace(b"#version 300 es", b"#version 450   ").rstrip())
            self.assertEqual(fragment, (FRAGMENT % 1).replace(b"#version 310 es", b"#version 450   ").rstrip())
        self.assertEqual(shader_library.attributes(vertex), b"in_POSITION0 in_TEXCOORD0 in_TEXCOORD1")
        self.assertEqual([*shader_library.shader_programs(shader("Applibot/Particles/Standard", record(1), platform=18))], [])
        geometry = record(2, geometry=b"#ifdef GEOMETRY\nvoid main(){}\n#endif\n")
        self.assertEqual(numbers("Applibot/Particles/Standard", record(1) + geometry + record(3)), [1, 3])

    def test_programs_the_game_never_uses_are_left_out(self):
        post = "Hidden/PostProcessing/Uber"
        # Each option belongs to the program behind it, also at the start of a block.
        first = record(1, ["BLOOM_LOW", "DISTORT", "STEREO_DOUBLEWIDE_TARGET"]) + record(2, ["BLOOM_LOW", "FINALPASS"])
        self.assertEqual(numbers(post, record(0, own=["CHROMATIC_ABERRATION"]) + record(3, ["CHROMATIC_ABERRATION_LOW"]), first), [3, 2])
        self.assertEqual(numbers("Applibot/UI/Glitch", record(1, ["DISTORT"])), [1])
        for name in ("Standard", "Legacy Shaders/VertexLit", "Hidden/Internal-DeferredShading"):
            self.assertEqual(numbers(name, record(1, ["LIGHTMAP_ON"]) + record(2, ["SHADOWS_DEPTH"]) + record(3)), [2], name)
        for name in ("Legacy Shaders/Particles/Alpha Blended", "Hidden/Internal-GUITexture", "Lightweight Render Pipeline/Dark/Lit"):
            self.assertEqual(numbers(name, record(1, ["_MAIN_LIGHT_SHADOWS"]) + record(2)), [1, 2], name)
        lights = (record(1, ["_MAIN_LIGHT_SHADOWS"]) + record(2, ["_MAIN_LIGHT_SHADOWS", "_MAIN_LIGHT_SHADOWS_CASCADE"]) +
                  record(3, ["_ADDITIONAL_LIGHTS_VERTEX"]) + record(4, ["_ADDITIONAL_LIGHTS"]))
        self.assertEqual(numbers("Lightweight Render Pipeline/Lit", lights), [2, 4])

    def test_library_file(self):
        with TemporaryDirectory() as temp:
            out = Path(temp)/"programs"
            shader_library.write_library([(VERTEX, b"first"), (VERTEX, b"second")], out)
            raw = out.read_bytes()
            self.assertEqual([*Path(temp).iterdir()], [out])
        attributes = b"in_POSITION0 in_TEXCOORD0 in_TEXCOORD1"
        self.assertEqual(raw[:8], b"RESHADE1")
        self.assertEqual(struct.unpack_from("<12I", raw, 8), (4, 2, len(VERTEX), 5, len(attributes), 6, 0, 1, 2, 0, 3, 2))
        self.assertEqual(raw[56:], VERTEX + b"first" + attributes + b"second")


@unittest.skipIf(shader_library is None, "needs UnityPy and lz4")
class Collecting(unittest.TestCase):
    """The program as the launcher runs it: its stdin stays open, and closing it stops the work."""

    def start(self, folder, names):
        (folder/"list").write_text("\n".join(names))
        process = subprocess.Popen([sys.executable, "-I", "-B", "-X", "utf8", SCRIPT, folder/"list", folder, folder, folder/"programs"],
                                   stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.addCleanup(process.stdout.close)
        self.addCleanup(process.kill)
        return process

    def test_missing_files_are_left_out(self):
        with TemporaryDirectory() as temp:
            process = self.start(Path(temp), ["player/sharedassets0.assets", "ui/missing.assetbundle"])
            process.wait(timeout=60)
            self.assertEqual(process.stdout.read().split("\n"), ["progress 50", "progress 100", "0 programs from 0 of 2 files", ""])
            self.assertEqual((process.returncode, (Path(temp)/"programs").read_bytes()), (0, b"RESHADE1" + bytes(8)))
            process.stdin.close()

    def test_closing_stdin_stops_the_work(self):
        with TemporaryDirectory() as temp:
            process = self.start(Path(temp), [f"ui/missing-{n}.assetbundle" for n in range(20000)])
            self.assertEqual(process.stdout.readline(), "progress 0\n")
            process.stdin.close()
            process.stdout.read()
            self.assertEqual(process.wait(timeout=60), 1)
            self.assertFalse((Path(temp)/"programs").exists())


if __name__ == "__main__":
    unittest.main()
