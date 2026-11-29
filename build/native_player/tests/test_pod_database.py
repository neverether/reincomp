import os
from contextlib import closing
from pathlib import Path
import sqlite3
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from pod_database import database_uri


class DatabasePathTest(unittest.TestCase):
    def test_literal_filename_and_read_only_mode(self):
        with TemporaryDirectory() as directory:
            path = Path(directory, 'Episode #7 %23 月.db')
            with closing(sqlite3.connect(path)) as original, original:
                original.execute('create table progress(scene integer)')
                original.execute('insert into progress values (89)')

            with closing(sqlite3.connect(database_uri(path, 'mode=ro'), uri=True)) as reader:
                self.assertEqual(reader.execute('select scene from progress').fetchone(), (89,))
                with self.assertRaises(sqlite3.OperationalError):
                    reader.execute('update progress set scene=90')

            missing = path.with_name('Missing #8.db')
            with self.assertRaises(sqlite3.OperationalError):
                sqlite3.connect(database_uri(missing, 'mode=ro'), uri=True)
            self.assertEqual(list(Path(directory).iterdir()), [path])

    @unittest.skipUnless(os.name == 'nt', 'Windows share path')
    def test_unc_server_is_part_of_the_sqlite_path(self):
        self.assertEqual(database_uri(r'\\host\save folder\月 #7.db', 'mode=ro'),
                         'file:////host/save%20folder/%E6%9C%88%20%237.db?mode=ro')


if __name__ == '__main__':
    unittest.main()
