"""Compile the sharpening shader of fsr31-sharpen.h to fsr31-sharpen.spv.h.

The player's builds have no shader compiler, so the SPIR-V is kept beside its
source. Run this after changing sharpenShader; --check (a test) fails when
the header no longer matches the source. Needs glslangValidator (Vulkan SDK
or the glslang package).

    python build/native_player/sharpen_shader.py [--check]
"""
import argparse
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SOURCE = Path(__file__).resolve().parent
HEADER = SOURCE/'fsr31-sharpen.h'
OUTPUT = SOURCE/'fsr31-sharpen.spv.h'


def shader():
    match = re.search(r'sharpenShader = R"\((.*?)\)";', HEADER.read_text(), re.S)
    if not match:
        sys.exit('sharpenShader not found in fsr31-sharpen.h')
    return match.group(1)


def compile_spirv(code):
    compiler = shutil.which('glslangValidator')
    if not compiler:
        sys.exit('glslangValidator is not on PATH')
    with tempfile.TemporaryDirectory() as work:
        comp, spv = Path(work)/'sharpen.comp', Path(work)/'sharpen.spv'
        comp.write_text(code)
        run = subprocess.run([compiler, '-V', '--target-env', 'vulkan1.0', '-o', spv, comp], capture_output=True, text=True)
        if run.returncode:
            sys.exit(run.stdout + run.stderr)
        data = spv.read_bytes()
    words = struct.unpack(f'<{len(data)//4}I', data)
    # The generator word names the compiler's version: leave it out, so any
    # glslang gives the same header.
    words = words[:2] + (0,) + words[3:]
    lines = [', '.join(f'0x{w:08x}' for w in words[i:i+8]) for i in range(0, len(words), 8)]
    return ('// Made by sharpen_shader.py from sharpenShader in fsr31-sharpen.h: do not edit.\n'
            '#pragma once\n#include <cstdint>\n\nnamespace fsr31 {\n'
            'constexpr uint32_t sharpenSpirv[] = {\n    ' + ',\n    '.join(lines) + ',\n};\n}\n')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--check', action='store_true', help='fail if fsr31-sharpen.spv.h is out of date')
    a = ap.parse_args()
    header = compile_spirv(shader())
    if a.check:
        if not OUTPUT.is_file() or OUTPUT.read_text() != header:
            sys.exit('fsr31-sharpen.spv.h does not match sharpenShader: run build/native_player/sharpen_shader.py')
        print('fsr31-sharpen.spv.h matches sharpenShader')
        return
    OUTPUT.write_text(header)
    print(OUTPUT)


if __name__ == '__main__':
    main()
