"""Add the offline, native Windows compiler to a prepared player kit."""
import hashlib
import io
import json
from pathlib import Path
import struct
import tarfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


def windows_executable(path, expected=None):
    data = path.read_bytes()
    if expected is not None and hashlib.sha256(data).hexdigest() != expected:
        raise ValueError(f'Compiler digest mismatch for {path}')
    offset = int.from_bytes(data[60:64], 'little')
    if data[:2] != b'MZ' or data[offset:offset+6] != b'PE\0\0\x64\x86' or struct.unpack_from('<H', data, offset+24)[0] != 0x20b:
        raise ValueError(f'Expected a Windows x64 executable at {path}')
    return data


def bundle_compiler(kit, index, tools, node):
    """Use a separate archive so prepared downloads never have to fetch it."""
    native = Path(__file__).resolve().parents[1]/'recompiler/native'
    manifest = json.loads((tools/'tools.json').read_bytes())
    if manifest['format'] != 1:
        raise ValueError('Unsupported native compiler version')
    members = {'game/compiler/node.exe': windows_executable(node),
               'licenses/compiler/node.txt': (node.parent/'LICENSE').read_bytes()}
    for name in ('lift', 'poll', 'coff', 'ld'):
        members[f'game/compiler/tools/{name}.exe'] = windows_executable(tools/(name+'.exe'), manifest['tools'][name])
    for name in ('llvm', 'gflags', 'glog', 'remill'):
        members[f'licenses/compiler/{name}.txt'] = (tools/'licenses'/(name+'.txt')).read_bytes()
    with tarfile.open(kit/'sources/binutils-2.46.0.tar.xz') as source:
        members['licenses/compiler/binutils.txt'] = source.extractfile('binutils-2.46.0/COPYING3').read()
    for name in ('first-launch.mjs', 'compile.mjs', 'tools.mjs', 'worker-pool.mjs'):
        members['game/compiler/native/'+name] = (native/name).read_bytes()
    plan = json.loads((kit/'game-plan.json').read_bytes())
    # Only matching, explicitly offline kits can use the Global startup
    # profile. Older worker bundles and other regions retain the full build.
    profile = json.loads((native/'profile-global.json').read_bytes())
    if (manifest.get('stagedLoader') and manifest.get('worker') == 1 and
            plan.get('region', 'global') == 'global' and plan['apkSHA256'] == profile['apk'] and
            all(index['files'][lib['heads']] == profile['heads'].get(lib['name']) for lib in plan['libraries'])):
        loader = (tools/'staged-loader.o').read_bytes()
        if hashlib.sha256(loader).hexdigest() != manifest['stagedLoader']:
            raise ValueError('Damaged staged runtime loader')
        members['game/compiler/tools/staged-loader.o'] = loader
        for name in ('profile-global.json', 'staged.mjs', 'staged-coff.mjs'):
            members['game/compiler/native/'+name] = (native/name).read_bytes()
    recipe = json.loads((kit/'link/runtime-link.json').read_bytes())
    inputs = ['apk.mjs', 'translate.mjs', 'player-methods.mjs', 'liveness-edge.mjs', 'build-objects.mjs',
              'compile-library.mjs', 'game-plan.json', 'spring_group.entries', 'aarch64.bc', 'link/runtime-link.json',
              *(lib['heads'] for lib in plan['libraries']), *('link/'+name for name in recipe['files'])]
    for name in inputs:
        data = (kit/name).read_bytes()
        if hashlib.sha256(data).hexdigest() != index['files'][name]:
            raise ValueError('Damaged compiler input '+name)
        members['game/compiler/web/'+name] = data
    config = {'files': {name:index['files'][name] for name in inputs}, 'worker':manifest.get('worker', 0)}
    members['game/compiler/web/kit.json'] = json.dumps(config, sort_keys=True).encode()
    buf = io.BytesIO()
    with ZipFile(buf, 'w') as archive:
        for name, data in sorted(members.items()):
            archive.writestr(ZipInfo(name), data, ZIP_DEFLATED, compresslevel=5)
    buf.seek(0)
    parts = []
    while block := buf.read(48*1024*1024):
        name = f'compiler.part{len(parts)+1:02d}'
        (kit/name).write_bytes(block)
        parts.append(name)
        index['files'][name] = hashlib.sha256(block).hexdigest()
    index['firstLaunchCompiler'] = {'parts':parts, 'members':sorted(members)}
