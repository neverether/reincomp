#!/usr/bin/env python3
"""Link GuestRuntime.dll for ARM64EC from the kit's link recipe.

    python recompiler/native/link_ir.py --recipe KIT/link/runtime-link.json --host HOST-BUILD/host
        --ir IR-DIR --objects OBJ-DIR --cxx arm64ec-w64-mingw32-g++ --out DIR

The recipe is the x86-64 GNU ld command of the portable player. The shards
come from compile_ir.py, the host objects from build.py with the same
compiler, and the player methods (IR-DIR/methods) and zlib stay x86-64: an
ARM64EC image takes x86-64 objects, which run emulated.

lld does not apply --wrap to ARM64EC code (its symbols are #name) and has no
--defsym, so the recipe's wraps are applied to the objects instead, with GNU
ld's meaning: in the object that defines name it becomes __real_name, and in
every other object a reference to name becomes __wrap_name (or the symbol a
--defsym gave __wrap_name).
"""
import argparse, concurrent.futures, json, os, re, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# Supplied by the compiler driver, or not part of llvm-mingw (compiler-rt has the atomics).
DRIVER_LIBRARIES = {'stdc++', 'mingw32', 'gcc', 'gcc_eh', 'mingwex', 'msvcrt', 'kernel32', 'atomic'}
STARTUP = {'dllcrt2.o', 'crtbegin.o', 'crtend.o'}
METHODS = {'spring.o', 'follow-path.o', 'snap-scroll.o', 'walk.o'}
# The recipe names C++ functions as libstdc++ mangles them. llvm-mingw's libc++
# keeps std::function in an inline namespace, so the object's symbol differs;
# the wrapper and __real_ names in runtime-host.cpp keep the recipe's spelling.
LIBCXX = {'_ZN6recomp7Runtime9AddImportEySt8functionIFvR5StateEE':
          '_ZN6recomp7Runtime9AddImportEyNSt3__18functionIFvR5StateEEE'}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--recipe', type=Path, required=True)
    ap.add_argument('--host', type=Path, required=True)
    ap.add_argument('--ir', type=Path, required=True)
    ap.add_argument('--objects', type=Path, required=True)
    ap.add_argument('--cxx', type=Path, required=True)
    ap.add_argument('--out', type=Path, required=True)
    ap.add_argument('--x64-builtins', type=Path, nargs='*', default=[],
                    help='x86-64 compiler runtime objects for the x86-64 inputs (chkstk.S.obj of compiler-rt: '
                         'the whole archive would also answer for the ARM64EC code)')
    ap.add_argument('--jobs', type=int, default=os.cpu_count() or 4)
    a = ap.parse_args()
    tool = lambda name: str(a.cxx.with_name('llvm-' + name + a.cxx.suffix))
    renamed = a.out / 'renamed'
    renamed.mkdir(parents=True, exist_ok=True)
    arguments = json.loads(a.recipe.read_text())['arguments']
    wraps, alias, options, inputs, libraries = [], {}, [], [], []
    it = iter(arguments)
    for arg in it:
        if arg.startswith('--wrap='):
            wraps.append(arg[7:])
        elif arg.startswith('--defsym=__wrap_'):
            name, target = arg[16:].split('=')
            alias[name] = target
        elif arg == '--image-base':
            options.append('-Wl,--image-base,' + next(it))
        elif arg == '--exclude-all-symbols':
            options.append('-Wl,--exclude-all-symbols')
        elif arg in ('-m', '-e'):
            next(it)
        elif arg == '@game':
            inputs += [a.objects / (key + '.o') for key in (a.ir / 'order.txt').read_text().split()]
        elif arg.startswith('/src/'):
            name = arg[5:]
            if name in STARTUP:
                continue
            if name in METHODS:
                inputs.append(a.ir / 'methods' / name)
            elif name == 'libz-inflate.a':
                inputs.append(ROOT / 'third_party/zlib/libz-inflate.a')
            elif name.startswith('lib') and name.endswith('.a'):
                if name[3:-2] not in DRIVER_LIBRARIES and name[3:-2] not in libraries:
                    libraries.append(name[3:-2])
            else:
                inputs.append(a.host / name)
    missing = [str(p) for p in inputs if not p.exists()]
    if missing:
        sys.exit('missing link inputs: ' + ' '.join(missing[:8]))

    # Which shards mention a wrapped game function, from their trace indexes.
    wrapped_subs = {name[4:]: name for name in wraps if re.fullmatch(r'sub_[0-9a-f]+', name)}
    def touched(path):
        index = a.ir / (path.stem + '.targets')
        if path.parent != a.objects or not index.exists():
            return True  # host and method objects: let objcopy decide
        return any(line.split()[1] in wrapped_subs for line in index.read_text().splitlines())

    def symbols(path, *options):
        out = subprocess.run([tool('nm'), *options, '-j', str(path)], capture_output=True, text=True, check=True).stdout
        return {line for line in out.split() if not line.endswith(':')}

    def rename(path):
        if path.suffix == '.a' or not touched(path):
            return path
        have, present = {s.lstrip('#') for s in symbols(path, '--defined-only')}, symbols(path)
        # On the command line: objcopy reads a line of a --redefine-syms file that starts with # as a comment.
        changes = []
        for name in wraps:
            symbol = LIBCXX.get(name, name)
            target = '__real_' + name if symbol in have else alias.get(name, '__wrap_' + name)
            for old, new in ((symbol, target), ('#' + symbol, '#' + target), (f'#{symbol}$exit_thunk', f'#{target}$exit_thunk')):
                if old in present:
                    changes += ['--redefine-sym', f'{old}={new}']
        if not changes:
            return path
        result = renamed / path.name
        subprocess.run([tool('objcopy'), *changes, str(path), str(result)], check=True)
        return result

    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        inputs = list(pool.map(rename, inputs))
    print(f'wraps applied in {sum(1 for p in inputs if p.parent == renamed)} objects', flush=True)
    dll = a.out / 'GuestRuntime.dll'
    response = a.out / 'runtime-link.rsp'
    link = ['-shared', '-static', *options, *[p.as_posix() for p in inputs], *['-l' + name for name in libraries],
            *[x.as_posix() for x in a.x64_builtins], '-Wl,-Map,' + (a.out / 'GuestRuntime.map').as_posix(), '-o', dll.as_posix()]
    response.write_text('\n'.join(f'"{x}"' for x in link) + '\n')
    r = subprocess.run([str(a.cxx), '@' + response.as_posix()], capture_output=True, text=True)
    (a.out / 'link.log').write_text(r.stdout + r.stderr)
    if r.returncode:
        sys.exit('link failed: see ' + str(a.out / 'link.log'))
    print(dll)


if __name__ == '__main__':
    main()
