#!/usr/bin/env python3
"""Tests for tune.cpp on a small ARM64 program of our own, tune-program.s.

    python3 recompiler/native/tests/test_tune.py --tools TOOLS --llvm LLVM --semantics DIR

On Linux x86-64. TOOLS is build_tools.py's folder, LLVM the LLVM 18 prefix it
was built with, DIR holds aarch64.bc (SITE/windows of a build). Each function
is lifted and compiled twice, as the browser does and with tune, and must do
the same from random starts (compare_shards.py).
"""
import argparse
from pathlib import Path
import random
import re
import shutil
import struct
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from compare_shards import Comparison, POLL  # noqa: E402

BASE = 0x10000000
TRIPLE = '--triple=x86_64-unknown-linux-gnu'
SEEDS = 40
# registers.h's numbers of the registers it can drop.
X9, X10, V16, CARRY = 7, 8, 18, 36


class TuneTest(unittest.TestCase):
    options = None

    @classmethod
    def setUpClass(cls):
        cls.work = Path(tempfile.mkdtemp())
        cls.addClassCleanup(shutil.rmtree, cls.work)
        cls.check = Comparison(cls.options.llvm, cls.options.tools, cls.work)
        cls.assemble()
        # Three shards, so that much of the program is in another one.
        names = list(cls.address)
        size = -(-len(names) // 3)
        cls.shards = [cls.lift(i, names[i * size:(i + 1) * size]) for i in range(3)]
        cls.program = cls.solve()

    @classmethod
    def run_tool(cls, name, *arguments):
        return cls.check.run([cls.options.tools / name, *arguments])

    @classmethod
    def assemble(cls):
        llvm = cls.options.llvm / 'bin'
        obj, cls.image = cls.work / 'program.o', cls.work / 'image'
        cls.check.run([llvm / 'llvm-mc', '-triple=aarch64', '-filetype=obj', HERE / 'tune-program.s', '-o', obj])
        cls.check.run([llvm / 'llvm-objcopy', '-O', 'binary', '--only-section=.text', obj, cls.image])
        symbols = re.findall(r'^([0-9a-f]+) t (\w+)$', cls.check.run([llvm / 'llvm-nm', '-n', obj]), re.M)
        cls.address = {name: BASE + int(at, 16) for at, name in symbols}
        cls.heads = cls.work / 'heads.u32'
        cls.heads.write_bytes(struct.pack(f'<{len(symbols)}I', *cls.address.values()))

    @classmethod
    def lift(cls, index, names):
        shard = cls.work / f'shard{index}.bc'
        entries = shard.with_suffix('.entries')
        entries.write_text(''.join(f'{cls.address[name]:#x}\n' for name in names))
        cls.run_tool('lift', '--arch', 'aarch64', '--os', 'linux', '--semantics_dir', cls.options.semantics, '--bytes_file', cls.image,
                     '--address', BASE, '--entry_addresses_file', entries, '--trace_heads_file', cls.heads,
                     '--guest_call_transfer=true', '--bc_out', shard)
        cls.run_tool('poll', *POLL, '--inline-stores', shard, shard.with_suffix('.ll'))
        return shard

    @classmethod
    def solve(cls):
        """tune.mjs's programSummary."""
        reports = cls.work / 'reports'
        reports.mkdir()
        throws, unread = f'--no-return={cls.address["throw"]:x}', f'--unread={cls.address["dump"]:x}'
        for shard in cls.shards:
            cls.run_tool('tune', f'--report={reports / shard.stem}.report', throws, shard.with_suffix('.ll'))
        first, second = cls.work / 'first', cls.work / 'second'
        cls.run_tool('tune', f'--solve={first}', unread, reports)
        for shard in cls.shards:
            cls.run_tool('tune', f'--returns={reports / shard.stem}.returns', f'--program={first}', throws, shard.with_suffix('.ll'))
        cls.run_tool('tune', f'--solve={second}', unread, reports)
        return second

    def use(self, name, program=None):
        """What the summary says of a function: leaf, and the registers read by call, jump and after."""
        records = struct.iter_unpack('<IIQQQ', (program or self.program).read_bytes())
        return next(record[1:] for record in records if record[0] == self.address[name])

    def same(self, shard, *arguments, **options):
        same, log = self.check.compare(shard, self.program, SEEDS, **options)
        self.assertTrue(same, log)
        return log

    def test_every_function_does_the_same(self):
        removed = leaves = indirect = 0
        for shard in self.shards:
            log = self.same(shard)
            removed += int(re.search(r'(\d+) of \d+ removed', log)[1])
            leaves += int(re.search(r'(\d+) to leaves', log)[1])
            indirect += int(re.search(r'(\d+) indirect', log)[1])
        # And tune did something: otherwise this compares two equal builds.
        self.assertGreater(removed, 100)
        self.assertGreater(leaves, 5)
        self.assertEqual(indirect, 1)

    def test_the_summary_knows_leaves_and_bent_conventions(self):
        for name in ('sum', 'largest', 'touch', 'outlined', 'make_pair', 'variadic'):
            self.assertEqual(self.use(name)[0], 1, name)
        for name in ('total', 'average', 'virtual', 'forward', 'checked', 'increment', 'outlined_twice'):
            self.assertEqual(self.use(name)[0], 0, name)
        reads = lambda name, field, register: self.use(name)[field] >> register & 1
        self.assertTrue(reads('outlined', 1, X9))
        self.assertTrue(reads('outlined_twice', 1, X9))
        self.assertFalse(reads('sum', 1, X9))
        self.assertTrue(reads('outlined', 3, X10))
        self.assertTrue(reads('outlined', 3, CARRY), 'its caller calls outlined_twice, which ends in it')
        self.assertTrue(reads('splat', 3, V16))
        self.assertFalse(reads('throwing', 1, X9), 'the code after its call to throw never runs')
        self.assertFalse(reads('dump', 1, X9), 'it needs none of what it stores')

    def test_a_wrong_summary_shows(self):
        """The comparison would notice a register that tune drops although it is read."""
        for name, register in (('outlined', X9), ('outlined', X10), ('splat', V16)):
            with self.subTest(function=name, register=register):
                records = [list(record) for record in struct.iter_unpack('<IIQQQ', self.program.read_bytes())]
                record = next(record for record in records if record[0] == self.address[name])
                record[2:] = [reads & ~(1 << register) for reads in record[2:]]
                wrong = self.work / 'wrong'
                wrong.write_bytes(b''.join(struct.pack('<IIQQQ', *record) for record in records))
                self.assertFalse(all(self.check.compare(shard, self.program, SEEDS, wrong)[0] for shard in self.shards))

    def test_names_of_the_animation_group_mean_the_same(self):
        """player-methods.mjs names its functions sub_ADDRESS_spring."""
        shard = self.shards[0].with_suffix('.ll')
        text = shard.read_text()
        own = set(re.findall(r'^define ptr @(sub_\w+)\(', text, re.M))
        renamed = self.work / 'renamed.ll'
        renamed.write_text(re.sub(r'@(sub_\w+)', lambda name: name[0] + '_spring' * (name[1] in own), text))
        first, second = (self.run_tool('tune', f'--program={self.program}', source, self.work / 'named.obj') for source in (shard, renamed))
        self.assertIn('State stores', first)
        self.assertEqual(first, second)

    def test_rare_checks_stand_behind_the_busy_code(self):
        """A thread hardly ever has a request to look after, so no function jumps over that on its usual way."""
        obj = self.work / 'checks.obj'
        polls = 0
        for shard in self.shards:
            self.run_tool('tune', f'--program={self.program}', shard.with_suffix('.ll'), obj)
            for code in self.check.run([self.options.llvm / 'bin/llvm-objdump', '-dr', '--no-show-raw-insn', obj]).split('\n\n'):
                asked = code.find('__bunker_guest_poll_requested')
                if asked >= 0:
                    polls += 1
                    self.assertRegex(code[:asked], r'\t(ret|jmp)q?\b', code)
        self.assertGreater(polls, 5)

    def test_counts_and_a_profile_change_nothing_but_speed(self):
        shard = self.shards[1]
        layout = self.work / 'some-shard.blocks'
        self.same(shard, options=[f'--count={layout}'])
        blocks = {name: int(count) for name, count in (line.split() for line in layout.read_text().splitlines())}
        self.assertEqual(len(blocks), len(self.shards[1].with_suffix('.entries').read_text().split()))
        self.assertTrue(all(blocks.values()))
        rng = random.Random(1)
        hot, other, changed = list(blocks)[:3]
        profile = self.work / 'profile'
        lines = ['summary 100000 40000 60 3', 'cutoff 500000 9000 4', 'cutoff 990000 100 30', 'cutoff 999999 1 60']
        for name in (hot, other, changed):
            size = blocks[name] + (name == changed)
            lines.append(' '.join(map(str, ['block', name, int(name == hot), size, *(rng.choice((0, 1, 90, 40000)) for _ in range(size))])))
        profile.write_text('\n'.join(lines) + '\n')
        self.assertIn('Profile: 2 functions used, 1 no longer fit', self.same(shard, options=[f'--profile={profile}']))
        # The release's object: the busiest function in the section they share, and the same bytes every time.
        objects = [self.work / 'one.obj', self.work / 'two.obj']
        for obj in objects:
            self.run_tool('tune', f'--program={self.program}', f'--profile={profile}', shard.with_suffix('.ll'), obj)
        self.assertEqual(objects[0].read_bytes(), objects[1].read_bytes())
        symbols = self.check.run([self.options.llvm / 'bin/llvm-objdump', '-t', '-h', objects[0]])
        section = re.search(r'^\s*(\d+) \.text\$hot', symbols, re.M)[1]
        placed = re.findall(r'\(sec\s+(\d+)\).* (sub_\w+)$', symbols, re.M)
        self.assertEqual([name for number, name in placed if int(number) == int(section) + 1], [hot])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for option in ('tools', 'llvm', 'semantics'):
        parser.add_argument('--' + option, type=Path, required=True)
    TuneTest.options, rest = parser.parse_known_args()
    unittest.main(argv=[sys.argv[0], *rest])
