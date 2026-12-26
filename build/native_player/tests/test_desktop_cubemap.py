import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from desktop_bundles import convert_texture
from UnityPy.export.Texture2DConverter import parse_image_data


class CubemapTest(unittest.TestCase):
    def test_parallel_decoder_matches_serial_on_large_and_small_mips(self):
        width, height, block = 193, 195, 6
        reader = SimpleNamespace(type=SimpleNamespace(name='Texture2D'), platform=13,
                                 version=(2019, 4, 29, 1))
        source, expected = [], []
        for mip in range(4):
            w, h = width >> mip, height >> mip
            count = ((w + block - 1) // block) * ((h + block - 1) // block)
            data = b''.join(bytes.fromhex('fc fd ff ff ff ff ff ff') +
                            struct.pack('<4H', i % 65536, (i * 97) % 65536, 32768, (i * 71) % 65536)
                            for i in range(count))
            source.append(data)
            expected.append(parse_image_data(data, w, h, 56, reader.version, reader.platform,
                                             flip=False).tobytes())
        texture = SimpleNamespace(object_reader=reader, m_Name='large', m_TextureFormat=56,
                                  m_TextureDimension=2, m_ImageCount=1, m_Width=width, m_Height=height,
                                  m_MipCount=4, m_StreamData=None, get_image_data=lambda: b''.join(source),
                                  save=lambda: None)
        with patch('desktop_bundles.CONVERSION_THREADS', 4):
            self.assertTrue(convert_texture(texture))
        self.assertEqual(texture.image_data, b''.join(expected))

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

    @staticmethod
    def solid(width, height, mips, rgba, faces=1, kind='Texture2D'):
        # An ASTC LDR void-extent block stores a single 16-bit RGBA color.
        block = bytes.fromhex('fc fd ff ff ff ff ff ff') + struct.pack('<4H', *(c * 257 for c in rgba))
        data = b''.join(block * (((max(1, width >> mip) + 3) // 4) * ((max(1, height >> mip) + 3) // 4))
                        for mip in range(mips)) * faces
        reader = SimpleNamespace(type=SimpleNamespace(name=kind), version=(2019, 4, 29, 1), platform=13)
        return SimpleNamespace(object_reader=reader, m_Name='solid', m_TextureFormat=54, m_TextureDimension=2,
                               m_ImageCount=faces, m_Width=width, m_Height=height, m_MipCount=mips,
                               m_PlatformBlob=None, m_StreamData=None, get_image_data=lambda: data,
                               save=lambda: None)

    def test_block_compression_follows_alpha_and_pads_small_mips(self):
        from texture2ddecoder import decode_bc1, decode_bc3
        # 12x8 has the levels 12x8, 6x4, 3x2 and 1x1: 6, 2, 1 and 1 blocks.
        for rgba, fmt, size, decode in (((200, 40, 16, 255), 10, 8, decode_bc1), ((200, 40, 16, 96), 12, 16, decode_bc3)):
            with self.subTest(fmt=fmt):
                texture = self.solid(12, 8, 4, rgba)
                self.assertTrue(convert_texture(texture, True))
                self.assertEqual(texture.m_TextureFormat, fmt)
                self.assertEqual(len(texture.image_data), (6 + 2 + 1 + 1) * size)
                self.assertEqual(texture.m_CompleteImageSize, len(texture.image_data))
                blue, green, red, alpha = decode(texture.image_data[:6 * size], 12, 8)[:4]
                self.assertEqual(alpha, rgba[3])
                for got, expected in zip((red, green, blue), rgba):
                    self.assertLessEqual(abs(got - expected), 8)
                # The padded part of the last level repeats its only pixel.
                last = decode(texture.image_data[-size:], 4, 4)
                self.assertEqual(last, last[:4] * 16)

    def test_block_compression_keeps_each_cubemap_face(self):
        texture = self.solid(8, 8, 2, (10, 20, 30, 255), faces=6, kind='Cubemap')
        self.assertTrue(convert_texture(texture, True))
        self.assertEqual(texture.m_TextureFormat, 10)
        self.assertEqual(texture.m_CompleteImageSize, (4 + 1) * 8)
        self.assertEqual(len(texture.image_data), 6 * (4 + 1) * 8)

    def test_textures_without_mips_or_whole_blocks_stay_rgba32(self):
        for width, height, mips in ((8, 8, 1), (10, 8, 3), (8, 6, 3)):
            with self.subTest(size=(width, height, mips)):
                texture = self.solid(width, height, mips, (1, 2, 3, 255))
                self.assertTrue(convert_texture(texture, True))
                self.assertEqual(texture.m_TextureFormat, 4)
                self.assertEqual(len(texture.image_data),
                                 sum(max(1, width >> m) * max(1, height >> m) * 4 for m in range(mips)))


if __name__ == '__main__':
    unittest.main()
