"""The program that has the graphics driver build the game's shaders before a start (shader-build.h).

    python test_shader_build.py --compiler g++

On Linux with a display it also runs the player's own program (shader-builder.cpp).
"""
import os
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import threading
import unittest

HERE = Path(__file__).resolve().parent
LINUX = sys.platform == "linux"
COMPILER = None


def library(rows):
    """The file of shader_library.py for programs given as (vertex, fragment, attribute names)."""
    texts = {}
    places = [texts.setdefault(text.encode(), len(texts)) for row in rows for text in row]
    numbers = [len(texts), len(rows), *map(len, texts), *places]
    return b"RESHADE1" + struct.pack(f"<{len(numbers)}I", *numbers) + b"".join(texts)


class ShaderBuild(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        cls.folder = Path(folder.name)
        cls.program = cls.compile(HERE/"shader-build.cpp", *([] if LINUX else ["-static"]))

    @classmethod
    def compile(cls, source, *options):
        out = cls.folder/(source.stem + ".exe")
        subprocess.run([COMPILER, "-std=c++17", "-O2", "-Wall", "-Wextra", source, "-o", out, "-pthread", *options], check=True)
        return out

    def start(self, data, *missing, command=None):
        (self.folder/"library").write_bytes(data)
        child = subprocess.Popen(command or [self.program, self.folder/"library", self.folder/"calls", *missing],
                                 text=True, bufsize=1, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                 env={**os.environ, "REINCOMP_BUILD_SHADERS": str(self.folder/"library")})
        # A program that hangs ends the test instead of holding it up.
        guard = threading.Timer(30, child.kill)
        guard.start()
        for done in (guard.cancel, child.stderr.close, child.stdout.close, child.stdin.close, child.wait, child.kill):
            self.addCleanup(done)
        return child

    def calls(self):
        return (self.folder/"calls").read_text().splitlines()

    def test_programs_reach_the_driver_as_the_engine_hands_them_over(self):
        rows = [(f"vertex{n}", f"fragment{n % 7}", "in_POSITION0 in_TEXCOORD0" if n % 2 else "") for n in range(100)]
        rows[90] = ("refuse", "fragment0", "")
        child = self.start(library(rows))
        self.assertEqual(child.stdout.readline(), "driver Vendor | Card | 4.5\n")
        self.assertRegex(child.stdout.readline(), r"^sample \d+ 100\n$")
        sample = self.calls()
        self.assertEqual(sample[0], "threads ffffffff")
        self.assertEqual(sample[-1], "finish, 0 left")
        self.assertEqual(len(sample), 66)
        child.stdin.write("build 40\n")
        *_, last = child.stdout
        self.assertEqual(last, "done 1\n")
        # It ends by itself. Its input is still open here, as it is in the launcher.
        self.assertEqual(child.wait(10), 0)
        built = self.calls()[len(sample):]
        self.assertEqual(built.pop(), "finish, 0 left")
        self.assertEqual([line.rpartition(" waiting=")[0] for line in built],
                         [f"V:{vertex} F:{fragment} " + ("0=in_POSITION0 1=in_TEXCOORD0 " if names else "") + "hint"
                          for vertex, fragment, names in rows[40:]])
        self.assertLessEqual({int(line.rpartition("=")[2]) for line in built}, set(range(1, 9)))

    def test_it_stops_when_its_input_closes(self):
        child = self.start(library([(f"slow{n}", "fragment", "") for n in range(2000)]))
        child.stdout.readline(), child.stdout.readline()
        child.stdin.write("build 0\n")
        first = child.stdout.readline()
        child.stdin.close()
        *_, last = child.stdout
        self.assertEqual(child.wait(10), 0)
        first, last = (int(line.removeprefix("built ")) for line in (first, last))
        self.assertLess(first, last)
        self.assertLess(last, 100)
        self.assertEqual(len([line for line in self.calls() if line.startswith("V:")]), 64 + last)

    def test_only_the_check_when_nothing_is_to_be_built(self):
        child = self.start(library([("vertex", "fragment", "")]))
        said, errors = child.communicate()
        self.assertRegex(said, r"^driver .*\nsample \d+ 1\n$")
        self.assertEqual((child.returncode, errors, len(self.calls())), (0, "", 3))

    def test_a_damaged_file_or_an_old_driver_is_refused(self):
        whole = library([("vertex", "fragment", "in_POSITION0")])
        self.assertEqual(whole[12:16], struct.pack("<I", 1))
        for damaged in (b"", whole[:-1], whole + b"x", whole[:20], b"x" + whole[1:], library([]),
                        whole[:28] + struct.pack("<I", 3) + whole[32:]):
            child = self.start(damaged)
            said, errors = child.communicate()
            self.assertEqual((child.returncode, said), (2, ""), damaged[:32])
            self.assertIn("missing or damaged", errors)
        child = self.start(whole, "glLinkProgram")
        said, errors = child.communicate()
        self.assertEqual((child.returncode, said), (3, ""))
        self.assertIn("lacks a function", errors)
        # Not every driver can be told how many threads to use.
        child = self.start(whole, "glMaxShaderCompilerThreadsARB")
        child.communicate()
        self.assertEqual((child.returncode, self.calls()[-1]), (0, "finish, 0 left"))

    @unittest.skipUnless(LINUX and os.environ.get("DISPLAY"), "needs Linux with a display")
    def test_the_linux_program_builds_with_a_real_driver(self):
        builder = self.compile(HERE.parents[1]/"linux_player/shader-builder.cpp", "-lGL", "-lX11")
        vertex = "#version 450\nin vec4 in_POSITION0;\nvoid main(){gl_Position = in_POSITION0;}\n"
        fragment = "#version 450\nlayout(location = 0) out vec4 color;\nvoid main(){color = vec4(%d);}\n"
        rows = [(vertex, fragment % n, "in_POSITION0") for n in range(20)] + [(vertex, "damaged", "in_POSITION0")]
        child = self.start(library(rows), command=[builder])
        self.assertRegex(child.stdout.readline(), r"^driver .+ \| .+ \| 4\.\d")
        self.assertRegex(child.stdout.readline(), r"^sample \d+ 21\n$")
        child.stdin.write("build 0\n")
        *_, last = child.stdout
        self.assertEqual(last, "done 1\n")
        self.assertEqual(child.wait(10), 0)


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] != "--compiler":
        raise SystemExit(__doc__)
    COMPILER = sys.argv[2]
    unittest.main(argv=sys.argv[:1])
