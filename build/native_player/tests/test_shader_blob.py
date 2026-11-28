from collections import OrderedDict
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from desktop_bundles import convert_shader_object
from desktop_shader import ShaderWriter, save_shader
from UnityPy.helpers.TypeTreeHelper import write_typetree
from UnityPy.helpers.TypeTreeNode import TypeTreeNode
from UnityPy.streams import EndianBinaryWriter


def shader_tree(array_flag, element_type='UInt8'):
    def node(kind, name, children=(), flags=0):
        return TypeTreeNode(0, kind, name, -1, 1, list(children), m_MetaFlag=flags)

    array = node('Array', 'Array', [node('int', 'size'), node(element_type, 'data')], array_flag)
    return node('Shader', 'Base', [node('vector', 'compressedBlob', [array]), node('int', 'tail')])


def encoded(shader, tree):
    writer = EndianBinaryWriter(endian='<')
    write_typetree(shader, tree, writer)
    return writer.bytes


class ShaderBlobTest(unittest.TestCase):
    def test_byte_vector_matches_stock_with_and_without_padding(self):
        for flag in [0, 0x4000]:
            root = shader_tree(flag)
            for size in range(9):
                with self.subTest(flag=flag, size=size):
                    reader = Mock(serialized_type=SimpleNamespace(node=root))
                    shader = SimpleNamespace(object_reader=reader, compressedBlob=bytes(range(size)), tail=987654321)
                    expected = encoded(shader, root)
                    save_shader(shader)
                    actual_tree = reader.save_typetree.call_args.kwargs['nodes']
                    self.assertEqual(encoded(shader, actual_tree), expected)
                    self.assertEqual(root.m_Children[0].m_Type, 'vector')

    def test_shader_writer_preserves_seeks_alignment_and_endian(self):
        for endian in ('<', '>'):
            stock = EndianBinaryWriter(endian=endian)
            shader = ShaderWriter(endian=endian)
            for writer in (stock, shader):
                writer.write_int(42)
                writer.write_aligned_string('ab')
                writer.Position = 0
                writer.write_int(57)
                writer.Position = writer.Length
                writer.write_short(19)
                writer.align_stream(8)
            self.assertEqual(shader.Position, stock.Position)
            self.assertEqual(shader.bytes, stock.bytes)

    def test_unrecognized_array_keeps_stock_serializer(self):
        root = shader_tree(0x4000, 'UInt16')
        shader = Mock(object_reader=Mock(serialized_type=SimpleNamespace(node=root)))
        save_shader(shader)
        shader.save.assert_called_once_with()
        shader.object_reader.save_typetree.assert_not_called()

    def test_reuse_requires_matching_original_bytes_and_serialization(self):
        typ = SimpleNamespace(node=shader_tree(0), old_type_hash=b'a' * 16)
        asset = SimpleNamespace(_enable_type_tree=True, unity_version='2019.4',
                                header=SimpleNamespace(version=21, endian='<'))
        cache = OrderedDict()

        def convert(raw):
            obj = Mock(assets_file=asset, serialized_type=typ, byte_size=len(raw))
            obj.read.return_value.platforms = [9]
            obj.get_raw_data.return_value = raw
            obj.data = b'converted' + raw
            convert_shader_object(obj, cache)
            return obj

        with patch('desktop_bundles.convert_shader') as converter:
            convert(b'first')
            duplicate = convert(b'first')
            duplicate.read.assert_not_called()
            duplicate.set_raw_data.assert_called_once_with(b'convertedfirst')
            convert(b'second')
            typ.old_type_hash = b'b' * 16
            convert(b'first')
            self.assertEqual(converter.call_count, 3)
            for i in range(16):
                convert(bytes([i]))
            self.assertEqual(len(cache), 16)
            convert(b'first').read.assert_called_once()
            asset._enable_type_tree = False
            convert(b'first').read.assert_called_once()
            self.assertEqual(len(cache), 16)
