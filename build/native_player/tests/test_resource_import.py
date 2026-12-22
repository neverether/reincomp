"""Check the desktop link verifier against a prepared Bunker checkout."""
import os
from pathlib import Path
import unittest


class ResourceImport(unittest.TestCase):
    @unittest.skipUnless(os.environ.get("BUNKER_CHECKOUT"), "set BUNKER_CHECKOUT to a prepared checkout")
    def test_checked_import_keeps_the_original_guard(self):
        mobile = Path(os.environ["BUNKER_CHECKOUT"]) / "server/mobile"
        archive = mobile / "archive.go"
        patched = archive.read_text(encoding="utf-8")
        self.assertTrue((mobile / "resource_workers.go").is_file())
        self.assertIn("entry.open", patched)
        # archive/zip validates CRC at EOF. Read errors, flush failures and
        # incompatible platform data must all stop the completion callback.
        callback = patched.index("w.checked(rel, written, crc)")
        for guard in ("if readErr != nil", "if e = out.Close()", "if err := checkPlatform(target, written)", "if w.checked != nil && crc != 0"):
            self.assertLess(patched.index(guard), callback)
        self.assertEqual(patched.count("func ImportLinkChecked("), 1)
        self.assertIn("return ImportLinkChecked(link, stage, freeBytes, nil)", patched)
        checked = patched.split("func ImportLinkChecked(", 1)[1].split("\n}", 1)[0]
        self.assertIn("checked: checked", checked)
        self.assertLess(checked.index("importRunning.Store(true)"), checked.index("defer importRunning.Store(false)"))
        self.assertLess(checked.index("defer importRunning.Store(false)"), checked.index("extractArchive("))
