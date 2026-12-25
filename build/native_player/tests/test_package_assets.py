import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import package_assets


class PackageAssetsTest(unittest.TestCase):
    def test_split_asset_keeps_original_and_changes_only_the_desktop_target(self):
        raw = bytes(8) + b'\0\0\0\x15' + bytes(8) + b'2019.4.29f1\0\r\0\0\0payload'
        for linux, platform in [(False, 19), (True, 24)]:
            with self.subTest(linux=linux), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                apk = root/'game.apk'
                with ZipFile(apk, 'w') as z:
                    z.writestr('assets/bin/Data/level.split1', raw[24:])
                    z.writestr('assets/bin/Data/level.split0', raw[:24])
                    z.writestr('assets/bin/Data/Managed/Metadata/global-metadata.dat', b'original')
                events = []
                with patch.object(package_assets.UnityPy, 'load') as load:
                    load.return_value.file = SimpleNamespace(objects={})
                    package_assets.stage(apk, root, b'patched', linux=linux,
                                         progress=lambda step, value: events.append((step, value)))
                    load.assert_called_once_with(raw)
                data = root/('Reincarnation_Data' if linux else 'game/WindowsPlayer_Data')
                self.assertEqual((data/'level').read_bytes(), raw[:32] + bytes([platform]) + raw[33:])
                self.assertEqual((data/'Managed/Metadata/global-metadata.dat').read_bytes(), b'patched')
                self.assertEqual((root/'data/apk-assets/bin/Data/level.split0').read_bytes(), raw[:24])
                for step in ('extract', 'convert'):
                    values = [value for phase, value in events if phase == step]
                    self.assertEqual(values, sorted(set(values)))
                    self.assertEqual((values[0], values[-1]), (0, 100))

    def test_windows_player_works_on_jobs_with_two_threads(self):
        for linux, expected in [(False, b'buildDate=1\njob-worker-count=2\n'), (True, b'buildDate=1')]:
            with self.subTest(linux=linux), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                apk = root/'game.apk'
                with ZipFile(apk, 'w') as z:
                    z.writestr('assets/bin/Data/boot.config', b'buildDate=1')
                    z.writestr('assets/bin/Data/Managed/Metadata/global-metadata.dat', b'original')
                package_assets.stage(apk, root, b'patched', linux=linux)
                data = root/('Reincarnation_Data' if linux else 'game/WindowsPlayer_Data')
                self.assertEqual((data/'boot.config').read_bytes(), expected)
                self.assertEqual((root/'data/apk-assets/bin/Data/boot.config').read_bytes(), b'buildDate=1')

    def test_missing_split_piece_is_rejected(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            apk = root/'game.apk'
            with ZipFile(apk, 'w') as z:
                z.writestr('assets/bin/Data/level.split0', b'a')
                z.writestr('assets/bin/Data/level.split2', b'c')
            with self.assertRaisesRegex(ValueError, 'Incomplete split file'):
                package_assets.stage(apk, root, b'patched')
