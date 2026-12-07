"""The Linux lift applies Bunker's game-code fixes as the Windows build does.

Runs build_game_assembly.patch_bunker_library (bunker-library-patches.c with the
pinned Bunker modules, compiled for this host) on the Global libil2cpp.so and
checks every word of every module's table, and the Hidden Stories row, in the
library the Linux lift reads. On Linux with gcc:
    REINCOMP_TEST_IL2CPP=.../libil2cpp.so REINCOMP_TEST_BUNKER=<pinned Bunker checkout> \\
        python3 build/linux_player/tests/test_bunker_library_patches.py
"""
import os
from pathlib import Path
import re
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

TABLE = re.compile(r"\{0x([0-9A-Fa-f]+), 0x([0-9a-f]+)u, 0x([0-9a-f]+)u\}")


@unittest.skipUnless(os.environ.get("REINCOMP_TEST_IL2CPP") and os.environ.get("REINCOMP_TEST_BUNKER"),
                     "requires the Global libil2cpp.so and the pinned Bunker checkout")
class BunkerLibraryPatchesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from build_game_assembly import BUNKER_MODULES, patch_bunker_library
        cls.original = Path(os.environ["REINCOMP_TEST_IL2CPP"]).read_bytes()
        cls.mobile = Path(os.environ["REINCOMP_TEST_BUNKER"]) / "android/app/src/main/cpp"
        cls.modules = BUNKER_MODULES
        with tempfile.TemporaryDirectory() as work:
            cls.patched = patch_bunker_library(cls.original, os.environ["REINCOMP_TEST_BUNKER"], Path(work))

    def word(self, image, rva):
        return struct.unpack_from("<I", image, rva)[0]

    def sites(self, module):
        return [tuple(int(v, 16) for v in m) for m in TABLE.findall((self.mobile / (module + ".c")).read_text())]

    def test_every_module_word(self):
        counts = {}
        for module in self.modules:
            sites = self.sites(module)
            self.assertTrue(sites, module)
            counts[module] = len(sites)
            for rva, original, patched in sites:
                with self.subTest(module=module, rva=hex(rva)):
                    self.assertEqual(self.word(self.original, rva), original)
                    self.assertEqual(self.word(self.patched, rva), patched)
        # The text builder's 58 grows (64 words with the two reordered blocks).
        self.assertEqual(counts["text_buffer"], 64)

    def test_hidden_stories_row(self):
        # LibrarySecretReportPresenter.ChangeSelectSeason starts the new list at row zero: mov w2, wzr.
        self.assertEqual(self.word(self.original, 0x2dc6d50), 0x12800002)
        self.assertEqual(self.word(self.patched, 0x2dc6d50), 0x2a1f03e2)

    def test_nothing_else_changes(self):
        listed = {rva for module in self.modules for rva, _, _ in self.sites(module)} | {0x2dc6d50}
        changed = {at for page in range(0, len(self.original), 4096)
                   if self.original[page:page + 4096] != self.patched[page:page + 4096]
                   for at in range(page, min(page + 4096, len(self.original)), 4)
                   if self.original[at:at + 4] != self.patched[at:at + 4]}
        self.assertEqual(changed, listed)


if __name__ == "__main__":
    unittest.main()
