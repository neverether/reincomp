"""Check that a browser kit's player package can install: the header emblem
recipe must point at a blank placeholder in GameAssembly.dll.

The first launch writes the emblem into that placeholder. A recipe left over
from another build of the library, or a library that still holds the image,
makes every installation fail.

The kit's launcher must also be a windowed program (go build -ldflags
-H=windowsgui): a console build opens a terminal window beside the game on
every start."""
import argparse
import hashlib
import io
import json
from pathlib import Path
import re
from zipfile import ZipFile


def check_emblem(player_zip):
    with ZipFile(io.BytesIO(player_zip)) as z:
        recipe = json.loads(z.read('game/portable-emblem.json'))
        dll = z.read('game/GameAssembly.dll')
    offset, size, digest = recipe['offset'], recipe['size'], recipe['sha256']
    if not (isinstance(offset, int) and isinstance(size, int) and 0 < size and 0 <= offset <= len(dll) - size
            and dll[offset:offset + size] == bytes(size)):
        raise ValueError(f'The emblem recipe does not point at a blank placeholder in GameAssembly.dll (offset {offset})')
    for found in re.finditer(rb'\x89PNG\r\n\x1a\n', dll):
        if hashlib.sha256(dll[found.start():found.start() + size]).hexdigest() == digest:
            raise ValueError(f'GameAssembly.dll still contains the emblem image at offset {found.start()}')


def check_windowed(exe, name='launcher.exe'):
    """exe: the bytes of a Windows program. Raises unless its PE subsystem is
    Windows GUI (2); 3 is a console program."""
    pe = int.from_bytes(exe[0x3c:0x40], 'little') if exe[:2] == b'MZ' and len(exe) >= 0x40 else -1
    if pe < 0 or exe[pe:pe + 4] != b'PE\0\0' or len(exe) < pe + 0x5e:
        raise ValueError(f'{name} is not a Windows program')
    subsystem = int.from_bytes(exe[pe + 0x5c:pe + 0x5e], 'little')
    if subsystem != 2:
        raise ValueError(f'{name} is a console program (subsystem {subsystem}); build it with -ldflags -H=windowsgui')


def check_kit(kit):
    """kit: a kit directory, or the public compiler ZIP made from one."""
    if kit.is_dir():
        read = lambda name: (kit / name).read_bytes()
        check_emblem(b''.join(read(name) for name, _ in json.loads(read('player.json'))['parts']))
        if (kit / 'launcher.exe').is_file():  # assemble_kit checks before the launcher is added
            check_windowed(read('launcher.exe'))
    else:
        with ZipFile(kit) as z:
            check_emblem(b''.join(z.read(name) for name, _ in json.loads(z.read('player.json'))['parts']))
            if 'launcher.exe' in z.namelist():
                check_windowed(z.read('launcher.exe'))


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('kit', type=Path, nargs='?', help='kit directory or bunker-windows-browser-<version>.zip')
    cli.add_argument('--launcher', type=Path, help='check only this launcher EXE')
    args = cli.parse_args()
    if args.launcher:
        check_windowed(args.launcher.read_bytes(), args.launcher.name)
        print(f'{args.launcher.name} is a windowed program.')
    elif args.kit:
        check_kit(args.kit)
        print('The player package can install its header emblem, and the launcher is a windowed program.')
    else:
        cli.error('give a kit or --launcher')
