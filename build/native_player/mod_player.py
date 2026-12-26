"""Stage Bunker's native modules without changing the upstream desktop checkout."""
import os
from pathlib import Path
import shutil
import subprocess
import sys

SOURCE = Path(__file__).resolve().parent
SHARED = ('controller_actions.c', 'battle_mods.c', 'free_cam.c')


def add_player_support(folder):
    """Shared by the two desktop targets and the prepared phone source tree."""
    for name in ('external-player.h', 'external-follow.h', 'external-inertia.h', 'external-follow.inc', 'external-program.h'):
        shutil.copy2(SOURCE/name, folder/name)
    for marker, patch in [('#include "external-follow.h"', 'external-player.patch'),
                          ('external_follow_pad(', 'external-stick.patch')]:
        if marker not in (folder/'free_cam.c').read_text(encoding='utf-8'):
            subprocess.run(['git', '-c', 'core.autocrlf=false', 'apply', '--no-index',
                            SOURCE/patch], cwd=folder, check=True,
                           env={**os.environ, 'GIT_CEILING_DIRECTORIES': str(folder.resolve().parent)})
    add_story_skip(folder)
    for name in SHARED:
        if '#include "external-' not in (folder/name).read_text(encoding='utf-8'):
            raise ValueError(f'Incomplete external player support in {name}')


# Y in a story scene, on every player: the core's skip finds no button there, because the scene's SKIP
# (RecollectionMenuAction) fades out a few seconds after the last touch. Ask for the skip dialog as the
# button's own handler does (as desktop-skip.h does on Windows).
STORY_SKIP = """// Y in a story scene: its SKIP (RecollectionMenuAction, top right) fades out a few seconds after the last
// touch, and a tap in its corner first only brings it back. Ask for the skip dialog as the button's own handler
// does, while its HUD layer is in (_masterEnabled, set by In and Out), the game has not hidden skipping
// (KernelGameplay.InvisibleSkipButton) and no dialog is open (the skip question itself, for one).
static int story_skip(void) {
    static const char *const managers[] = {"CommonDialogManager", "DialogManager"};
    for (size_t i = 0; i < 2; ++i) {
        void *k = klass("Dark.View.UserInterface.Dialog", managers[i]), *manager = NULL;
        if (k && invoke(k, NULL, "get_Instance", 0, NULL, &manager) && manager &&
            number(field(manager, "_dialogs"), "_size")) return 0;
    }
    void *kernel = klass("Dark", "KernelGameplay"), *box = NULL;
    uint8_t hidden = 0;
    if (kernel && invoke(kernel, NULL, "get_InvisibleSkipButton", 0, NULL, &box) && unbox(box, &hidden, 1) && hidden) return 0;
    void *k = klass("Dark.View.HeadUpDisplay.Mission", "RecollectionMenuAction");
    void *found = k ? instances("Dark.View.HeadUpDisplay.Mission", "RecollectionMenuAction") : NULL;
    uintptr_t n = found ? api.array_length(found) : 0;
    for (uintptr_t i = 0; i < n; ++i) {
        void *menu = item(found, i);
        if (flag(menu, "_masterEnabled") && invoke(k, menu, "OnTapMenuButton", 0, NULL, NULL)) return 1;
    }
    return 0;
}
"""


def add_story_skip(folder):
    """Bunker's controller core (controller_actions.c), staged for any player."""
    path = folder/'controller_actions.c'
    source = path.read_text(encoding='utf-8')
    if 'static int story_skip(void)' in source:
        return
    for before, after in (('static void act(int action, Touch *t) {', STORY_SKIP + 'static void act(int action, Touch *t) {'),
                          ('    case PAD_ACT_SKIP: skip(t); break;',
                           '    case PAD_ACT_SKIP: if (!skip(t)) traced("story skip", story_skip()); break;')):
        if source.count(before) != 1:
            raise ValueError(f'Bunker controller_actions.c changed at {before!r}')
        source = source.replace(before, after)
    path.write_text(source, encoding='utf-8', newline='\n')


def skip_destroyed_badges(folder):
    """The header outlives its badges in the field. A destroyed badge throws an exception when it is asked
    for its object, which happened on every frame there. Ask only a live one (m_CachedPtr is cleared then)."""
    path = folder/'controller_actions.c'
    source = path.read_text(encoding='utf-8')
    if 'm_CachedPtr' in source:
        return
    start = 'static int hide_component(void *component) {\n'
    if source.count(start) != 1:
        raise ValueError(f'Bunker controller_actions.c changed at {start!r}')
    path.write_text(source.replace(start, start + '    if (!field(component, "m_CachedPtr")) return 0;\n'),
                    encoding='utf-8', newline='\n')


def back_closes_menu(folder):
    """The game's Back does nothing on the first page of its menu, so Esc and B left the menu open there.
    On that page they now use the menu's own button, which closes it, as a tap on it does."""
    path = folder/'controller_actions.c'
    source = path.read_text(encoding='utf-8')
    if 'close_home_menu' in source:
        return
    edits = (
        ('static void go_back(void) {\n    if (close_popover()) return;\n',
         'static int close_home_menu(void);\n'
         'static void go_back(void) {\n    if (close_popover() || close_home_menu()) return;\n'),
        ('            unsigned closed = close_popover() != 0;\n',
         '            unsigned closed = close_popover() != 0 || close_home_menu();\n'),
        ('static void (*each_frame)(void);\n',
         '// The first page of the game\'s menu, with nothing over it that Back belongs to: the menu\'s own button\n'
         '// closes it. The game\'s Back has no meaning there.\n'
         'static int close_home_menu(void) {\n'
         '    void *roots = klass("Dark.View.UserInterface", "WindowSystemRoot"), *root = NULL;\n'
         '    if (!roots || !invoke(roots, NULL, "get_Instance", 0, NULL, &root) || !root) return 0;\n'
         '    if (!enabled(root, "get_IsOpenMenu") || !enabled(root, "get_IsHome") || enabled(root, "get_IsBlock")) return 0;\n'
         '    if (front_dialog() || choice(3) || choice(2)) return 0;\n'
         '    void *found = instances("Dark.View.HeadUpDisplay.Menu", "MomMenuButtonAction");\n'
         '    for (uintptr_t j = 0; found && j < api.array_length(found); ++j) {\n'
         '        void *obj = item(found, j);\n'
         '        if (active(obj) && invoke(api.object_get_class(obj), obj, "OnTapMomMenuButton", 0, NULL, NULL)) return 1;\n'
         '    }\n'
         '    return 0;\n'
         '}\n'
         'static void (*each_frame)(void);\n'))
    for old, new in edits:
        if source.count(old) != 1:
            raise ValueError(f'Bunker controller_actions.c changed at {old!r}')
        source = source.replace(old, new)
    path.write_text(source, encoding='utf-8', newline='\n')


def use_key_in_field(folder):
    """E is the next tab's key in the menus and had no meaning in the field. There it now uses the mark over
    something to examine, enter or talk to, as Enter does. The game side decides, since it knows the screen."""
    path = folder/'controller_actions.c'
    source = path.read_text(encoding='utf-8')
    if 'E, is for the mark' in source:
        return
    old = '        int action = pad_action(now.screen, button, key ? &direct_on : &settings);\n'
    if source.count(old) != 1:
        raise ValueError(f'Bunker controller_actions.c changed at {old!r}')
    path.write_text(source.replace(old, old +
        '        // In the field the key of RB, E, is for the mark over something to examine, enter or talk to.\n'
        '        if (key && now.screen == PAD_SCREEN_FIELD && button == PAD_BTN_RB) action = PAD_ACT_CONFIRM;\n'),
        encoding='utf-8', newline='\n')


def mods_in_every_battle(folder):
    """The battle mods work in every battle and BATTLE MODS has no Story Battles row, as in the Bunker
    after 2.12.0. A pinned Bunker that still asks for Story Battles outside the Arena is changed here;
    its settings keep their story line, which nothing reads any more."""
    battle, ui = folder/'battle_mods.c', folder/'battle_mods_ui.c'
    source = battle.read_text(encoding='utf-8')
    if 'battle_mods_effective(&mods, arena)' not in source:
        return
    changes = {
        battle: {
            'active = battle_mods_effective(&mods, arena);': 'active = mods;',
            'return battle && !refused && (arena == 1 || (arena == 0 && (offered || mods.story))); }':
                'return battle && !refused && arena >= 0; }',
            ': mods.story ? "Battle mods: not an Arena battle; Story battles is on"\n'
            '                               : "Battle mods: not an Arena battle; left as it is");':
                ': "Battle mods: not an Arena battle");',
        },
        ui: {
            '#define ROWS 4  // No Death, One Hit, Zero Cooldown, Story Battles': '#define ROWS 3  // No Death, One Hit, Zero Cooldown',
            '* height * 1.2f, margin': '* height * 1.5f, margin',
        },
    }
    for path, pairs in changes.items():
        source = path.read_text(encoding='utf-8')
        for old, new in pairs.items():
            if source.count(old) != 1:
                raise ValueError(f'Bunker {path.name} changed at {old!r}')
            source = source.replace(old, new)
        path.write_text(source, encoding='utf-8', newline='\n')


def stage_desktop(mobile, work):
    from header_button import adapted_source
    from startup_backport import apply, stage_controller
    work.mkdir(parents=True, exist_ok=True)
    controller = stage_controller(mobile, work)
    if "static void look_screen(" not in controller.read_text(encoding="utf-8"):
        apply(work, "--include=controller_actions.c", SOURCE/"controller-pacing.patch")
    for name in ('free_cam.c', 'free_cam.h', 'free_cam_pose.c', 'free_cam_pose.h', 'free_cam_ui.c',
                 'battle_mods.c', 'battle_mods_ui.c'):
        (work/name).write_text((mobile/name).read_text(encoding='utf-8'), encoding='utf-8', newline='\n')
    add_player_support(work)
    mods_in_every_battle(work)
    skip_destroyed_badges(work)
    back_closes_menu(work)
    use_key_in_field(work)
    camera = work/'free_cam.c'
    camera.write_text('#define REINCOMP_CAMERA_VM 1\n' + camera.read_text(encoding='utf-8'), encoding='utf-8', newline='\n')
    # On desktop the managed boundary runs the original Update first. The
    # delegate's native pointer must be a registered guest callback address.
    battle = adapted_source(work, 'battle_mods', {
        'update_original(self, m);': '(void)m;',
        'pthread_t thread;\n    if (pthread_create(&thread, NULL, install, NULL)) return -1;\n    pthread_detach(thread);\n    return 0;':
            '(void)install;\n    return look_up();',
    }, suffix='\nvoid desktop_battle_update(void *self){update_hook(self,game.update);}\n')
    ui = adapted_source(work, 'battle_mods_ui', {
        'free(type);': 'il2cpp_free(type);',
        'FIELD(action, f_method_ptr, void *) = (void *)fn;':
            'FIELD(action, f_method_ptr, void *) = desktop_arena_tap_address(fn == row_tap);',
        'static void *action_for(': 'static void row_tap(void *, Method *);\nstatic void *action_for(',
    }, 'extern void il2cpp_free(void *);\nextern void *desktop_arena_tap_address(unsigned);\n',
       '\nvoid desktop_arena_tap(unsigned row, void *target){(row ? row_tap : open_popup)(target,NULL);}\n')
    (work/'battle_mods.c').write_text(battle, encoding='utf-8', newline='\n')
    (work/'battle_mods_ui.c').write_text(ui, encoding='utf-8', newline='\n')


if __name__ == '__main__':
    stage_desktop(*map(Path, sys.argv[1:]))
