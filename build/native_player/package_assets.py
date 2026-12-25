"""Prepare the desktop player's assets from the supplied game APK."""
from pathlib import Path, PurePosixPath
import os
import shutil
import sys
from zipfile import ZipFile
import hashlib
import json

sys.path.insert(0, str(Path(__file__).resolve().parent))
from desktop_bundles import UnityPy, convert_texture
from desktop_shader import convert as convert_shader


def copy_asset(source, destination):
    # Python's Windows copy2 calls CopyFile2, which older Wine prefixes stub.
    destination = shutil.copyfile(source, destination)
    shutil.copystat(source, destination)
    return destination


def convert_asset(raw, platform, data, japanese):
    if raw[8:12] != b'\0\0\0\x15' or raw[20:31] != b'2019.4.29f1':
        return raw
    asset = UnityPy.load(raw).file
    changed = False
    for obj in asset.objects.values():
        if obj.type.name in ('Texture2D', 'Cubemap'):
            if convert_texture(obj.read()):
                changed = True
        elif obj.type.name == 'Shader':
            shader = obj.read()
            if shader.platforms == [9] and shader.m_ParsedForm.m_Name != 'Hidden/VideoDecodeAndroid':
                convert_shader(shader)
                changed = True
        elif obj.type.name == 'BuildSettings':
            tree = obj.read_typetree()
            tree['m_GraphicsAPIs'] = [17]
            obj.save_typetree(tree)
            changed = True
        elif obj.type.name == 'PlayerSettings':
            tree = obj.read_typetree()
            tree.update(resizableWindow=True, allowFullscreenSwitch=True, productName='Nier Reincarnation',
                        defaultScreenWidth=1600, defaultScreenHeight=900, androidUseSwappy=False)
            if japanese:
                # Unity keys PlayerPrefs by company and product, outside the
                # install. Keep the window title, but never inherit Global
                # language, login or tutorial settings. The native player
                # reads app.info before the serialized settings are loaded.
                tree['companyName'] += ' (JP)'
                (data/'app.info').write_text(
                    tree['companyName'] + '\n' + tree['productName'], encoding='utf-8', newline='\n')
            obj.save_typetree(tree)
            changed = True
    if changed:
        asset._m_target_platform = platform
        return asset.save()
    # Preserve the object layout of platform-independent levels and prefabs.
    if raw[31:36] == b'\0\x0d\0\0\0':
        return raw[:32] + platform.to_bytes(4, 'little') + raw[36:]
    return raw


def with_progress(items, phase, progress):
    last = -1
    for i, item in enumerate(items):
        if progress:
            percent = i * 100 // len(items)
            if percent != last:
                progress(phase, percent)
                last = percent
        yield item
    if progress:
        progress(phase, 100)


# By itself the engine works on its jobs with a thread for every processor. The game's frame has only a few
# tiny jobs, and waking a crowd for them costs more than it saves: with two threads a frame is done sooner.
JOB_WORKERS = b'job-worker-count=2\n'


def stage(apk, folder, metadata, *, linux=False, japanese=False, progress=None):
    root = folder.resolve()
    directories = set()

    def ensure_directory(path):
        if path not in directories:
            path.mkdir(parents=True, exist_ok=True)
            directories.add(path)

    data = folder/'Reincarnation_Data' if linux else folder/'game/WindowsPlayer_Data'
    platform = 24 if linux else 19
    assets = folder/'data/apk-assets'
    native = data/'Native' if linux else folder/'data/native'
    for target in (data, assets, native):
        ensure_directory(target)
    with ZipFile(apk) as z:
        for entry in with_progress(z.infolist(), 'extract', progress):
            if entry.is_dir():
                continue
            path = PurePosixPath(entry.filename)
            if linux and path.parts[:1] == ('assets',) and path.parts[1:2] != ('bin',):
                if path.suffix == '.dex':
                    continue
                target = (data/'StreamingAssets').joinpath(*path.parts[1:])
            elif path.parts[:1] == ('assets',):
                target = assets.joinpath(*path.parts[1:])
            elif entry.filename == 'lib/arm64-v8a/libil2cpp.so' or (not linux and entry.filename == 'lib/arm64-v8a/libunity.so'):
                target = native/path.name
            else:
                continue
            if not target.resolve().is_relative_to(root):
                raise ValueError(f'Invalid asset path {path}')
            ensure_directory(target.parent)
            with z.open(entry) as source, target.open('wb') as out:
                shutil.copyfileobj(source, out)
    # Android's serialized data can be split into numbered pieces.
    android = assets/'bin/Data'
    files = [file for file in android.rglob('*') if file.is_file()]
    for file in with_progress(files, 'convert', progress):
        dest = data/file.relative_to(android)
        ensure_directory(dest.parent)
        if file.suffix.startswith('.split') and file.suffix[6:].isdigit():
            if file.suffix != '.split0':
                continue
            dest = dest.with_suffix('')
            base = file.with_suffix('')
            pieces = sorted(file.parent.glob(base.name+'.split*'), key=lambda p:int(p.suffix[6:]))
            if [p.suffix for p in pieces] != [f'.split{i}' for i in range(len(pieces))]:
                raise ValueError(f'Incomplete split file {base.name}')
            raw = b''.join(piece.read_bytes() for piece in pieces)
        else:
            raw = file.read_bytes()
        if not linux and dest == data/'boot.config':
            raw = raw.rstrip(b'\n') + b'\n' + JOB_WORKERS
        # Keep the APK copy intact and write the desktop file only once.
        dest.write_bytes(convert_asset(raw, platform, data, japanese))
    (data/'Managed/Metadata/global-metadata.dat').write_bytes(metadata)
    if linux:
        return
    # The Android IL2CPP backend opens these through its mounted private
    # storage. The Windows player does not perform Android's first-run copy.
    shutil.copytree(data/'Managed', folder/'data/storage/files/il2cpp', dirs_exist_ok=True, copy_function=copy_asset)
    # Keep the original APK available to the Android asset manager.
    packaged = folder/'data/game-sound.apk'
    if apk.resolve() != packaged.resolve():
        copy_asset(apk, packaged)
    emblem = folder/'game/portable-emblem.json'
    if emblem.is_file():
        from header_emblem import image_bytes
        recipe = json.loads(emblem.read_text())
        png = image_bytes(data)
        if len(png) != recipe['size'] or hashlib.sha256(png).hexdigest() != recipe['sha256']:
            raise ValueError("The Bunker header sprite differs from the selected game build")
        with (folder/'game/GameAssembly.dll').open('r+b') as dll:
            dll.seek(recipe['offset'])
            if dll.read(len(png)) != bytes(len(png)):
                raise ValueError("Invalid Bunker header placeholder")
            dll.seek(recipe['offset'])
            dll.write(png)


if __name__ == '__main__':
    if len(sys.argv) < 4 or sys.argv[4:] not in ([], ['--jp']):
        sys.exit('Usage: package_assets.py APK FOLDER METADATA [--jp]')

    def report(phase, percent):
        print(phase, percent, flush=True)

    stage(Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]).read_bytes(), japanese=sys.argv[4:] == ['--jp'],
          progress=report if os.environ.get('REINCOMP_INSTALL_PROGRESS') == '1' else None)
