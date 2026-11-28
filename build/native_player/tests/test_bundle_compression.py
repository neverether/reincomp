import random
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import desktop_bundles as bundles


class BundleCompressionTest(unittest.TestCase):
    def test_parallel_groups_preserve_raw_blocks_and_partial_tail(self):
        flags = 0x42
        size = bundles.CompressionHelper.COMPRESSION_CHUNK_SIZE_MAP[flags & 0x3f]
        noise = random.Random(11).randbytes(size)
        data = (bytes(size) + noise) * 9
        with patch.object(bundles, 'CONVERSION_THREADS', 4):
            for payload in (data, data + noise[:131]):
                with self.subTest(length=len(payload)):
                    expected = bundles.unity_compress_blocks(payload, flags)
                    self.assertEqual(bundles.compress_bundle_blocks(payload, flags), expected)
                    self.assertEqual({block[2] for block in expected[1]}, {0x40, flags})
