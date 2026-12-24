#!/usr/bin/env python3
"""Build the native equivalents of the browser builder's compiler tools.

    python3 recompiler/native/build_tools.py --llvm LLVM --binutils BINUTILS --out OUT
    python3 recompiler/native/build_tools.py --binutils BINUTILS --out ld-windows --linker-only --host x86_64-w64-mingw32
    PATH=LLVM_MINGW/bin:$PATH python3 recompiler/native/build_tools.py --host x86_64-w64-mingw32 \
        --llvm-source llvm-project-18.1.8.src.tar.xz --llvm-config LLVM_CONFIG --ld ld-windows/ld.exe --out OUT

The browser builder runs four WebAssembly tools: lift (Remill's lifter at the
pinned commit with this checkout's patches), poll (poll_instrument.cpp), coff
(coff.cpp, LLVM 18.1.8's x86-64 code generator) and GNU ld 2.46. This builds
the same sources as native programs: lift, poll and coff against LLVM 18.1.8,
ld from binutils 2.46 with the browser build's configuration. A fifth, tune
(tune.cpp), has no WebAssembly counterpart: it compiles the busiest shards a
second time for speed. OUT gets lift, poll, coff, tune and ld and tools.json,
which build/portable.py --native and release/desktop.py build --native take.

The first form builds tools for the Linux or macOS machine it runs on (LLVM is
an LLVM 18.1.8 prefix with llvm-config in bin). Tools for Windows are
cross-built on Linux or macOS and copied over: ld with MinGW-w64 GCC on PATH,
then the others with llvm-mingw's clang and libc++, against LLVM
18.1.8 built for Windows from its source (or --llvm, built so before).
LLVM_CONFIG is any LLVM 18.1.8 llvm-config for the build machine. They cannot
be built on Windows with MSVC or clang-cl (see WINDOWS_ABI). Without ld the
builds link with the kit's own ld in Node, which is slower but the browser's
linker. BINUTILS is binutils-2.46.0.tar.xz, the browser kit's sources/ copy
or sourceware's; its SHA-512 is checked.
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import platform
import shlex
import shutil
import subprocess
import sys
import tarfile

HERE = Path(__file__).resolve().parent
RECOMPILER = HERE.parent
sys.path[:0] = [str(RECOMPILER / 'windows'), str(RECOMPILER / 'web'), str(HERE)]
from build_toolchain import GFLAGS, GLOG, REMILL, fetch, run
import prepare_lifter
from prepare_lift import prepare as prepare_native_lift, prepare_worker

WINDOWS = os.name == 'nt'
EXE = '.exe' if WINDOWS else ''
BINUTILS = ('binutils-2.46.0.tar.xz',
            '32f880bb4f69351f4ae54a5d00359625c6c49d8e76624fb5cffdf174c79c8d3212f66225b81c12933c6ed59604ab652560773dd92fab384b930c97a9d4e1fdf2')
# build-gnu-linker.sh's configuration, less the WebAssembly host.
LD_CONFIGURE = ['--target=x86_64-w64-mingw32', '--disable-nls', '--disable-gprof', '--disable-gprofng', '--disable-gdb',
                '--disable-gas', '--disable-binutils', '--disable-sim', '--disable-gold', '--disable-plugins',
                '--disable-shared', '--disable-werror', '--without-zstd', '--without-debuginfod', '--disable-libctf',
                '--disable-multilib', '--disable-install-libiberty']
# The browser build also sets REMILL_ARCH and REMILL_OS, the defaults for an
# omitted --arch and --os; both are always given, and a native build needs
# Remill's own host detection, which those defines turn off.
REMILL_DEFINES = ['REMILL_INSTALL_SEMANTICS_DIR=""',
                  *[f'REMILL_BUILD_SEMANTICS_DIR_{n}=""' for n in ('X86', 'AARCH32', 'AARCH64', 'SPARC32', 'SPARC64', 'PPC64_32ADDR')]]


def digest(path):
    with open(path, 'rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


class Llvm:
    """LLVM 18.1.8's headers, libraries and compiler flags."""

    def __init__(self, root):
        self.root = root
        self.config = root / 'bin' / ('llvm-config' + EXE)
        if not self.config.exists():
            sys.exit(f'No llvm-config in {root / "bin"}')
        version = self.query('--version')[0]
        if version != '18.1.8':
            sys.exit(f'The browser tools are built with LLVM 18.1.8; {root} is {version}')

    def query(self, *args):
        return run([self.config, *args]).split()

    def libs(self, *components):
        return self.query('--libs', *components)


def build_dependencies(work, deps, env, extra=()):
    """gflags 2.2.2 and glog 0.6.0, static, as the browser build configures them."""
    marker = deps / '.built'
    if marker.exists():
        return
    for name, source, options in (('gflags', GFLAGS, ['-DGFLAGS_BUILD_gflags_LIB=OFF', '-DGFLAGS_BUILD_gflags_nothreads_LIB=ON']),
                                  ('glog', GLOG, ['-DWITH_GTEST=OFF', '-DWITH_UNWIND=OFF', '-DWITH_GFLAGS=ON',
                                                  '-DWITH_SYMBOLIZE=OFF'])):
        tree = fetch(work, name, source)
        run(['cmake', '-S', tree, '-B', work / f'build-{name}', '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
             f'-DCMAKE_INSTALL_PREFIX={deps}', f'-DCMAKE_PREFIX_PATH={deps}', '-DBUILD_SHARED_LIBS=OFF',
             '-DBUILD_TESTING=OFF', '-DCMAKE_EXPORT_NO_PACKAGE_REGISTRY=ON', '-DREGISTER_INSTALL_PREFIX=OFF',
             '-DCMAKE_POLICY_VERSION_MINIMUM=3.5', *extra, *options], env=env)
        run(['cmake', '--build', work / f'build-{name}', '--target', 'install'], env=env)
    marker.write_text('')


def lifter_tree(work, remill_source):
    """The pinned Remill with this checkout's patches, and the native lifter's main file."""
    source = work / 'remill-source'
    if not source.exists():
        run(['git', 'clone', '-q', '--no-checkout', remill_source, source])
    run(['git', '-C', source, 'cat-file', '-e', REMILL[1] + '^{commit}'])
    prepare_lifter.prepare(source.resolve(), work)
    key = hashlib.sha256(REMILL[1].encode())
    for patch in sorted((RECOMPILER / 'remill').glob('*.patch')):
        key.update(patch.name.encode() + b'\0' + patch.read_bytes())
    tree = work / ('remill-' + key.hexdigest()[:20])
    generated = work / 'generated'
    native_lift = generated / 'NativeLift.cpp'
    prepare_native_lift(tree / 'bin/lift/Lift.cpp', native_lift)
    sources = [Path(p) for p in prepare_lifter.native.lifter_sources(tree, generated)]
    sources = [native_lift if p == tree / 'bin/lift/Lift.cpp' else p for p in sources]
    includes = [tree / 'include', tree, generated / 'include', tree / 'bin/lift', RECOMPILER / 'web', HERE]
    return sources, includes


def compile_all(compile_one, sources, jobs):
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        return list(pool.map(compile_one, enumerate(sources)))


def build_posix(a, out, work):
    llvm = Llvm(a.llvm)
    cxx = os.environ.get('CXX', 'clang++')
    cc = os.environ.get('CC', 'clang')
    deps = work / 'deps'
    build_dependencies(work, deps, dict(os.environ, CC=cc, CXX=cxx))
    cppflags = llvm.query('--cppflags')
    ldflags = llvm.query('--ldflags')
    system = llvm.query('--system-libs')
    sources, includes = lifter_tree(work, a.remill)
    objects = work / 'objects'
    objects.mkdir(exist_ok=True)
    flags = [*cppflags, '-std=c++20', '-O2', '-DNDEBUG', '-w', *[f'-I{p}' for p in includes], f'-I{deps / "include"}',
             '-DGLOG_NO_ABBREVIATED_SEVERITIES', *[f'-D{d}' for d in REMILL_DEFINES]]

    def compile_one(item):
        index, source = item
        obj = objects / f'{index:03d}-{source.stem}.o'
        run([cxx, *flags, '-c', source, '-o', obj])
        return obj

    lift_objects = compile_all(compile_one, sources, a.jobs)
    run([cxx, *lift_objects, deps / 'lib/libglog.a', *sorted((deps / 'lib').glob('libgflags*.a'))[:1], *ldflags,
         *llvm.libs('core', 'irreader', 'bitreader', 'bitwriter', 'linker', 'passes', 'transformutils', 'support'),
         *system, '-pthread', '-o', out / 'lift'])
    tool = [*cppflags, '-std=c++20', '-O2', '-DNDEBUG', '-w']
    run([cxx, *tool, RECOMPILER / 'poll_instrument.cpp', *ldflags, *llvm.libs('core', 'irreader'), *system,
         '-o', out / 'poll'])
    for name, source in (('coff', RECOMPILER / 'web/coff.cpp'), ('tune', HERE / 'tune.cpp')):
        run([cxx, *tool, source, *ldflags, *llvm.libs('x86codegen', 'x86asmparser', 'irreader', 'passes'), *system,
             '-o', out / name])


# LLVM Support's Windows libraries, as LLVM's own CMake links them for MinGW.
MINGW_SYSTEM = ['-lpthread', '-lpsapi', '-lshell32', '-lole32', '-luuid', '-ladvapi32', '-lws2_32', '-lntdll']


LLVM_SOURCE = ('llvm-project-18.1.8.src.tar.xz', '0b58557a6d32ceee97c8d533a59b9212d87e0fc4d2833924eb6c611247db2f2a')


def build_llvm(archive, work, toolchain, tblgen, jobs):
    """LLVM 18.1.8's libraries (x86 only) for the toolchain's host, in a Release build without assertions."""
    if archive.name != LLVM_SOURCE[0] or digest(archive) != LLVM_SOURCE[1]:
        sys.exit(f'Expected {LLVM_SOURCE[0]} with SHA-256 {LLVM_SOURCE[1]}')
    prefix = work / 'llvm-18.1.8-host'
    if (prefix / 'lib/libLLVMCore.a').exists():
        return prefix
    tree = work / 'llvm-project-18.1.8.src'
    if not tree.exists():
        with tarfile.open(archive) as members:
            members.extractall(work, filter='data')
    run(['cmake', '-S', tree / 'llvm', '-B', work / 'build-llvm', '-G', 'Ninja', f'-DCMAKE_TOOLCHAIN_FILE={toolchain}',
         '-DCMAKE_BUILD_TYPE=Release', '-DLLVM_TARGETS_TO_BUILD=X86', '-DLLVM_HOST_TRIPLE=x86_64-w64-mingw32',
         f'-DLLVM_TABLEGEN={tblgen}', '-DLLVM_INCLUDE_TESTS=OFF', '-DLLVM_INCLUDE_BENCHMARKS=OFF',
         '-DLLVM_INCLUDE_EXAMPLES=OFF', '-DLLVM_BUILD_TOOLS=OFF', '-DLLVM_ENABLE_ZLIB=OFF', '-DLLVM_ENABLE_ZSTD=OFF',
         '-DLLVM_ENABLE_LIBXML2=OFF', '-DLLVM_ENABLE_TERMINFO=OFF', '-DLLVM_ENABLE_ASSERTIONS=OFF',
         f'-DCMAKE_INSTALL_PREFIX={prefix}'])
    run(['ninja', '-C', work / 'build-llvm', f'-j{jobs}', 'install'])
    return prefix


def build_cross(a, out, work):
    """lift, poll, coff and tune for Windows, built on Linux or macOS with llvm-mingw's clang and libc++.

    The browser tools' C++ library is libc++. A Windows build against MSVC's
    library sorts equal elements in another order where LLVM uses std::sort,
    and so can place code differently; built on libc++, the native tools sort
    as the browser tools do. LLVM 18.1.8 is built for HOST with the same
    compiler from --llvm-source (or taken from --llvm, built so before);
    --llvm-config is an LLVM 18.1.8 llvm-config for the build machine, used
    for its tablegen and for the libraries' names and order."""
    host = a.host
    cxx, cc = shutil.which(f'{host}-clang++'), shutil.which(f'{host}-clang')
    if not cxx or not cc:
        sys.exit(f'{host}-clang++ (llvm-mingw) is not on PATH')
    if not a.llvm_config:
        sys.exit('--llvm-config is needed to cross-build')
    version = run([a.llvm_config, '--version']).strip()
    if version != '18.1.8':
        sys.exit(f'--llvm-config is LLVM {version}, not 18.1.8')
    toolchain = work / f'{host}.cmake'
    toolchain.write_text(f'set(CMAKE_SYSTEM_NAME Windows)\nset(CMAKE_SYSTEM_PROCESSOR x86_64)\n'
                         f'set(CMAKE_C_COMPILER "{Path(cc).as_posix()}")\nset(CMAKE_CXX_COMPILER "{Path(cxx).as_posix()}")\n'
                         'set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)\n')
    if not a.llvm:
        a.llvm = build_llvm(a.llvm_source.resolve(), work, toolchain, Path(a.llvm_config).parent / 'llvm-tblgen', a.jobs)
    deps = work / 'deps'
    # glog 0.6 relies on libc++ headers that newer libc++ no longer includes for it.
    build_dependencies(work, deps, dict(os.environ), [f'-DCMAKE_TOOLCHAIN_FILE={toolchain}',
                                                      '-DCMAKE_CXX_FLAGS=-include type_traits'])
    libs = lambda *components: [a.llvm / 'lib' / n for n in run([a.llvm_config, '--link-static', '--libnames', *components]).split()]
    cppflags = [f'-I{a.llvm / "include"}', '-D__STDC_CONSTANT_MACROS', '-D__STDC_FORMAT_MACROS', '-D__STDC_LIMIT_MACROS']
    sources, includes = lifter_tree(work, a.remill)
    objects = work / 'objects'
    objects.mkdir(exist_ok=True)
    # MinGW's Microsoft bit-field layout ignores the packed attribute on
    # mixed-width fields. Scope byte packing to Remill's 80-bit NaN so the
    # compiler and all its LLVM headers keep the same Windows ABI.
    math = Path('remill/Arch/Runtime/Math.h')
    header = (includes[0] / math).read_text()
    if header.count('union nan80_t {') != 1 or header.count('static_assert(sizeof(float80_t) == sizeof(nan80_t)') != 1:
        sys.exit('Unrecognized Remill nan80_t declaration')
    packed = work / 'packed-include'
    shutil.copytree(includes[0], packed, dirs_exist_ok=True)
    (packed / math).write_text(header.replace('union nan80_t {', '#pragma pack(push, 1)\nunion nan80_t {')
                               .replace('static_assert(sizeof(float80_t) == sizeof(nan80_t)',
                                        '#pragma pack(pop)\nstatic_assert(sizeof(float80_t) == sizeof(nan80_t)'))
    includes[0] = packed
    prepare_worker(work / 'generated/NativeLift.cpp')
    flags = [*cppflags, '-std=c++20', '-O2', '-DNDEBUG', '-w', *[f'-I{p}' for p in includes], f'-I{deps / "include"}',
             '-DGLOG_NO_ABBREVIATED_SEVERITIES', '-DGLOG_STATIC_DEFINE', '-DGFLAGS_IS_A_DLL=0', '-DNOMINMAX',
             *[f'-D{d}' for d in REMILL_DEFINES]]

    def compile_one(item):
        index, source = item
        obj = objects / f'{index:03d}-{source.stem}.o'
        run([cxx, *flags, '-c', source, '-o', obj])
        return obj

    static = ['-static', '-s', *MINGW_SYSTEM]
    tool = [*cppflags, '-std=c++20', '-O2', '-DNDEBUG', '-w']
    for name, source in [('poll', RECOMPILER / 'poll_instrument.cpp'), ('coff', RECOMPILER / 'web/coff.cpp')]:
        run([cxx, *tool, '-DREINCOMP_WORKER', '-Dmain=worker_' + name, '-c', source, '-o', objects / (name + '.o')])
    run([cxx, *compile_all(compile_one, sources, a.jobs), objects / 'poll.o', objects / 'coff.o',
         deps / 'lib/libglog.a', *sorted((deps / 'lib').glob('libgflags*.a'))[:1],
         *libs('x86codegen', 'x86asmparser', 'core', 'irreader', 'bitreader', 'bitwriter', 'linker', 'passes', 'transformutils', 'support'),
         '-lshlwapi', '-ldbghelp', *static, '-o', out / 'lift.exe'])
    run([cxx, *tool, RECOMPILER / 'poll_instrument.cpp', *libs('core', 'irreader'), *static, '-o', out / 'poll.exe'])
    for name, source in (('coff', RECOMPILER / 'web/coff.cpp'), ('tune', HERE / 'tune.cpp')):
        run([cxx, *tool, source, *libs('x86codegen', 'x86asmparser', 'irreader', 'passes'), *static, '-o', out / (name + '.exe')])
    run([cc, '-O2', '-c', HERE / 'staged-loader.c', '-o', out / 'staged-loader.o'])
    # The Windows tools can also travel with a first-launch player.
    notices = out / 'licenses'
    notices.mkdir(exist_ok=True)
    for name, source in [('gflags', work / 'gflags/COPYING.txt'), ('glog', work / 'glog/COPYING'),
                         ('remill', sources[0].parents[2] / 'LICENSE'), ('llvm', Path(cxx).parent.parent / 'LICENSE.TXT')]:
        if source.is_file():
            shutil.copyfile(source, notices / (name + '.txt'))


# On Windows only clang-cl and MSVC can use the LLVM release, and both follow
# the Microsoft C++ ABI, which evaluates a call's arguments from right to
# left. Remill's guest-call lowering and poll_instrument build IR with calls
# nested in arguments (builder.CreateAnd(builder.CreateICmpEQ(...), ...)), so
# such a build creates those instructions in another order than the browser
# tools (WebAssembly, left to right): game shard unity-00478 differed in lift
# and in poll. MinGW clang uses the Itanium ABI and evaluates left to right.
WINDOWS_ABI = ('The native tools cannot be built with MSVC or clang-cl: the Microsoft ABI evaluates '
               'call arguments right to left and the tools would not make the browser tools\' output. '
               'Cross-build them on Linux or macOS with --host x86_64-w64-mingw32 and copy them over.')


WIDE_HASH = 'bfd_hash_hash (const char *string, unsigned int *lenp)\n{\n  const unsigned char *s;\n  unsigned long hash;'


def patch_bfd_hash(source):
    """Hash BFD's symbol names in 32 bits on every host.

    The PE symbol table lists global symbols in the order of BFD's string hash
    table, whose hash is an unsigned long: 32 bits in WebAssembly and on
    Windows, 64 on Linux and macOS, where the table would come out in another
    order. Only the symbol table, which is not loaded, would differ."""
    text = source.read_text()
    narrow = WIDE_HASH.replace('unsigned long hash;', 'unsigned int hash;')
    if WIDE_HASH in text:
        source.write_text(text.replace(WIDE_HASH, narrow))
    elif narrow not in text:
        sys.exit(f'Unrecognized binutils source: {source}')


def build_ld(archive, work, out, host=None, jobs=4):
    """GNU ld 2.46 for x86_64-w64-mingw32, as build-gnu-linker.sh configures it."""
    if hashlib.sha512(archive.read_bytes()).hexdigest() != BINUTILS[1]:
        sys.exit(f'Unexpected {archive}')
    tree = work / 'binutils-2.46.0'
    if not tree.exists():
        with tarfile.open(archive) as members:
            members.extractall(work, filter='data')
    patch_bfd_hash(tree / 'bfd/hash.c')
    build = work / ('binutils-' + (host or 'native'))
    build.mkdir(exist_ok=True)
    env = dict(os.environ, CFLAGS='-O2', CXXFLAGS='-O2')
    configure = [tree / 'configure', *LD_CONFIGURE]
    if host:
        # Linked statically, a cross-built ld.exe needs no MinGW runtime DLL beside it.
        env.update(CC=f'{host}-gcc', CXX=f'{host}-g++', AR=f'{host}-ar', RANLIB=f'{host}-ranlib', CC_FOR_BUILD='cc',
                   LDFLAGS='-Wl,-Bstatic')
        guess = run([tree / 'config.guess']).strip()
        configure += [f'--build={guess}', f'--host={host}']
    if not (build / 'Makefile').exists():
        run(configure, cwd=build, env=env)
    run(['make', f'-j{jobs}', 'MAKEINFO=true', 'all-ld'], cwd=build, env=env)
    suffix = '.exe' if host and 'mingw' in host else EXE
    shutil.copyfile(build / 'ld' / ('ld-new' + suffix), out / ('ld' + suffix))
    os.chmod(out / ('ld' + suffix), 0o755)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--binutils', type=Path, help='binutils-2.46.0.tar.xz, to build ld')
    ap.add_argument('--out', type=Path, required=True)
    ap.add_argument('--llvm', type=Path, help='LLVM 18.1.8 prefix (on Windows the unpacked LLVM release)')
    ap.add_argument('--work', type=Path, help='scratch folder (default OUT-work beside OUT)')
    ap.add_argument('--remill', default=REMILL[0], help='Remill repository URL or a local clone with the pinned commit')
    ap.add_argument('--ld', type=Path, help='a GNU ld 2.46 built with --linker-only, to copy instead of building')
    ap.add_argument('--linker-only', action='store_true', help='build only ld')
    ap.add_argument('--host', help='cross-build for this host, e.g. x86_64-w64-mingw32 (llvm-mingw on PATH)')
    ap.add_argument('--llvm-config', type=Path, help='with --host: an LLVM 18.1.8 llvm-config for this machine')
    ap.add_argument('--llvm-source', type=Path, help='with --host: llvm-project-18.1.8.src.tar.xz, to build LLVM for the host')
    ap.add_argument('--jobs', type=int, default=os.cpu_count() or 4)
    a = ap.parse_args()
    out = a.out.resolve()
    work = (a.work or out.parent / (out.name + '-work')).resolve()
    out.mkdir(parents=True, exist_ok=True)
    work.mkdir(parents=True, exist_ok=True)
    if not a.ld and (a.linker_only or not WINDOWS) and not a.binutils:
        ap.error('--binutils is needed to build ld')
    if not a.linker_only:
        if not a.llvm and not (a.host and a.llvm_source):
            ap.error('--llvm is required (or --llvm-source with --host)')
        a.llvm = a.llvm and a.llvm.resolve()
        if WINDOWS and not a.host:
            sys.exit(WINDOWS_ABI)
        (build_cross if a.host else build_posix)(a, out, work)
    if a.ld:
        shutil.copyfile(a.ld, out / ('ld' + ('.exe' if a.host else EXE)))
    elif WINDOWS and not a.linker_only:
        # No native ld: the build links with the kit's own ld in Node.
        print('No --ld: builds with these tools link with the browser kit\'s ld in Node')
    else:
        build_ld(a.binutils.resolve(), work, out, a.host, a.jobs)
    if a.linker_only:
        print(out)
        return
    suffix = '.exe' if a.host else EXE
    tools = {name: digest(out / (name + suffix)) for name in ('lift', 'poll', 'coff', 'tune', 'ld') if (out / (name + suffix)).exists()}
    (out / 'tools.json').write_text(json.dumps({
        'format': 1, 'host': a.host or f'{platform.system()}-{platform.machine()}'.lower(), 'remill': REMILL[1],
        **({'worker': 1, 'stagedLoader': digest(out / 'staged-loader.o')} if a.host else {}),
        'tools': tools}, indent=2, sort_keys=True) + '\n')
    print(out)


if __name__ == '__main__':
    main()
