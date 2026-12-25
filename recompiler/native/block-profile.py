#!/usr/bin/env python3
"""Measure how often each block of the game's code runs, for tune.mjs.

    node build/portable_native.mjs ... new --count-blocks BLOCKS
    python recompiler/native/block-profile.py read PID SNAPSHOT
    python recompiler/native/block-profile.py make BLOCKS APK OUT SNAPSHOT...

The first command builds a player that counts, and puts into BLOCKS a list for
each shard: its functions and how many counters each has. `read` copies the
counters out of that player while it runs, on Windows. Take a snapshot before
and after each scene that matters, from a menu to a big fight, half a minute
apart. `make` takes those snapshots, two for each scene, and writes the profile:
recompiler/native/block-profile-global.json for the Global game. Every scene
gets the same weight; what ran before the first snapshot, the start of the
game, gets a little.

A profile stays right as long as tune.cpp sees the same blocks. Where a change
to the lifter, poll_instrument.cpp or tune.cpp alters a function's blocks, tune
compiles that function without counts and says how many there are. Measure
again when that becomes more than a handful.
"""
import array
import base64
import hashlib
import json
import math
from pathlib import Path
import struct
import sys
import zlib

SHARE = 0.99995     # of all block runs: the functions beyond it hardly ever run
START_WEIGHT = 0.02


def varint(value):
    out = bytearray()
    while value > 127:
        out.append(value & 127 | 128)
        value >>= 7
    out.append(value)
    return out


def encode(functions, share=SHARE):
    """{pc: counts} as tune.mjs's decodeProfile reads it: the busiest functions, counts in quarter powers of two."""
    runs = sorted(((sum(counts), pc) for pc, counts in functions.items()), key=lambda item: (-item[0], item[1]))
    left, chosen = share * sum(total for total, _ in runs), []
    for total, pc in runs:
        if left <= 0 or not total:
            break
        left -= total
        chosen.append(pc)
    words, codes, last = bytearray(), bytearray(), 0
    for pc in sorted(chosen):
        words += varint((pc - last) // 4) + varint(len(functions[pc]))
        last = pc
        codes += bytes(round(4 * math.log2(max(count, 1))) + 1 if count else 0 for count in functions[pc])
    pack = lambda data: base64.b64encode(zlib.compress(bytes(data), 9)).decode('ascii')
    return {'functions': pack(words), 'counts': pack(codes)}, len(chosen)


def write(out, apk, functions, share=SHARE):
    profile, chosen = encode(functions, share)
    Path(out).write_text(json.dumps({'apk': apk, **profile}, indent=2) + '\n', newline='\n')
    print(f'{chosen} functions, {Path(out).stat().st_size // 1000} KB')


def counters(dll):
    """The address of each shard's counters, relative to the DLL's base, from its symbol table."""
    data = Path(dll).read_bytes()
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    sections, table, count, optional = struct.unpack_from('<H4xIIH', data, pe + 6)
    strings = table + 18 * count
    starts = [struct.unpack_from('<I', data, pe + 24 + optional + 40 * i + 12)[0] for i in range(sections)]
    result, at = {}, 0
    while at < count:
        zero, name, value, section, _, _, extra = struct.unpack_from('<IIIhHBB', data, table + 18 * at)
        if not zero and data.startswith(b'__blocks_', strings + name):
            end = data.index(b'\0', strings + name)
            result[data[strings + name + 9:end].decode()] = starts[section - 1] + value
        at += 1 + extra
    if not result:
        sys.exit(f'{dll} counts nothing')
    return result


def read(pid, snapshot):
    import ctypes
    from ctypes import wintypes
    kernel, psapi = ctypes.WinDLL('kernel32', use_last_error=True), ctypes.WinDLL('psapi', use_last_error=True)
    kernel.OpenProcess.restype = wintypes.HANDLE
    kernel.ReadProcessMemory.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p]
    process = kernel.OpenProcess(0x410, False, pid)  # read its memory and its list of modules
    modules, needed, name = (ctypes.c_void_p * 1024)(), wintypes.DWORD(), ctypes.create_unicode_buffer(32768)
    if not process or not psapi.EnumProcessModules(wintypes.HANDLE(process), modules, ctypes.sizeof(modules), ctypes.byref(needed)):
        raise ctypes.WinError(ctypes.get_last_error())
    for base in modules[:needed.value // ctypes.sizeof(ctypes.c_void_p)]:
        psapi.GetModuleFileNameExW(wintypes.HANDLE(process), ctypes.c_void_p(base), name, len(name))
        if Path(name.value).name.lower() == 'guestruntime.dll':
            break
    else:
        sys.exit(f'Process {pid} is not the player')
    places = sorted(counters(name.value).items(), key=lambda item: item[1])
    first = places[0][1]
    # The arrays lie together: one read, so that the counts belong together.
    size = places[-1][1] - first + (1 << 20)
    memory, done = ctypes.create_string_buffer(size), ctypes.c_size_t()
    kernel.ReadProcessMemory(process, base + first, memory, size, ctypes.byref(done))
    last = places[-1][1] - first
    if done.value <= last:
        # The last array is shorter than the extra megabyte asked for: read up to the end of its page.
        size = (base + first + last | 4095) + 1 - (base + first)
        if not kernel.ReadProcessMemory(process, base + first, memory, size, ctypes.byref(done)):
            raise ctypes.WinError(ctypes.get_last_error())
    index = json.dumps({key: at - first for key, at in places}).encode()
    Path(snapshot).write_bytes(struct.pack('<Q', len(index)) + index + memory.raw[:done.value])
    print(f'{len(places)} shards, {done.value // 1000000} MB')


def load(snapshot, layout):
    data = Path(snapshot).read_bytes()
    size = struct.unpack_from('<Q', data)[0]
    index, base, result = json.loads(data[8:8 + size]), 8 + size, {}
    for shard, functions in layout.items():
        at = base + index[shard]
        for pc, blocks in functions:
            if pc:
                result[pc] = array.array('Q', data[at:at + 8 * blocks])
            at += 8 * blocks
    return result


def make(blocks, apk, out, *snapshots):
    if not snapshots or len(snapshots) % 2:
        sys.exit('Two snapshots are needed for each scene')
    layout = {}
    for file in Path(blocks).glob('*.blocks'):
        lines = (line.split() for line in file.read_text().splitlines())
        layout[file.stem.replace('-', '_')] = [(int(name.split('_')[1], 16), int(count)) for name, count in lines]
    # The animation group stands in for the same functions of the shards, which never run.
    group = {pc for pc, _ in layout.get('animation', ())}
    layout = {shard: [(0 if pc in group and shard != 'animation' else pc, count) for pc, count in functions]
              for shard, functions in layout.items()}
    total = {}

    def add(counts, weight):
        scale = weight * 2 ** 34 / sum(map(sum, counts.values()))
        for pc, values in counts.items():
            if any(values):
                known = total.setdefault(pc, [0.0] * len(values))
                for i, value in enumerate(values):
                    known[i] += value * scale
    for i in range(0, len(snapshots), 2):
        before, after = load(snapshots[i], layout), load(snapshots[i + 1], layout)
        if not i:
            add(before, START_WEIGHT)
        add({pc: array.array('Q', (max(b - a, 0) for a, b in zip(before[pc], after[pc]))) for pc in after}, 1)
    write(out, hashlib.sha256(Path(apk).read_bytes()).hexdigest(),
          {pc: [max(round(count), 1) if count else 0 for count in counts] for pc, counts in total.items()})


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'read':
        read(int(sys.argv[2]), sys.argv[3])
    elif len(sys.argv) > 5 and sys.argv[1] == 'make':
        make(*sys.argv[2:])
    else:
        sys.exit(__doc__)
