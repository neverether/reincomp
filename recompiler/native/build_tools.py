#!/usr/bin/env python3
"""Build the native equivalents of the browser builder's compiler tools.

    python recompiler/native/build_tools.py --llvm LLVM --binutils BINUTILS --out OUT
    python recompiler/native/build_tools.py --llvm LLVM --ld ld.exe --out OUT          (Windows)
    python recompiler/native/build_tools.py --binutils BINUTILS --out OUT --linker-only --host x86_64-w64-mingw32

The browser builder runs four WebAssembly tools: lift (Remill's lifter at the
pinned commit with this checkout's patches), poll (poll_instrument.cpp), coff
(coff.cpp, LLVM 18.1.8's x86-64 code generator) and GNU ld 2.46. This builds
the same sources as native programs: lift, poll and coff against an LLVM
18.1.8 release, ld from binutils 2.46 with the browser build's configuration.
OUT gets lift, poll, coff and ld (.exe on Windows) and tools.json, which
build/portable.py --native and release/desktop.py build --native take.

BINUTILS is binutils-2.46.0.tar.xz, the browser kit's sources/ copy or
sourceware's; its SHA-512 is checked. On Windows, LLVM is an unpacked
clang+llvm-18.1.8-x86_64-pc-windows-msvc release and the build runs where
INCLUDE and LIB name the MSVC and Windows SDK folders (a Visual Studio
developer prompt), as recompiler/windows does. ld cannot be configured there:
build ld.exe on Linux or macOS with --linker-only --host x86_64-w64-mingw32
(MinGW-w64 GCC on PATH) and pass it with --ld; without one the builds link
with the kit's own ld in Node, which is slower but the browser's linker. Elsewhere LLVM is the prefix of
an LLVM 18.1.8 install (llvm-config in bin).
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
from prepare_lift import prepare as prepare_native_lift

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
    run([cxx, *tool, RECOMPILER / 'web/coff.cpp', *ldflags,
         *llvm.libs('x86codegen', 'x86asmparser', 'irreader', 'passes'), *system, '-o', out / 'coff'])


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
    """lift, poll and coff for Windows, built on Linux or macOS with llvm-mingw's clang and libc++.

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
    flags = [*cppflags, '-std=c++20', '-O2', '-DNDEBUG', '-w', *[f'-I{p}' for p in includes], f'-I{deps / "include"}',
             '-DGLOG_NO_ABBREVIATED_SEVERITIES', '-DGLOG_STATIC_DEFINE', '-DGFLAGS_IS_A_DLL=0', '-DNOMINMAX',
             *[f'-D{d}' for d in REMILL_DEFINES]]

    def compile_one(item):
        index, source = item
        obj = objects / f'{index:03d}-{source.stem}.o'
        run([cxx, *flags, '-c', source, '-o', obj])
        return obj

    static = ['-static', '-s', *MINGW_SYSTEM]
    run([cxx, *compile_all(compile_one, sources, a.jobs), deps / 'lib/libglog.a', *sorted((deps / 'lib').glob('libgflags*.a'))[:1],
         *libs('core', 'irreader', 'bitreader', 'bitwriter', 'linker', 'passes', 'transformutils', 'support'),
         '-lshlwapi', '-ldbghelp', *static, '-o', out / 'lift.exe'])
    tool = [*cppflags, '-std=c++20', '-O2', '-DNDEBUG', '-w']
    run([cxx, *tool, RECOMPILER / 'poll_instrument.cpp', *libs('core', 'irreader'), *static, '-o', out / 'poll.exe'])
    run([cxx, *tool, RECOMPILER / 'web/coff.cpp', *libs('x86codegen', 'x86asmparser', 'irreader', 'passes'), *static,
         '-o', out / 'coff.exe'])


def build_windows(a, out, work):
    llvm = Llvm(a.llvm)
    os.environ['CL'] = (os.environ.get('CL', '') + ' /D_ALLOW_COMPILER_AND_STL_VERSION_MISMATCH').strip()
    clang_cl = a.llvm / 'bin/clang-cl.exe'
    lld_link = a.llvm / 'bin/lld-link.exe'
    deps = work / 'deps'
    build_dependencies(work, deps, dict(os.environ, CC=str(clang_cl), CXX=str(clang_cl)),
                       [f'-DCMAKE_LINKER={lld_link}', '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL',
                        '-DCMAKE_POLICY_DEFAULT_CMP0091=NEW'])
    system = [x for x in llvm.query('--system-libs') if x != 'libxml2s.lib']
    sources, includes = lifter_tree(work, a.remill)
    objects = work / 'objects'
    objects.mkdir(exist_ok=True)
    base = ['/nologo', '/std:c++20', '/O2', '/EHsc', '/MD', '/GR', '/w', f'/I{a.llvm / "include"}', '/DNOMINMAX',
            '/D_CRT_SECURE_NO_WARNINGS', '/DWIN32_LEAN_AND_MEAN', '/DNDEBUG']
    flags = [*base, *[f'/I{p}' for p in includes], f'/I{deps / "include"}', '/DGLOG_NO_ABBREVIATED_SEVERITIES',
             '/DGFLAGS_IS_A_DLL=0', '/DGLOG_STATIC_DEFINE', '/DGOOGLE_GLOG_DLL_DECL=', *[f'/D{d}' for d in REMILL_DEFINES]]

    def compile_one(item):
        index, source = item
        obj = objects / f'{index:03d}-{source.stem}.obj'
        run([clang_cl, *flags, '/c', source, f'/Fo{obj}'])
        return obj

    def link(name, objs, components, extra=()):
        run([lld_link, '/nologo', f'/OUT:{out / (name + ".exe")}', *objs, *extra, f'/LIBPATH:{a.llvm / "lib"}',
             *llvm.libs(*components), *system, 'shlwapi.lib', 'dbghelp.lib', 'msvcrt.lib', 'msvcprt.lib'])

    link('lift', compile_all(compile_one, sources, a.jobs),
         ('core', 'irreader', 'bitreader', 'bitwriter', 'linker', 'passes', 'transformutils', 'support'),
         [deps / 'lib/glog.lib', *sorted((deps / 'lib').glob('gflags*.lib'))[:1]])
    for name, source, components in (('poll', RECOMPILER / 'poll_instrument.cpp', ('core', 'irreader')),
                                     ('coff', RECOMPILER / 'web/coff.cpp', ('x86codegen', 'x86asmparser', 'irreader', 'passes'))):
        obj = objects / f'{name}.obj'
        run([clang_cl, *base, '/c', source, f'/Fo{obj}'])
        link(name, [obj], components)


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
        (build_cross if a.host else build_windows if WINDOWS else build_posix)(a, out, work)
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
    tools = {name: digest(out / (name + suffix)) for name in ('lift', 'poll', 'coff', 'ld') if (out / (name + suffix)).exists()}
    (out / 'tools.json').write_text(json.dumps({
        'format': 1, 'host': f'{platform.system()}-{platform.machine()}'.lower(), 'remill': REMILL[1],
        'tools': tools}, indent=2, sort_keys=True) + '\n')
    print(out)


if __name__ == '__main__':
    main()
