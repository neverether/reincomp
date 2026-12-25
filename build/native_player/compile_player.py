"""Build the Windows Unity adapters against an APK-derived link plan."""
import csv
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

from follow_path import build as follow_path, build_scroll
from header_button import adapted_source, filter_beside_rates, header_source
from liveness import build as liveness
from metadata_accessors import lower
from mod_player import stage_desktop

SOURCE = Path(__file__).resolve().parent
ROOT = SOURCE.parents[1]
WRAPS = (
    'sub_836175ec',
    'sub_82aadaa0',
    'sub_82b7b294',
    '_ZN6bunker7windows14ModuleRegistry4OpenEPKci',
    '_ZN6bunker7windows8Pthreads3RunEySt16initializer_listIyE',
    '_ZN6bunker7windows8Pthreads7InstallEv',
    '_ZN6bunker7windows10SignalHost11BindCurrentEy',
    '_ZN6recomp7Runtime9AddImportEySt8functionIFvR5StateEE',
    '_ZN6recomp21PublishGuestOverridesEv',
    # The runtime's own locks (lock-counting.h).
    'pthread_mutex_lock', 'pthread_mutex_trylock', 'pthread_mutex_unlock',
    'pthread_rwlock_rdlock', 'pthread_rwlock_wrlock', 'pthread_rwlock_tryrdlock', 'pthread_rwlock_trywrlock',
    'pthread_rwlock_unlock',
)


def run(*args):
    subprocess.run([str(v) for v in args], check=True)


def compile_player(work, dest, cxx, clang, toolchain, original, bunker, abi):
    work.mkdir(parents=True, exist_ok=True)
    dest.mkdir(parents=True, exist_ok=True)
    plan = [line.strip('"') for line in (work.parent/'build/link.rsp').read_text().splitlines()]
    flags = plan[:plan.index('-static')]
    flags.extend(['-I'+str(abi), '-I'+str(SOURCE)])
    bootstrap = work/'embedded-bootstrap.o'
    run(cxx, *flags, '-DREINCOMP_EMBEDDED_PLAYER', '-c', ROOT/'host/game_bootstrap.cpp', '-o', bootstrap)
    host = work/'runtime-host.o'
    run(cxx, *flags, '-c', SOURCE/'runtime-host.cpp', '-o', host)
    old, = [v for v in plan if v.endswith('/host/game-bootstrap.o')]
    plan[plan.index(old)] = bootstrap.as_posix()
    tools = (ROOT/'game/heads-il2cpp.txt', toolchain/'remill-lift.exe', toolchain/'poll-instrument.exe', clang)
    plan[-2:] = ['-shared', '-Wl,--exclude-all-symbols,--image-base,0x240000000',
                 '-Wl,'+','.join('--wrap='+n for n in WRAPS), host.as_posix(),
                 follow_path(work, original, tools).as_posix(), build_scroll(work, original, tools).as_posix(),
                 liveness(work, original, tools).as_posix(),
                 '-o', (dest/'GuestRuntime.dll').as_posix()]
    response = work/'runtime-link.rsp'
    response.write_text(''.join('"'+v+'"\n' for v in plan))
    run(cxx, '@'+str(response))
    run(sys.executable, SOURCE/'route-liveness-stop.py', dest/'GuestRuntime.dll', cxx.with_name('objdump.exe'))
    run(cxx, *flags, '-shared', '-static', SOURCE/'engine-calls.cpp', ROOT/'host/windows_shared_preferences.cpp',
        '-lshlwapi', '-lbcrypt', '-ladvapi32', '-lxinput9_1_0', '-ldinput8', '-ldxguid', '-lgdi32', '-lhid', '-o', dest/'EngineCalls.dll')
    compile_adapter(work, dest, cxx, flags, original, bunker, abi)
    compile_fsr(work, dest, cxx)


def compile_fsr(work, dest, cxx, link_flags=(), import_name=None):
    loader = work/(import_name or 'libvulkan-import.a')
    dlltool = cxx.with_name(cxx.name.replace('g++', 'dlltool'))
    if import_name:
        # dlltool uses the output argument to name COFF symbols. Use a stable
        # relative name so moving the checkout or build tree preserves them.
        subprocess.run([dlltool,'-d',SOURCE/'vulkan-loader.def','-l',import_name],cwd=work,check=True)
        # GNU PE ld sorts imports by the archive filename. The release put
        # Vulkan first. A numeric relative name preserves that on any drive.
        link_loader = '000-vulkan.a'
        shutil.copyfile(loader,work/link_loader)
    else:
        run(dlltool, '-d', SOURCE/'vulkan-loader.def', '-l', loader)
        link_loader = loader
    args = [cxx, '-std=c++17', '-O2', '-DNOMINMAX', '-shared', '-static',
        '-I'+str(ROOT/'third_party/fidelityfx-api'), '-I'+str(ROOT/'third_party/vulkan-headers/include'),
        *(SOURCE/name for name in ('fsr31.cpp','fsr31-interop.cpp','fsr31-camera.cpp','fsr31-pass.cpp')),
        link_loader, *link_flags, '-lopengl32', '-lgdi32', '-o', dest/'Fsr31.dll']
    subprocess.run(args,check=True,cwd=work if import_name else None)


def compile_field_vm(folder):
    """Build the field interpreter in `folder` and return its library."""
    triple = 'x86_64-pc-windows-gnu'
    # Rust writes the full paths of the crates' sources into the library. Their folder gets the same
    # name on every computer, so every computer builds the same bytes.
    crates = os.environ.get('CARGO_HOME') or Path.home()/'.cargo'
    flags = json.dumps([f'--remap-path-prefix={crates}=cargo'])
    run('cargo', 'build', '--locked', '--release', '--manifest-path', ROOT/'host/field_vm/Cargo.toml',
        '--target', triple, '--target-dir', folder, '--config', f'target.{triple}.rustflags={flags}')
    return folder/triple/'release/libreincomp_field.a'


def field_sync_libraries(cxx, library):
    # Older Rust staticlibs supply these imports. Linking them again changes
    # the adapter's import table and breaks reproduction of the pinned player.
    symbols = subprocess.check_output([cxx.with_name('nm.exe'), '-g', '-j', '--defined-only', library],
                                      stderr=subprocess.PIPE).splitlines()
    if {b'WaitOnAddress', b'WakeByAddressAll', b'WakeByAddressSingle'}.issubset(symbols):
        return []
    return ['-lkernel32', '-lsynchronization']


def compile_adapter(work, dest, cxx, flags, original, bunker, abi):
    inventory = abi/'player-apis.csv'
    source = lower((SOURCE/'runtime-adapter.cpp').read_text(), original, inventory)
    with inventory.open() as stream:
        exports = [r['windows_player_name'] for r in csv.DictReader(stream) if r['translated_entry']=='True']
    for name in exports:
        if f' {name}(' not in source and f'({name},' not in source:
            source += f'\nextern "C" __declspec(dllexport) void {name}() {{ boundary("{name}"); }}\n'
    cpp = work/'runtime-adapter.generated.cpp'
    cpp.write_text(source)
    mobile = bunker/'android/app/src/main/cpp'
    modules = []
    stage_desktop(mobile, work)
    for name in ('title_now','badge_pace','arena_season','big_hunt_season','render_pace','flying_mom',
                 'roulette_ads','bunker_button_layout','controller_rules','controller_actions','free_cam','free_cam_pose','free_cam_ui'):
        source = (work if name == 'controller_actions' or name.startswith('free_cam') else mobile)/(name+'.c')
        obj = work/(name+'.o')
        run(cxx,'-x','c','-std=gnu11','-O2','-I'+str(mobile),'-c',source,'-o',obj)
        modules.append(obj)
    # Bunker 2.5: Mama's notice dots, polled by the frame (notice_dots_tick).
    notice_dots = (mobile/'notice_dots.c').exists()
    for name in ('notice_dots', 'notice_dots_layout') if notice_dots else ():
        obj = work/(name+'.o')
        run(cxx,'-x','c','-std=gnu11','-O2','-I'+str(mobile),'-c',mobile/(name+'.c'),'-o',obj)
        modules.append(obj)
    # The frame rate overlay (Bunker's frame_stats.c), driven by the frame (frameStats).
    frame_stats = (mobile/'frame_stats.c').exists()
    for name in ('frame_stats', 'frame_stats_rules') if frame_stats else ():
        obj = work/(name+'.o')
        run(cxx,'-x','c','-std=gnu11','-O2','-I'+str(mobile),'-c',mobile/(name+'.c'),'-o',obj)
        modules.append(obj)
    # MethodInfo contains a guest address. Enter the original method through
    # the VM, and free its returned type name with the matching allocator.
    def adapted_module(name, changes, prefix='', suffix=''):
        compile_module(name, adapted_source(mobile, name, changes, prefix, suffix))

    def compile_module(name, source):
        adapted = work/(name+'.c')
        adapted.write_text(source,encoding='utf-8')
        obj = work/(name+'.o')
        region = ['-DBUNKER_GAME_REGION'] if '-DREINCOMP_JP' in flags else []
        run(cxx,'-x','c','-std=gnu11','-O2',*region,'-I'+str(mobile),'-c',adapted,'-o',obj)
        modules.append(obj)
    adapted_module('battle_mods_settings',{
        'rename(temp, path) != 0': '!MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)',
    },'#include <windows.h>\n')
    for name in ('battle_mods', 'battle_mods_ui'):
        compile_module(name, (work/(name+'.c')).read_text(encoding='utf-8'))
    # The frame drives the voice step (desktopVoiceFrame): it never starts the phones' thread and hook.
    adapted_module('voice_language_step',{})
    adapted_module('voice_language',{
        'pthread_t thread;\n    if (pthread_create(&thread, NULL, install, NULL)) return -1;\n    pthread_detach(thread);\n    return 0;':
            '(void)install;\n    return -1;  /* the desktop players drive the step from their frame */',
    })
    # A save of the Display page changes the effects while the game runs
    # (render_effects_change, native-frame-log.h): the presets' own flags are
    # kept before the first clear and put back before each later one, so an
    # effect chosen on again comes back.
    adapted_module('render_effects',{
        '((void *(*)(void *))active->pointer)(NULL)': 'il2cpp.runtime_invoke(active, NULL, NULL, NULL)',
        'free(type);': 'il2cpp_free(type);',
        'if (!effects_off) return finished = 1;': 'if (!effects_off && !desktop_kept) return finished = 1;',
        'render_effects_clear(array + 0x20, length, effects_off);':
            'desktop_keep(array + 0x20, length);\n    render_effects_clear(array + 0x20, length, effects_off);',
    },'''#include <stddef.h>
#include <stdint.h>
extern void il2cpp_free(void *);
static uint8_t *desktop_kept;
static void desktop_keep(uint8_t *entries, size_t count);
''','''
static uint8_t *desktop_from;
static size_t desktop_count;
// The four effect flags of every preset (bytes 8 to 11 of its 12).
static void desktop_keep(uint8_t *entries, size_t count) {
    if (desktop_kept && desktop_from == entries && desktop_count == count) {
        for (size_t i = 0; i < count; i++) memcpy(entries + i * 12 + 8, desktop_kept + i * 4, 4);
        return;
    }
    uint8_t *copy = malloc(count ? count * 4 : 1);
    if (!copy) return;
    for (size_t i = 0; i < count; i++) memcpy(copy + i * 4, entries + i * 12 + 8, 4);
    free(desktop_kept);
    desktop_kept = copy, desktop_from = entries, desktop_count = count;
}
// Returns 0: render_effects_apply then runs again, until it is done.
int render_effects_change(int off) {
    effects_off = off & 7;
    return finished = 0;
}
''')
    # Unity invokes Start/Update through our managed boundary. The delegate
    # held by the original button uses a registered guest callback address.
    run(dest.parent/'pods/python/python.exe', '-I', SOURCE/'header_emblem.py',
        dest/'WindowsPlayer_Data', bunker, work/'bunker_icon.h')
    filter_beside_rates(mobile, work)
    compile_module('bunker_button', header_source(mobile))
    field = compile_field_vm(work/'field-vm')
    run(cxx, *flags, '-DREINCOMP_BUNKER_MODULES', *(['-DREINCOMP_NOTICE_DOTS'] if notice_dots else []),
        *(['-DREINCOMP_FRAME_STATS'] if frame_stats else []), '-I'+str(work), '-I'+str(mobile),
        '-static', '-shared', cpp, SOURCE/'hdr-output.cpp', SOURCE/'scene-shadows.cpp', *modules, ROOT/'host/bunker_view.cpp',
        field, '-lbcrypt', '-lws2_32', '-luserenv', '-lntdll', *field_sync_libraries(cxx, field),
        '-lole32','-luuid','-lcomctl32','-lopengl32','-lgdi32','-ldxgi','-ld3d11','-ldcomp','-o',dest/'GameAssembly.dll')
