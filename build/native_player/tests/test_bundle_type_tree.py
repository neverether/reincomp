import json
import subprocess
import sys
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from desktop_bundles import WorkerTypeTreeNode, worker_common_strings
from UnityPy.helpers.Tpk import get_common_strings
from UnityPy.helpers.TypeTreeNode import TypeTreeNode
from UnityPy.helpers.UnityVersion import UnityVersion
from UnityPy.streams import EndianBinaryReader, EndianBinaryWriter


class BundleTypeTreeTest(unittest.TestCase):
    def test_packaged_field_names_match_the_installed_type_database(self):
        with TemporaryDirectory() as temp:
            path = Path(temp) / 'names.json'
            self.assertIs(worker_common_strings(path), get_common_strings)
            generator = Path(__file__).resolve().parents[1] / 'prepare-common-strings.py'
            subprocess.run([sys.executable, '-B', generator, path], check=True)
            lookup = worker_common_strings(path)
            self.assertIsNot(lookup, get_common_strings)
            self.assertEqual(lookup(), get_common_strings())
            version = UnityVersion.from_str('2019.4.29f1')
            self.assertIs(lookup(version), get_common_strings(version))
            data = json.loads(path.read_bytes())
            data['source'] = 'different package'
            path.write_text(json.dumps(data), encoding='utf-8')
            self.assertIs(worker_common_strings(path), get_common_strings)
            path.write_bytes(b'{')
            self.assertIs(worker_common_strings(path), get_common_strings)

    def blob(self, name, endian, version):
        root = TypeTreeNode(0, 'int', name, 4, 1, [], m_TypeFlags=0, m_Index=0,
                            m_MetaFlag=0, m_RefTypeHash=0)
        writer = EndianBinaryWriter(endian=endian)
        root.dump_blob(writer, version)
        return writer.bytes

    def test_read_adjacent_trees_and_preserve_reader_position(self):
        a = self.blob('first', '<', 21)
        b = self.blob('other', '<', 21)
        reader = EndianBinaryReader(a + b + a + b'tail', endian='<')
        first = WorkerTypeTreeNode.parse_blob(reader, 21)
        other = WorkerTypeTreeNode.parse_blob(reader, 21)
        self.assertEqual((first.m_Name, other.m_Name), ('first', 'other'))
        self.assertIs(first, WorkerTypeTreeNode.parse_blob(reader, 21))
        self.assertEqual(reader.read(4), b'tail')

    def test_other_encodings_use_original_reader(self):
        for endian, version in [('>', 21), ('<', 22)]:
            data = self.blob('other', endian, version)
            reader = EndianBinaryReader(2 * data, endian=endian)
            a = WorkerTypeTreeNode.parse_blob(reader, version)
            b = WorkerTypeTreeNode.parse_blob(reader, version)
            self.assertIsNot(a, b)
            self.assertEqual(a.m_Name, b.m_Name)
            self.assertEqual(reader.Position, 2 * len(data))

    def test_cached_schema_writes_match_stock_at_each_destination(self):
        data = self.blob('custom-name', '<', 21)
        root = WorkerTypeTreeNode.parse_blob(EndianBinaryReader(data, endian='<'), 21)
        for endian, version in [('<', 21), ('>', 21), ('<', 19), ('<', 21)]:
            writer = EndianBinaryWriter(endian=endian)
            writer.write(b'prefix')
            root.dump_blob(writer, version)
            writer.write(b'tail')
            self.assertEqual(writer.bytes, b'prefix' + self.blob('custom-name', endian, version) + b'tail')
