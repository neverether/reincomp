"""Exercise cache seeding with a real Octo-shaped catalog and filesystem links."""
import contextlib
import errno
import os
import hashlib
import io
import shutil
import stat
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "build/native_player"))
import octo_cache
from octo_cache import seed


def field(number, value):
    assert len(value) < 128
    return bytes((number << 3 | 2, len(value))) + value


class OctoCacheTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        self.assets, self.data = root / "assets", root / "data"
        self.revision = self.assets / "assets/revisions/0"
        self.cache = self.data / "storage/files/octo"
        self.catalog = self.revision / "list.bin"
        self.revision.mkdir(parents=True)
        self.catalog.touch()

    def entry(self, kind, key, name, payload):
        md5 = hashlib.md5(payload).hexdigest()
        row = field(3, name.encode()) + field(10, md5.encode()) + field(11, key.encode())
        with self.catalog.open("ab") as f:
            f.write(field(kind, row))
        raw = (("A" if kind == 2 else "R") + key).encode().hex().upper()
        return self.cache / "v1/301" / raw[-1] / raw / (md5 + (".mp4" if name.endswith(".mp4") else ""))

    def test_fresh_upgrade_and_repeat(self):
        for kind, key, name, path in [(2, "hqA3", "ui)title", "assetbundle/ui/title.assetbundle"),
                                      (4, "vF71", "movie.mp4", "resources/movie.mp4")]:
            payload = key.encode()
            dest = self.entry(kind, key, name, payload)
            source = self.revision / path
            source.parent.mkdir(parents=True)
            source.write_bytes(payload)
            if kind == 2:
                dest.parent.mkdir(parents=True)
                dest.write_bytes(payload)
            seed(self.data, self.assets)
            self.assertTrue(dest.samefile(source))
            self.assertEqual((dest.parent / ".meta").stat().st_size, 8)
            seed(self.data, self.assets)
            self.assertTrue(dest.samefile(source))

    def test_indexing_a_new_install_does_not_touch_bundle_payloads(self):
        dest = self.entry(2, "hqA3", "ui)title", b"original")
        dest.parent.parent.mkdir(parents=True)
        pending = self.data / (octo_cache.INDEX + ".tmp")
        pending.write_bytes(b"interrupted")
        with patch("octo_cache.digest", side_effect=AssertionError("read a payload")):
            self.assertTrue(octo_cache.prepare_index(self.data, self.assets))
        self.assertFalse(dest.parent.exists())
        self.assertFalse(pending.exists())
        index = self.data / octo_cache.INDEX
        first = index.read_bytes()
        self.assertIn(f"{dest.parent.name}\t{dest.name}\tbase\tassetbundle/ui/title.assetbundle\n".encode(), first)
        with patch("octo_cache.catalog_entries", side_effect=AssertionError("parsed an unchanged catalog")):
            self.assertTrue(octo_cache.prepare_index(self.data, self.assets))
        self.entry(4, "new", "cutscene.mp4", b"movie")
        self.assertTrue(octo_cache.prepare_index(self.data, self.assets))
        self.assertNotEqual(index.read_bytes(), first)

    def test_existing_cache_starts_before_catalog_parse_and_preserves_private_files(self):
        dest = self.entry(2, "hqA3", "ui)title", b"original")
        dest.parent.mkdir(parents=True)
        dest.write_bytes(b"private")
        before = dest.stat()
        receipt = self.data / octo_cache.RECEIPT
        receipt.write_bytes(b"old receipt")
        index = self.data / octo_cache.INDEX
        index.write_bytes(b"outdated")
        callback = []
        def available():
            self.assertEqual(index.read_bytes(), b"outdated")
            self.assertTrue(index.with_suffix(".tsv.checking").exists())
            callback.append(True)
        parse = octo_cache.catalog_entries
        def entries(raw):
            self.assertEqual(callback, [True])
            return parse(raw)
        with patch("octo_cache.catalog_entries", side_effect=entries), \
             patch("octo_cache.digest", side_effect=AssertionError("hashed cache")), \
             patch.object(Path, "iterdir", side_effect=AssertionError("walked cache")):
            self.assertTrue(octo_cache.prepare_index(self.data, self.assets, available))
        self.assertFalse(index.with_suffix(".tsv.checking").exists())
        self.assertTrue(os.path.samestat(before, dest.stat()))
        self.assertEqual(dest.read_bytes(), b"private")
        self.assertEqual(receipt.read_bytes(), b"old receipt")

    def test_unlinkable_import_and_unknown_cache_version_use_local_downloads(self):
        self.entry(2, "hqA3", "ui)title", b"original")
        def unexpected():
            self.fail("enabled cache sharing")
        with patch("os.link", side_effect=OSError(errno.EXDEV, "different volumes")):
            self.assertFalse(octo_cache.prepare_index(self.data, self.assets, unexpected))
        self.cache.mkdir(parents=True)
        (self.cache / "v").write_bytes(b"other version")
        self.assertFalse(octo_cache.prepare_index(self.data, self.assets, unexpected))
        self.assertFalse((self.data / octo_cache.INDEX).exists())

    def test_interrupted_refresh_retries_with_a_readonly_catalog(self):
        self.entry(4, "key", "tag.txt", b"original")
        self.catalog.chmod(stat.S_IREAD)
        self.addCleanup(self.catalog.chmod, stat.S_IREAD | stat.S_IWRITE)
        with patch("octo_cache.catalog_entries", side_effect=OSError("interrupted")), self.assertRaises(OSError):
            octo_cache.prepare_index(self.data, self.assets)
        index = self.data / octo_cache.INDEX
        self.assertFalse(index.exists())
        self.assertTrue(index.with_suffix(".tsv.checking").exists())
        self.assertTrue(octo_cache.prepare_index(self.data, self.assets))
        self.assertTrue(index.exists())
        self.assertFalse(index.with_suffix(".tsv.checking").exists())

    def test_wrong_content_and_unavailable_links(self):
        dest = self.entry(4, "x", "tag.txt", b"verified")
        source = self.revision / "resources/tag.txt"
        source.parent.mkdir()
        source.write_bytes(b"damaged!")
        seed(self.data, self.assets)
        self.assertFalse(dest.exists())
        with patch("os.link", side_effect=OSError(errno.EXDEV, "different volumes")):
            self.entry(4, "another", "tag.txt", b"damaged!")
            seed(self.data, self.assets)
        self.assertEqual(list(self.cache.rglob(".meta")), [])

    def test_preserves_private_cache_and_ignores_parent_paths(self):
        dest = self.entry(4, "x", "tag.txt", b"good")
        source = self.revision / "resources/tag.txt"
        source.parent.mkdir()
        source.write_bytes(b"good")
        dest.parent.mkdir(parents=True)
        dest.write_bytes(b"user")
        escaped = self.entry(4, "y", "..)tag.txt", b"good")
        (self.revision / "tag.txt").write_bytes(b"good")
        seed(self.data, self.assets)
        self.assertEqual(dest.read_bytes(), b"user")
        self.assertFalse(dest.samefile(source))
        self.assertFalse(escaped.exists())

    def linked(self, key="k", name="tag.txt"):
        dest = self.entry(4, key, name, b"good")
        source = self.revision / "resources" / name
        source.parent.mkdir(exist_ok=True)
        source.write_bytes(b"good")
        seed(self.data, self.assets)
        self.assertTrue(dest.samefile(source))
        return dest, source

    def test_finished_check_survives_the_game_clearing_its_cache_folder(self):
        dest, _ = self.linked()
        # Octo removes files it does not know from its own folders.
        for stray in self.cache.rglob("*"):
            if stray.is_file() and stray not in (dest, dest.parent / ".meta", self.cache / "v"):
                stray.unlink()
        self.assertEqual([p.name for p in self.cache.iterdir() if p.name not in ("v", "v1")], [])
        with patch("octo_cache.catalog_entries", side_effect=AssertionError("walked the library again")):
            seed(self.data, self.assets)

    def test_recreated_cache_is_linked_again(self):
        dest, source = self.linked()
        shutil.rmtree(self.cache)
        seed(self.data, self.assets)
        self.assertTrue(dest.samefile(source))

    def test_linked_entries_are_rechecked_without_hashing(self):
        self.linked()
        (self.data / octo_cache.RECEIPT).unlink()
        calls = []
        real = octo_cache.linked_entry
        with patch("octo_cache.digest", side_effect=AssertionError("hashed a linked file")), \
             patch("octo_cache.linked_entry", side_effect=lambda *a: calls.append(a) or real(*a)):
            seed(self.data, self.assets)
        self.assertEqual([real(*a) for a in calls], [True])
        self.assertTrue((self.data / octo_cache.RECEIPT).is_file())

    def test_missing_meta_is_restored(self):
        dest, _ = self.linked()
        (dest.parent / ".meta").unlink()
        (self.data / octo_cache.RECEIPT).unlink()
        seed(self.data, self.assets)
        self.assertEqual((dest.parent / ".meta").stat().st_size, 8)

    def test_leaves_no_work_folder_when_the_catalog_link_is_locked(self):
        real = os.unlink
        def locked(path, *args, **kwargs):
            if Path(path).parent.name.startswith(octo_cache.WORK) and Path(path).name == "0":
                raise PermissionError(13, "sharing violation")
            return real(path, *args, **kwargs)
        self.entry(4, "k", "tag.txt", b"good")
        with patch("os.unlink", side_effect=locked):
            seed(self.data, self.assets)
        seed(self.data, self.assets)
        self.assertEqual([p.name for p in self.cache.iterdir() if p.name.startswith(octo_cache.WORK)], [])

    def test_reports_progress_as_whole_percentages(self):
        for index in range(4):
            self.entry(4, f"k{index}", f"tag{index}.txt", b"good")
            source = self.revision / f"resources/tag{index}.txt"
            source.parent.mkdir(exist_ok=True)
            source.write_bytes(b"good")
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            seed(self.data, self.assets)
        lines = out.getvalue().splitlines()
        self.assertEqual([l for l in lines if l.startswith("progress ")],
                         ["progress 0", "progress 25", "progress 50", "progress 75", "progress 100"])
        self.assertEqual(lines[-1], "Linked 4 verified Octo files")


if __name__ == "__main__":
    unittest.main()
