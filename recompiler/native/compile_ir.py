#!/usr/bin/env python3
"""Compile the shards emit-ir.mjs wrote to objects for another host.

    python recompiler/native/compile_ir.py --ir DIR --clang CLANG --out DIR [--target arm64ec-w64-windows-gnu] [--jobs N]

Each KEY.ll becomes KEY.o at the level in KEY.opt; -O2 is tried when the
compiler fails at -O1, as for the x86-64 shards. Finished objects are kept:
run again to resume. Prints the shards that needed the fallback or failed.
"""
import argparse, concurrent.futures, os, subprocess, sys
from pathlib import Path


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--ir', type=Path, required=True)
    ap.add_argument('--clang', required=True)
    ap.add_argument('--out', type=Path, required=True)
    ap.add_argument('--target', default='arm64ec-w64-windows-gnu')
    ap.add_argument('--jobs', type=int, default=os.cpu_count() or 4)
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    keys = (a.ir / 'order.txt').read_text().split()

    def compile_one(key):
        obj = a.out / (key + '.o')
        if obj.exists():
            return key, 'kept', ''
        level = (a.ir / (key + '.opt')).read_text().strip()
        pending = obj.with_suffix('.o.tmp')
        for attempt in dict.fromkeys((level, '-O2')):
            # An AArch64 host has fused multiply-add: keep the guest's separate operations.
            r = subprocess.run([a.clang, '-target', a.target, '-ffp-contract=off', attempt, '-Wno-override-module',
                                '-c', str(a.ir / (key + '.ll')), '-o', str(pending)], capture_output=True, text=True)
            if not r.returncode:
                pending.replace(obj)
                return key, 'compiled' if attempt == level else 'fallback', ''
        return key, 'failed', r.stderr[-2000:]

    counts = {}
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for done, (key, state, errors) in enumerate(pool.map(compile_one, keys), 1):
            counts[state] = counts.get(state, 0) + 1
            if state in ('fallback', 'failed'):
                print(f'{state}: {key}\n{errors}', flush=True)
            if done % 250 == 0:
                print(f'{done} of {len(keys)}', flush=True)
    print(' '.join(f'{n} {state}' for state, n in sorted(counts.items())))
    sys.exit(1 if counts.get('failed') else 0)


if __name__ == '__main__':
    main()
