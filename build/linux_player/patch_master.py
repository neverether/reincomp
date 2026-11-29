"""Patch the original master data with this runtime's Bunker release.

    python3 -I run_pods.py patch_master.py ORIGINAL PATCHED

Prints the fingerprint of the patched tables, which the launcher compares with
the one this runtime was released with (tools/update.json).
"""
import contextlib
from pathlib import Path
import runpy
import sys

HERE = Path(__file__).resolve().parent
PATCHER = HERE.parent / "pods/app/patcher"
sys.path[:0] = [str(HERE), str(PATCHER)]
source, dest = sys.argv[1:3]
sys.argv = [str(PATCHER / "patch_masterdata.py"), "--input", source, "--output", dest]
# The patch reports what it changed. Standard output is kept for the fingerprint.
with contextlib.redirect_stdout(sys.stderr):
    runpy.run_path(sys.argv[0], run_name="__main__")
from master_digest import table_digest
print(table_digest(Path(dest).read_bytes()))
