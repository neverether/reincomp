"""Extract the UnityPy worker's common field names using the packaged interpreter."""
import hashlib
from importlib.resources import files
import json
from pathlib import Path
import sys

from UnityPy.helpers.Tpk import get_common_strings


if __name__ == '__main__':
    source = files('UnityPy.resources').joinpath('lzma.tpk').read_bytes()
    table = {'source': hashlib.sha256(source).hexdigest(), 'strings': get_common_strings()}
    Path(sys.argv[1]).write_text(json.dumps(table, separators=(',', ':')), encoding='utf-8')
