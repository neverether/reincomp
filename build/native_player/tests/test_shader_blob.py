import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from desktop_shader import save_shader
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

    def test_unrecognized_array_keeps_stock_serializer(self):
        root = shader_tree(0x4000, 'UInt16')
        shader = Mock(object_reader=Mock(serialized_type=SimpleNamespace(node=root)))
        save_shader(shader)
        shader.save.assert_called_once_with()
        shader.object_reader.save_typetree.assert_not_called()
