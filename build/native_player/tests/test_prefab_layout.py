import hashlib
import os
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import UnityPy
from desktop_bundles import GUARDIAN_SOLDIER_DIGEST, LINUX64, WINDOWS64, convert_bundle, converted_cache_key


class PrefabLayoutTest(unittest.TestCase):
    def test_previous_guardian_model_is_reconverted(self):
        for crc in ['00000000', '12345678']:
            key = f'{GUARDIAN_SOLDIER_DIGEST}-{crc}'
            self.assertEqual(converted_cache_key(key), key + '.layout1')

    @unittest.skipUnless(os.environ.get('REINCOMP_TEST_GUARDIAN_BUNDLE'), 'requires the original Guardian Soldier UnityFS')
    def test_preserve_guardian_serialized_layout(self):
        raw = Path(os.environ['REINCOMP_TEST_GUARDIAN_BUNDLE']).read_bytes()
        self.assertEqual(hashlib.sha256(raw).hexdigest(), GUARDIAN_SOLDIER_DIGEST)
        name, source = next(iter(UnityPy.load(raw).file.files.items()))
        header = 20 + len(source.unity_version.encode('ascii')) + 1
        before = source.reader.bytes
        self.assertEqual(before[header:header + 4], (13).to_bytes(4, 'little'))
        for target in (WINDOWS64, LINUX64):
            with self.subTest(target=target):
                asset = UnityPy.load(convert_bundle(raw, target=target)).file.files[name]
                self.assertEqual(asset._m_target_platform, target)
                self.assertEqual(asset.reader.bytes, before[:header] + target.to_bytes(4, 'little') + before[header + 4:])


if __name__ == '__main__':
    unittest.main()
