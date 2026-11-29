"""Run a packaged script with Pod Programs and its packages on the path.

    python3 -I run_pods.py SCRIPT [ARGUMENTS]

The runtime's Python is the converter's too, so the pages and their packages
stay in pods/ and only these scripts see them.
"""
from pathlib import Path
import runpy
import sys

PODS = Path(__file__).resolve().parents[1] / "pods"
sys.path[:0] = [str(PODS / "app"), str(PODS / "packages")]
del sys.argv[0]
runpy.run_path(sys.argv[0], run_name="__main__")
