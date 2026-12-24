#!/usr/bin/env python3
"""Check that tune.cpp's shards behave exactly like the ordinary ones.

    python3 recompiler/native/tests/compare_shards.py --tools TOOLS --llvm LLVM --program PROGRAM SHARD.bc...

Compiles each lifted shard twice for this Linux machine, as the release does
and with tune, and runs every function of both from the same random states
(compare-shards.cpp). PROGRAM is the summary tune.mjs keeps beside its shards.
TOOLS holds poll and tune, LLVM is the LLVM 18 prefix they were built with.
Run it on some shards of a build after a change to tune.cpp or registers.h.
test_tune.py uses it for code that contains nothing of a game.
"""
import argparse
import concurrent.futures
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
POLL = ['--speed', '--inline-poll=teb', '--direct-calls']
# Set bits send a target through the runtime, as if Bunker replaced that function.
DATA = '''.data
.balign 16
.hidden __bunker_exec_tls_offset
.globl __bunker_exec_tls_offset
__bunker_exec_tls_offset: .quad 0x100
.hidden __bunker_poll_tls_offset
.globl __bunker_poll_tls_offset
__bunker_poll_tls_offset: .quad 0x108
.hidden __bunker_guest_override_filter
.globl __bunker_guest_override_filter
__bunker_guest_override_filter: .fill 1024, 8, 0x0100000000020000
.hidden __bunker_trace_anchor
.globl __bunker_trace_anchor
__bunker_trace_anchor:
.globl test_anchor
test_anchor: .quad 0
.text
.globl test_trampoline
.type test_trampoline, @function
test_trampoline: jmp test_indirect@PLT
'''


class Comparison:
    def __init__(self, llvm, tools, work, cxx=None):
        self.llvm, self.tools, self.work = Path(llvm), Path(tools), Path(work)
        self.cxx = cxx or os.environ.get('CXX', 'c++')
        self.runner = self.work / 'compare-shards'
        # registers.h includes LLVM's headers, but nothing the test uses of it needs the library.
        self.run([self.cxx, '-std=c++20', '-O2', '-rdynamic', '-DLLVM_DISABLE_ABI_BREAKING_CHECKS_ENFORCING=1',
                  '-isystem', self.llvm / 'include', HERE / 'compare-shards.cpp', '-ldl', '-o', self.runner])
        self.runtime = set(re.findall(r' T (test_\w+)$', self.run([self.llvm / 'bin/llvm-nm', '--defined-only', self.runner]), re.M))

    @staticmethod
    def run(command, **options):
        result = subprocess.run([str(c) for c in command], capture_output=True, text=True, **options)
        if result.returncode:
            raise RuntimeError(f'{command[0]} failed ({result.returncode})\n{(result.stdout + result.stderr)[-4000:]}')
        return result.stdout

    def library(self, obj):
        """Link one object with stubs that lead to the test's own runtime functions, or to an end of the run."""
        lines = [DATA]
        for symbol in re.findall(r'\bU (\S+)$', self.run([self.llvm / 'bin/llvm-nm', '-u', obj]), re.M):
            if symbol in DATA or symbol == '_GLOBAL_OFFSET_TABLE_' or re.match(r'mem|floor|ceil|trunc|round|rint|nearby|sqrt|fm', symbol):
                continue
            target = re.sub(r'^__(bunker_guest|remill)_', 'test_', symbol)
            if target not in self.runtime:
                target = 'test_other_shard' if symbol.startswith('sub_') else 'test_unsupported'
            lines.append(f'.globl {symbol}\n.type {symbol}, @function\n{symbol}: jmp {target}@PLT\n')
        lines.append('.section .note.GNU-stack,"",@progbits\n')
        stubs = obj.with_suffix('.s')
        stubs.write_text(''.join(lines))
        self.run([self.cxx, '-shared', '-Wl,-Bsymbolic', '-o', obj.with_suffix('.so'), obj, stubs, '-lm'])
        return obj.with_suffix('.so')

    def ordinary(self, lifted, work):
        """coff.cpp's compile, for Linux, with the limit tune.cpp raises."""
        ir, optimized, obj = work / 'ordinary.ll', work / 'ordinary.bc', work / 'ordinary.o'
        self.run([self.tools / 'poll', *POLL, lifted, ir])
        self.run([self.llvm / 'bin/opt', '-O1', '-mtriple=x86_64-unknown-linux-gnu', ir, '-o', optimized])
        self.run([self.llvm / 'bin/llc', '-O1', '-cgpp-huge-func=4294967295', '-mtriple=x86_64-unknown-linux-gnu',
                  '-relocation-model=pic', '-filetype=obj', optimized, '-o', obj])
        return self.library(obj)

    def tuned(self, lifted, program, work, *options):
        ir, obj = work / 'tuned.ll', work / 'tuned.o'
        self.run([self.tools / 'poll', *POLL, '--inline-stores', lifted, ir])
        log = self.run([self.tools / 'tune', '--triple=x86_64-unknown-linux-gnu', f'--program={program}', *options, ir, obj])
        return self.library(obj), log

    def compare(self, lifted, program, seeds=4, compiled_with=None, options=()):
        """Returns whether both builds do the same, and what the runner printed."""
        with tempfile.TemporaryDirectory(dir=self.work) as folder:
            work = Path(folder)
            ordinary = self.ordinary(lifted, work)
            tuned, log = self.tuned(lifted, compiled_with or program, work, *options)
            names = re.findall(r' T sub_([0-9a-f]+)$', self.run([self.llvm / 'bin/llvm-nm', '--defined-only', work / 'ordinary.o']), re.M)
            functions = work / 'functions'
            functions.write_text('\n'.join(names) + '\n')
            result = subprocess.run([self.runner, ordinary, tuned, program, functions, str(seeds)], capture_output=True, text=True, timeout=600)
            if result.returncode not in (0, 1):
                raise RuntimeError(f'compare-shards failed ({result.returncode})\n{(result.stdout + result.stderr)[-4000:]}')
            return result.returncode == 0, log + result.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--tools', type=Path, required=True)
    parser.add_argument('--llvm', type=Path, required=True)
    parser.add_argument('--program', type=Path, required=True)
    parser.add_argument('--compiled-with', type=Path, help='another summary for tune, to see a wrong one noticed')
    parser.add_argument('--seeds', type=int, default=4)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('shards', type=Path, nargs='+')
    a = parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        comparison = Comparison(a.llvm, a.tools, work)
        with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
            results = pool.map(lambda shard: (shard, *comparison.compare(shard, a.program, a.seeds, a.compiled_with)), a.shards)
            different = 0
            for shard, same, log in results:
                different += not same
                print(f'{shard.stem}: {"same" if same else "DIFFERENT"}\n  ' + log.strip().replace('\n', '\n  '), flush=True)
    print(f'{len(a.shards)} shards, {different} different')
    sys.exit(1 if different else 0)


if __name__ == '__main__':
    main()
