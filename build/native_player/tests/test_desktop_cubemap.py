import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from desktop_bundles import convert_texture


class CubemapTest(unittest.TestCase):
    def test_partial_astc_edge_blocks_keep_their_rows_and_alpha(self):
        colors = [(23, 117, 64, 219), (91, 17, 231, 89),
                  (147, 46, 11, 180), (207, 13, 168, 0)]
        blocks = b''.join(bytes.fromhex('fc fd ff ff ff ff ff ff') +
                          struct.pack('<4H', *(c * 257 for c in color)) for color in colors)
        reader = SimpleNamespace(type=SimpleNamespace(name='Texture2D'), platform=13)
        for fmt in range(48, 60):
            with self.subTest(fmt=fmt):
                block = (4, 5, 6, 8, 10, 12)[(fmt - 48) % 6]
                width, height = block + 3, block + 1
                texture = SimpleNamespace(object_reader=reader, m_Name='edge', m_TextureFormat=fmt,
                                          m_TextureDimension=2, m_ImageCount=1, m_Width=width,
                                          m_Height=height, m_MipCount=1, m_StreamData=None,
                                          get_image_data=lambda: blocks, save=lambda: None)
                self.assertTrue(convert_texture(texture))
                expected = b''.join(bytes(colors[(y // block) * 2 + x // block])
                                    for y in range(height) for x in range(width))
                self.assertEqual(texture.image_data, expected)
                self.assertEqual(texture.m_CompleteImageSize, width * height * 4)

    def test_preserve_each_face_and_mip(self):
        compressed = bytearray()
        expected = bytearray()
        for face in range(6):
            for mip, side in enumerate((5, 2, 1)):
                rgba = (20 + 30 * face, 80 * mip, 35, 171)
                # An ASTC LDR void-extent block stores a single 16-bit RGBA color.
                block = bytes.fromhex('fc fd ff ff ff ff ff ff') + struct.pack('<4H', *(c * 257 for c in rgba))
                compressed.extend(block * (((side + 3) // 4) ** 2))
                expected.extend(bytes(rgba) * side * side)

        reader = SimpleNamespace(type=SimpleNamespace(name='Cubemap'), version=(2019, 4, 29, 1), platform=13)
        texture = SimpleNamespace(object_reader=reader, m_Name='cube', m_TextureFormat=54, m_TextureDimension=2,
                                  m_ImageCount=6, m_Width=5, m_Height=5, m_MipCount=3, m_PlatformBlob=None,
                                  m_StreamData=SimpleNamespace(path='original', offset=128, size=len(compressed)),
                                  get_image_data=lambda: bytes(compressed), save=lambda: None)
        self.assertTrue(convert_texture(texture))
        self.assertEqual(texture.image_data, expected)
        self.assertEqual(texture.m_CompleteImageSize, len(expected) // 6)
        self.assertEqual(texture.m_TextureFormat, 4)
        self.assertEqual((texture.m_StreamData.path, texture.m_StreamData.offset, texture.m_StreamData.size),
                         ('', 0, 0))


if __name__ == '__main__':
    unittest.main()
