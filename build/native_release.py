"""Assemble the playable native Windows directory from the user's inputs."""
import ctypes
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
NATIVE = ROOT/'build/native_player'
MASTER = '20240404193219.bin.e'
MASTER_HASH = '60555788242de9a0580b0d86f6d109d67bd9cabd16d7bcda9b9a99745f270778'
UNITY_FILES = (
    ('WindowsPlayer.exe', 'WindowsPlayer.exe', '4d9db0c89373dea23d8c976ef7c302910979656aacd4df86e156e6d07ddaf48d'),
    ('UnityPlayer.dll', 'UnityPlayer.dll', '2c0409bc76f3c69f741a94e0bc8c167ecab231dfc1a62f7c20e5ca8160d781d5'),
    ('Data/Resources/unity default resources', 'WindowsPlayer_Data/Resources/unity default resources',
     '28f34dd870e9ef576828fca791d86a90f932a3d6814b947dc191fbed2354b888'),
)


def digest(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream,'sha256').hexdigest()


def run(*args, **kwargs):
    subprocess.run(list(map(str, args)), check=True, **kwargs)


def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    obj = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(obj)
    return obj


def verify_bunker(bunker, pin=None):
    """Check the exact source revision even when several checkouts share VERSION."""
    pin = pin or json.loads((ROOT/'bunker.lock.json').read_bytes())['bunker']
    if 'v' + (bunker/'VERSION').read_text().strip() != pin['release']:
        raise ValueError('Bunker version differs from bunker.lock.json')
    if (bunker/'.git').exists():
        revision = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=bunker, text=True).strip()
        if revision != pin['commit']:
            raise ValueError(f"Bunker {revision} differs from pinned commit {pin['commit']}")
    return bunker


def pinned_bunker(work, given=None, offline=False):
    """Use the matching checkout locally, or fetch the exact commit in a revision-keyed cache."""
    pin = json.loads((ROOT/'bunker.lock.json').read_bytes())['bunker']
    if given:
        return verify_bunker(given.resolve(), pin)
    if configured := os.environ.get('BUNKER_CHECKOUT'):
        return verify_bunker(Path(configured).resolve(), pin)
    cached = work/('bunker-' + pin['commit'])
    sibling = ROOT.parent/'bunker'
    if (sibling/'.git').exists():
        try:
            return verify_bunker(sibling, pin)
        except ValueError:
            pass
    if (cached/'.git').exists():
        return verify_bunker(cached, pin)
    if offline:
        raise ValueError('Supply the matching prepared Bunker checkout with --bunker or BUNKER_CHECKOUT')
    work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=work) as tmp:
        checkout = Path(tmp)/'source'
        run('git', 'init', checkout)
        run('git', 'config', 'core.autocrlf', 'false', cwd=checkout)
        run('git', 'remote', 'add', 'origin', pin['repository'], cwd=checkout)
        run('git', 'fetch', '--depth=1', 'origin', pin['commit'], cwd=checkout)
        run('git', 'checkout', '--detach', 'FETCH_HEAD', cwd=checkout)
        verify_bunker(checkout, pin)
        checkout.rename(cached)
    return cached


def archive_server_source(a, bunker, work, go):
    """Prepare the pinned Go module shared by Bunker's server and Archive."""
    server = bunker/'server'
    if (server/'gen/proto/gacha.pb.go').is_file() and (server/'mobile').is_dir():
        return server
    if a.no_download and not (server/'mobile').is_dir():
        raise ValueError('Supply a prepared Bunker server checkout with --bunker for an offline build')
    if a.bunker or bunker.resolve() == (ROOT.parent/'bunker').resolve():
        # Generate missing sources in our cache, never in the developer checkout.
        copy = work/('bunker-build-source-'+json.loads((ROOT/'bunker.lock.json').read_bytes())['bunker']['commit'])
        if not copy.exists():
            run('git', 'clone', '--config', 'core.autocrlf=false', '--no-hardlinks', bunker, copy)
        bunker = verify_bunker(copy)
        server = bunker/'server'
    if not (server/'mobile').is_dir():
        run('git','submodule','update','--init','--recursive', *(['--no-fetch'] if a.no_download else []), cwd=bunker)
        # Bunker runs git archive and git apply in its own subprocesses. Keep
        # their Go and embedded SQL output identical on every Windows checkout.
        git_env = os.environ.copy()
        index = int(git_env.get('GIT_CONFIG_COUNT', '0'))
        git_env.update(GIT_CONFIG_COUNT=str(index+1))
        git_env[f'GIT_CONFIG_KEY_{index}'] = 'core.autocrlf'
        git_env[f'GIT_CONFIG_VALUE_{index}'] = 'false'
        run(sys.executable, '-X', 'utf8', '-c',
            'import runpy,sys; from pathlib import Path; sys.path.insert(0,str(Path(sys.argv[1]).parent)); '
            'runpy.run_path(sys.argv[1],run_name="__main__")', bunker/'scripts/prepare.py', cwd=bunker, env=git_env)
    if not (server/'gen/proto/gacha.pb.go').is_file():
        protoc = shutil.which('protoc')
        if not protoc:
            raise ValueError('Install protoc on PATH, or supply a prepared Bunker server with --bunker')
        env = os.environ.copy()
        plugins = work/'proto-tools'
        plugins.mkdir(exist_ok=True)
        env['GOBIN'] = str(plugins)
        if a.no_download:
            env['GOPROXY'] = 'off'
            env['GOTOOLCHAIN'] = 'local'
        for name, pkg in [('protoc-gen-go','google.golang.org/protobuf/cmd/protoc-gen-go@v1.36.11'),
                          ('protoc-gen-go-grpc','google.golang.org/grpc/cmd/protoc-gen-go-grpc@v1.6.1')]:
            if not (plugins/(name+'.exe')).exists() and not shutil.which(name):
                run(go,'install',pkg,env=env)
        env['PATH'] = str(plugins)+os.pathsep+env['PATH']
        manifest = (server/'Makefile').read_text(encoding='utf-8').splitlines()
        protos, = [line.partition('=')[2].split() for line in manifest if line.startswith('PROTO_USED =')]
        run(protoc, '-I', '.', *protos, '--go_out=.', '--go_opt=module=lunar-tear/server',
            '--go-grpc_out=.', '--go-grpc_opt=module=lunar-tear/server', cwd=server, env=env)
    return server


def patch_runtime_library(image, bunker, work, cxx, region='global'):
    """Apply Bunker's regional fixes to the input of the recompiler."""
    mobile = bunker/'android/app/src/main/cpp'
    helper = work/'bunker-library-patches.dll'
    cc = cxx.with_name(cxx.name.replace('g++','gcc'))
    run(cc, '-std=c11','-O2','-shared','-static','-I'+str(mobile),
        *(['-DREINCOMP_JP'] if region == 'jp' else []),
        NATIVE/'bunker-library-patches.c', *(mobile/(name+'.c') for name in
        ('text_buffer','remain_days','gimmick_capacity','camera_edge')), '-o', helper)
    # In both SHA-verified ELF files the executable segment is addressed at
    # its file offset. The upstream modules verify every original instruction.
    library = ctypes.CDLL(str(helper))
    try:
        apply = library.apply_bunker_library_patches
        apply.argtypes = [ctypes.POINTER(ctypes.c_ubyte)]
        apply.restype = ctypes.c_char_p
        patched = bytearray(image)
        failure = apply((ctypes.c_ubyte * len(patched)).from_buffer(patched))
        if failure:
            raise ValueError(f'Bunker code patch did not match: {failure.decode()}')
        return patched
    finally:
        # The caller can retry or remove its build directory in this process.
        from _ctypes import FreeLibrary
        FreeLibrary(library._handle)


def prepare_story_challenges(app):
    # Bunker has the fixed-party rule. The launcher runs this before the server starts (story_enemies.go).
    shutil.copy2(NATIVE/'migrate_story_enemies.py', app)


def prepare_content(app):
    require_shared(app, 'japanese_campaigns.json', 'patcher/patch_masterdata.py',
                   'patcher/master_digest.py', 'variation_runs.json', 'variation_levels.json')


def require_shared(root, *files):
    missing = [name for name in files if not (root/name).is_file()]
    if missing:
        raise ValueError(f"Prepare the pinned Bunker checkout first. Missing {', '.join(missing)}")


def prepare_archive_3d(app):
    require_shared(app, 'archive/draws.json', 'archive/static/studio.js', 'archive/static/weapons.js')


def prepare_desktop_app(app):
    require_shared(app, 'input_bindings.py', 'bunker_http/static.py', 'external_mods/bundles.py',
                   'external_mods/game.py', 'external_mods/tables.py')
    prepare_desktop_cursor(app)
    prepare_archive_3d(app)
    prepare_story_challenges(app)
    prepare_content(app)
    prepare_timeline(app)


def controller_patch(folder, patch):
    run('git', '-c', 'core.autocrlf=false', 'apply', '--no-index', '--ignore-space-change',
        NATIVE/patch, cwd=folder,
        env={**os.environ, 'GIT_CEILING_DIRECTORIES': str(folder.resolve().parent)})


def prepare_native_movement(app, *catalogues):
    """Keep Bunker's controller page and both save routes in sync with the player."""
    if 'DEFAULTS["native_movement"] = "on"' not in (app/'android_controller.py').read_text(encoding='utf-8'):
        controller_patch(app, 'native-movement.patch')
    for catalogue in (app/'bunker_en.json', *catalogues):
        if not catalogue.is_file():
            continue
        source = catalogue.read_text(encoding='utf-8')
        updated = source.replace('D-pad walks on the field. Starts off.', 'D-pad walks on the field. Enabled by default.')
        if updated != source:
            catalogue.write_text(updated, encoding='utf-8', newline='\n')


def page_transition(static):
    """The next page comes in over the previous one, and a first page arrives by itself, until the
    pinned Bunker has it."""
    style, script = static/'css/visual.css', static/'js/appearance.js'
    css, js = style.read_text(encoding='utf-8'), script.read_text(encoding='utf-8')
    if 'v-arrive' in css:
        return
    old = ('/* Retain the previous frame until the new document is painted. An opaque\n'
           '   swap avoids the white midpoint of a crossfade in embedded browsers. */\n'
           '@view-transition {navigation:auto}\n'
           '::view-transition-group(root),::view-transition-old(root),::view-transition-new(root) '
           '{animation:none;mix-blend-mode:normal}\n')
    at = '  window.BunkerAppearance = {apply, toggleTheme, motion, store, beforeShow};\n'
    if css.count(old) != 1 or js.count(at) != 1:
        raise ValueError('Bunker visual.css or appearance.js changed where pages give way to each other')
    style.write_text(css.replace(old, (NATIVE/'page-transition.css').read_text(encoding='utf-8')),
                     encoding='utf-8', newline='\n')
    script.write_text(js.replace(at, (NATIVE/'page-transition.js').read_text(encoding='utf-8') + at),
                      encoding='utf-8', newline='\n')


def prepare_timeline(app, web_root=None):
    require_shared(app, 'archive/static/programme.js')
    require_shared(web_root or app, 'web/static/js/run-timeline.js', 'web/static/css/run-timeline.css')
    static = (web_root or app)/'web/static'
    page_transition(static)
    # The Mods page's switches side by side on a wide window, until the pinned Bunker has it.
    mods = static/'css/mods.css'
    css = mods.read_text(encoding='utf-8')
    if 'min-width:1180px' not in css:
        mods.write_text(css.rstrip('\n') + '\n' + (NATIVE/'mods-wide.css').read_text(encoding='utf-8'),
                        encoding='utf-8', newline='\n')
    # A running bar on a texture pack's row while the server changes it, until the pinned Bunker has it.
    script, style = static/'js/textures.js', static/'css/textures.css'
    js, at = script.read_text(encoding='utf-8'), '  function confirmation(b,description,name,mode,active){\n'
    if 'tx-working' not in js:
        if js.count(at) != 1:
            raise ValueError('Bunker textures.js changed where a pack is confirmed')
        script.write_text(js.replace(at, (NATIVE/'pack-wait.js').read_text(encoding='utf-8') + at),
                          encoding='utf-8', newline='\n')
        style.write_text(style.read_text(encoding='utf-8').rstrip('\n') + '\n'
                         + (NATIVE/'pack-wait.css').read_text(encoding='utf-8'), encoding='utf-8', newline='\n')
    # Moving sideways through the chart with the wheel or a drag, until the pinned Bunker has it.
    script, style = static/'js/run-timeline.js', static/'css/run-timeline.css'
    source = script.read_text(encoding='utf-8')
    if 'rt-dragging' in source:
        return
    at = '    const observer=new ResizeObserver(()=>{\n'
    if source.count(at) != 1:
        raise ValueError('Bunker run-timeline.js changed at its ResizeObserver')
    script.write_text(source.replace(at, (NATIVE/'timeline-scroll.js').read_text(encoding='utf-8') + at),
                      encoding='utf-8', newline='\n')
    style.write_text(style.read_text(encoding='utf-8') + '.rt-dragging {cursor:grabbing;user-select:none}\n'
                     '.rt-dragging * {cursor:grabbing}\n', encoding='utf-8', newline='\n')


def prepare_desktop_cursor(app):
    """Add the PC-only settings after the shared controller editor is present."""
    prepare_native_movement(app)
    for marker, patch in (('pods.controller.setting.gamepad', 'gamepad.patch'),
                          ('import desktop_cursor', 'desktop-cursor.patch'),
                          ('background_gamepad', 'background-gamepad.patch')):
        if marker in (app/'android_controller.py').read_text(encoding='utf-8'):
            continue
        controller_patch(app, patch)
        if patch == 'desktop-cursor.patch':
            # Bunker sorts its imports differently across versions, so the
            # import goes in by hand rather than as patch context.
            controller = app/'android_controller.py'
            text = controller.read_text(encoding='utf-8')
            assert text.count('\nimport input_bindings\n') == 1, 'android_controller.py imports changed'
            controller.write_text(text.replace('\nimport input_bindings\n',
                                               '\nimport desktop_cursor\nimport input_bindings\n'),
                                  encoding='utf-8', newline='\n')
    shutil.copy2(NATIVE/'desktop_cursor.py', app)
    shutil.copy2(NATIVE/'desktop-cursor.html', app/'web/templates')
    for ext in ('js', 'css'):
        shutil.copy2(NATIVE/f'desktop-cursor.{ext}', app/'web/static'/ext)


def prepare_windows_pod_files(pods, bunker, offline=False):
    from webview2 import bootstrapper
    bootstrapper(pods, offline=offline)
    # Keep the packaged Python runtime and wheels, and take the app itself
    # from the same prepared Bunker checkout as the Windows server.
    app = pods/'app'
    shutil.copytree(bunker/'android/app/src/main/python', app, dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns('__pycache__', '*.py[co]'))
    prepare_desktop_app(app)
    version = pods/'VERSION'
    with version.open('rb') as stream:
        previous = stream.readline()
        packages = stream.read()
    if not previous.startswith(b'Bunker '):
        raise ValueError('Unexpected Pod Programs version file')
    version.write_bytes(b'Bunker '+(bunker/'VERSION').read_bytes().strip()+b'\n'+packages)
    # Windows _commit needs a writable descriptor, including when the bytes
    # were just written by copyfile. Keep Bunker's fsync before each replace.
    for name, files in [('android_patcher.py', ('backup', 'candidate')), ('android_runtime.py', ('stage',))]:
        path = app/name
        source = path.read_text(encoding='utf-8')
        updated = source
        for file in files:
            original = f'with {file}.open("rb") as handle:'
            writable = f'with {file}.open("r+b") as handle:'
            if updated.count(original) + updated.count(writable) != 1:
                raise ValueError(f'The pinned Bunker {name} file flush changed')
            updated = updated.replace(original, writable)
        if source != updated:
            path.write_text(updated, encoding='utf-8')
    add_desktop_pages(app)


def add_desktop_pages(app):
    """Adapt the packaged Pod Programs pages for both desktop players."""
    run(sys.executable, NATIVE/'startup_backport.py', app)
    templates = app/'web/templates'
    shutil.copy2(NATIVE/'desktop-display.html', templates)
    add_mod_pages(app)
    adapt_desktop_archive(app)


def add_mod_pages(app):
    require_shared(app, 'web/static/external-mods.css', 'web/static/external-mods.js')
    if '<nav class="mod-sources"' not in (app/'web/templates/base.html').read_text(encoding='utf-8'):
        raise ValueError('The prepared Bunker app lacks the shared Mods navigation')


def adapt_desktop_archive(app):
    templates = app/'web/templates'
    # The launcher's home page and the in-game Bunker already open the Archive.
    # Releases before 0.6.1 also put an untranslated Archive link in the Pod
    # Programs menu; a kit built from one of them still carries it.
    base = templates/'base.html'
    source = base.read_text(encoding='utf-8')
    link = '<a href="/bunker/archive">Archive</a>\n    '
    if link in source:
        base.write_text(source.replace(link, '', 1), encoding='utf-8')
    # Pod Programs links into the Archive with "bunker-archive:" + a path (the
    # timeline, and the Content section's costumes and weapons since Bunker 1.15):
    # on the desktop the Archive is served at /bunker/archive.
    patcher = templates/'patcher.html'
    page = patcher.read_text(encoding='utf-8').replace('"bunker-archive:" + ', '"/bunker/archive" + ')
    if 'bunker-archive:' in page:
        raise ValueError('Pod Programs links to the Archive in a way the desktop pages do not rewrite')
    patcher.write_text(page, encoding='utf-8')


def server_overlay(source, work):
    """All gameplay, content, imports and translations are owned by Bunker."""
    require_shared(source, 'internal/translation/map_news.go', 'internal/translation/summon_art.go',
                   'internal/masterdata/bunker_japanese.go', 'internal/gacha/bunker_all_in_one.go',
                   'internal/masterdata/bunker_hidden_stories.go', 'mobile/add_players.go',
                   'mobile/resource_workers.go', 'mobile/unityasset/humanoid.go')
    # Desktop support and license pages link to the player and its bundled licenses.
    octo = (source/'internal/service/octo.go').resolve()
    return {octo: patched_go_file(octo, NATIVE/'desktop-static-pages.patch', work/'web-overlay'),
            octo.with_name('desktop_pages.go'): NATIVE/'server/desktop_pages.go',
            octo.with_name('desktop_pages_test.go'): NATIVE/'tests/desktop_pages_test.go'}


def windows_server_overlay(source, work):
    return windows_archive_overlay(source, work, server_overlay(source, work))


def build_windows_server(go, source, work, destination, env):
    overlay = windows_server_overlay(source, work)
    release = json.loads((ROOT/'bunker.lock.json').read_text())['bunker']['release'].removeprefix('v')
    flags = '-s -w -X lunar-tear/server/internal/bunkerversion.Version='+release
    run(go, 'build', '-trimpath', '-buildvcs=false', '-overlay='+str(overlay), '-ldflags='+flags,
        '-o', destination.resolve(), './cmd/bunker-server', cwd=source, env={**env, 'CGO_ENABLED': '0'})


def patched_go_file(original, patch, scratch):
    return patched_sources([original], patch, scratch)[original]


def patched_sources(originals, patch, scratch, strip=1):
    scratch = scratch.resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    patched = {original: scratch/original.name for original in originals}
    for original, target in patched.items():
        target.write_text(original.read_text(encoding='utf-8'), encoding='utf-8', newline='\n')
    run('git', '-c', 'core.autocrlf=false', 'apply', '--no-index', f'-p{strip}', patch, cwd=scratch,
        env={**os.environ, 'GIT_CEILING_DIRECTORIES': str(scratch.parent)})
    return patched


def overview_overlay(source, work):
    require_shared(source, 'mobile/overview/builder_install.go', 'mobile/overview/builder_profiles.go',
                   'internal/masterdata/memorydb/table_digest.go')
    return {}


def windows_archive_overlay(source, work, extra=None):
    require_shared(source, 'mobile/resource_workers.go', 'mobile/unityasset/humanoid.go')
    replacements = {**overview_overlay(source, work), **(extra or {})}
    overlay = (work/('windows-server-overlay.json' if extra else 'windows-archive-overlay.json')).resolve()
    overlay.write_text(json.dumps({'Replace': {str(k): str(v) for k,v in replacements.items()}}), encoding='utf-8')
    return overlay


def archive_sources(server):
    # Earlier Bunker releases still serve the original setup page.
    files = [NATIVE/'archive_media.go', NATIVE/'resource_archive.go']
    if (server/'mobile/overview.go').is_file():
        files.append(NATIVE/'archive_overview.go')
    return files


def build_archive_helper(go, source, work, game, env):
    overlay = windows_archive_overlay(source, work)
    run(go, 'build', '-trimpath', '-overlay='+str(overlay), '-o', game/'archive-media.exe',
        *archive_sources(source), cwd=source, env=env)


def build_player_entry(cxx, original, destination, work):
    # Keep the verified Unity manifest, version information and icon groups.
    # The existing branding step still applies the APK's icons afterwards.
    resources = work/'player-resources.o'
    windres = cxx.with_name(cxx.name.replace('g++', 'windres'))
    run(windres, '-J', 'coff', '-O', 'coff', '-i', original, '-o', resources)
    # The linker embeds the output filename in the GPU-selection export table.
    entry = work/'player-entry.exe'
    run(cxx, '-std=c++17', '-O2', '-static', '-municode', '-mwindows', '-Wl,--no-insert-timestamp',
        NATIVE/'player-entry.cpp', resources, '-lsynchronization', '-o', entry)
    if entry.resolve() != destination.resolve():
        shutil.copyfile(entry, destination)


SOFTWARE_RENDERER = ('opengl32.dll', 'libgallium_wgl.dll')


def software_renderer(folder, downloads, given=None, offline=False):
    """Put Mesa's llvmpipe OpenGL (opengl32.dll and libgallium_wgl.dll) in FOLDER/game/software and
    its licence in FOLDER/licenses. Accept only complete pairs pinned in release.lock.json.
    An explicit input overrides the previous kit's DLLs, including on a rebuild. The launcher places them
    beside the player only when Pod Programs > Display > Renderer is Software (launcher/renderer.go)."""
    pin = json.loads((ROOT/'release.lock.json').read_text())['mesa_llvmpipe']
    wanted = {Path(member).name: sha for member, sha in pin['files'].items()}
    def hashes(source):
        return {name: digest(source/name) for name in SOFTWARE_RENDERER if (source/name).is_file()}

    game = folder/'game'/'software'
    source = given if given is not None else game
    if hashes(source) not in (wanted, pin['srgb']['files']):
        if given is not None:
            raise ValueError(f'{given} does not contain a pinned Mesa DLL pair (--software-renderer)')
        source = None
    if source is None:
        if offline:
            raise ValueError('Software rendering needs the pinned '+', '.join(wanted)+' (--software-renderer)')
        archive = downloads/pin['url'].rsplit('/', 1)[1]
        if not archive.is_file() or digest(archive) != pin['sha256']:
            print(f'== Downloading {archive.name}', flush=True)
            downloads.mkdir(parents=True, exist_ok=True)
            part = archive.with_name(archive.name+'.part')
            from urllib.request import Request, urlopen
            with urlopen(Request(pin['url'], headers={'User-Agent': 'reincomp-build'})) as response, part.open('wb') as out:
                shutil.copyfileobj(response, out)
            if digest(part) != pin['sha256']:
                part.unlink()
                raise ValueError(f'{archive.name} is not the Mesa build pinned in release.lock.json')
            part.replace(archive)
        # bsdtar (Windows 10's tar.exe, macOS's tar) reads 7-Zip archives.
        unpacked = downloads/'mesa-llvmpipe'
        shutil.rmtree(unpacked, ignore_errors=True)
        unpacked.mkdir(parents=True)
        run('tar', '-xf', archive, '-C', unpacked, *pin['files'])
        source = unpacked/Path(next(iter(pin['files']))).parent
        if hashes(source) != wanted:
            raise ValueError('The Mesa archive does not hold the pinned '+', '.join(wanted))
    if source.resolve() != game.resolve():
        game.mkdir(parents=True, exist_ok=True)
        for name in wanted:
            shutil.copy2(source/name, game/name)
    (folder/'licenses').mkdir(parents=True, exist_ok=True)
    shutil.copy2(ROOT/'third_party/mesa/LICENSE.txt', folder/'licenses/LICENSE.mesa.txt')
    return game


def prepare(a, folder, work, server, deps, pods, bunker, cxx):
    if digest(a.master) != MASTER_HASH:
        raise ValueError(f'Expected the original Global {MASTER} ({MASTER_HASH})')
    if a.assets.suffix.lower() not in ('.7z','.zip') or not a.assets.is_file():
        raise ValueError('--assets requires a resource dump in .7z or .zip format')
    data = folder/'data'
    game = folder/'game'
    for path in (data, game, folder/'server'):
        path.mkdir(parents=True, exist_ok=True)
    for name in ('FirebaseCppApp-9_6_0.dll','grpc_csharp_ext.x64.dll'):
        shutil.copy2(deps/name, game/name)
    for name, path in a.upscaler_runtimes.items():
        shutil.copy2(path, game/name)
    shutil.copytree(deps/'angle', game/'angle', dirs_exist_ok=True)
    shutil.copytree(deps/'licenses', folder/'licenses', dirs_exist_ok=True)
    shutil.copy2(ROOT/'LICENSE', folder/'licenses/LICENSE.reincomp.txt')
    for name in ('fidelityfx-api', 'vulkan-headers'):
        shutil.copy2(ROOT/'third_party'/name/'LICENSE.txt', folder/'licenses'/('LICENSE.'+name+'.txt'))
    shutil.copy2(ROOT/'third_party/fidelityfx-api/LICENSE-runtime.txt', folder/'licenses/LICENSE.fidelityfx-runtime.txt')
    if 'DlssBridge.dll' in a.upscaler_runtimes:
        shutil.copy2(ROOT/'third_party/dlss/LICENSE.txt', folder/'licenses/LICENSE.nvidia-dlss.txt')
    software_renderer(folder, work/'downloads', getattr(a, 'software_renderer', None), getattr(a, 'no_download', False))
    shutil.copy2(ROOT/'THIRD-PARTY.md', folder/'licenses/THIRD-PARTY.md')
    shutil.copytree(pods,folder/'pods',dirs_exist_ok=True)
    python = folder/'pods/python/python.exe'
    packages = folder/'pods/packages'
    if not (packages/'UnityPy').is_dir():
        if sys.version_info[:2] != (3,12) or sys.maxsize <= 2**32 or os.name != 'nt':
            raise ValueError('Use 64-bit Windows Python 3.12 to install the packaged converter')
        run(sys.executable, '-m', 'pip', 'install', *(['--no-index'] if a.no_download else []),
            '--no-compile', '--target', packages, 'UnityPy==1.25.4')
    run(python, '-I', '-c', 'import UnityPy; from UnityPy.export.Texture2DConverter import parse_image_data')
    run(python, '-IB', NATIVE/'prepare-common-strings.py', game/'unity-common-strings.json')
    for name in ('desktop_services.py','desktop_display.py','desktop_bundles.py','desktop_shader.py','octo_cache.py',
                 'resource_setup.py','resource-setup.html','resource-setup.css','shader_library.py','shader-bundles.txt'):
        shutil.copy2(NATIVE/name,game/name)
    go = a.go or shutil.which('go')
    if not go:
        raise ValueError('Install Go or provide --go to compile the launcher, Bunker server and Archive helper')
    server_source = archive_server_source(a, bunker, work, go)
    prepare_windows_pod_files(folder/'pods',server_source.parent,offline=a.no_download)
    run(python, '-IB', folder/'pods/app/pod_template_cache.py')
    shutil.copy2(a.master, data/'original-master.bin.e')
    patched = work/MASTER
    run(python,'-I','-X','utf8',folder/'pods/app/patcher/patch_masterdata.py','--input',a.master,'--output',patched)
    shutil.copy2(patched, data/'import-master.bin.e')
    env = os.environ.copy()
    if a.no_download:
        env.update(GOPROXY='off', GOTOOLCHAIN='local')
    packaged_server = folder/'server/bunker-server.exe'
    if server is not None:
        shutil.copy2(server, packaged_server)
    else:
        build_windows_server(go, server_source, work, packaged_server, env)
    server = packaged_server
    imported = data/'assets'
    receipt = work/'imported-assets.json'
    source = {'master':digest(patched), 'archive':digest(a.assets), 'server':digest(server)}
    revision = imported/'assets/revisions/0'
    installed = imported/'assets/release'/MASTER
    if (not receipt.is_file() or json.loads(receipt.read_text())!=source or
            not any((revision/name).is_file() for name in ('list.bin','android/list.bin')) or
            not installed.is_file() or digest(installed)!=source['master']):
        run(server,'import','-assets',imported,'-dump',a.assets,'-master',patched)
        receipt.write_text(json.dumps(source))
    notices = imported/'notices/notices.zip'
    notices.parent.mkdir(parents=True,exist_ok=True)
    if a.notices:
        shutil.copy2(a.notices,notices)
    else:
        from portable_inputs import NOTICES, download
        pinned = work/NOTICES[0]
        if a.no_download and (not pinned.is_file() or digest(pinned)!=NOTICES[1]):
            raise ValueError('Offline builds require --notices or the pinned public pack in the build cache')
        shutil.copyfile(download(work,NOTICES),notices)
    with zipfile.ZipFile(notices) as z:
        if not json.loads(z.read('notices.json'))['notices']:
            raise ValueError('Empty notice pack')
    patch = module('bunker_game_patch',bunker/'android/tools/game_patch.py')
    with zipfile.ZipFile(a.apk) as z:
        metadata = z.read('assets/bin/Data/Managed/Metadata/global-metadata.dat')
        image = z.read('lib/arm64-v8a/libil2cpp.so')
    profile = patch.identify(image,metadata,'global')
    (work/'global-metadata.dat').write_bytes(patch.patch_metadata(metadata,profile,30000))
    patched_lib = work/'il2cpp-bunker.so'
    patched_lib.write_bytes(patch_runtime_library(patch.patch_library(image,profile,30000),bunker,work,cxx))
    del image
    # Embed the same original data and the same Bunker endpoint literals as the APK build.
    run(python,'-I',NATIVE/'package_assets.py',a.apk,folder,work/'global-metadata.dat')
    player = a.unity_player
    if not player:
        player = Path(os.environ.get('ProgramFiles','C:/Program Files'))/'Unity/Hub/Editor/2019.4.29f1/Editor/Data/PlaybackEngines/WindowsStandaloneSupport/Variations/win64_nondevelopment_il2cpp'
    for name, destination, sha in UNITY_FILES:
        if not (player/name).is_file() or digest(player/name) != sha:
            raise ValueError(f'Need Unity 2019.4.29f1 Windows IL2CPP release {name}. Set --unity-player to its directory.')
        (game/destination).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(player/name, game/destination)
    build_player_entry(cxx, player/'WindowsPlayer.exe', game/'WindowsPlayer.exe', work)
    build_archive_helper(go, server_source, work, game, env)
    run(cxx, '-std=c++17', '-O2', '-static', '-municode', '-mwindows', NATIVE/'resource-window.cpp',
        ROOT/'host/bunker_view.cpp', '-lole32', '-luuid', '-lcomdlg32', '-lshell32', '-o', game/'resource-window.exe')
    if a.launcher:
        shutil.copy2(a.launcher,folder/'reincomp.exe')
    else:
        run(go,'build','-trimpath','-ldflags=-H=windowsgui','-o',folder/'reincomp.exe','.',cwd=ROOT/'launcher')
    run(python,'-I',NATIVE/'brand-player.py','--version',(ROOT/'launcher/VERSION').read_text().strip(),
        a.apk,game/'WindowsPlayer.exe',folder/'reincomp.exe')
    return patched_lib
