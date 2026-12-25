"""Exercise the pinned desktop controller against Bunker's mock Unity scene."""
import ast
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1] / "native_player"))
from mod_player import stage_desktop

# Drive a monotonic clock without sleeping. Count the expensive calls instead
# of pretending a mock scene reproduces a particular GPU's frame time.
CLOCK = r'''
#include <assert.h>
#include <time.h>
static int rate, tick, searches, calls, allocations, prompt;
static char icon[3];
static void *icons[] = {icon, icon+1, icon+2};
static int visits, available = 1, tapped, gone;
// Present the two portraits in reverse screen order. The raycast hits the
// button at the projected position, with a 100-pixel-wide screen.
static char left, right;
static void *allies[] = {&right, &left}, *front;
static int battle, dead, popup, size = 100, one = 1;
static float point[3];
void DesktopBattleSelection(int presenter);
int test_clock(clockid_t id, struct timespec *out) {
    assert(id == CLOCK_MONOTONIC);
    out->tv_sec = 10 + tick / rate;
    out->tv_nsec = 1000000000LL * (tick % rate) / rate;
    return 0;
}
'''
BODY = r'''
    rate = atoi(argv[1]);
    bunker_pad_prepare(resolve);
    int peak = 0, checks = 0, quiet = 0;
    for (tick = 0; tick < 11 * rate; ++tick) {
        PadState pad;
        searches = calls = 0;
        bunker_pad_state(&pad);
        bunker_pad_frame(NULL, 0);
        if (tick < rate) continue;
        if (searches > peak) peak = searches;
        checks += searches;
        if (!calls) ++quiet;
    }
    printf("%d FPS, 10 seconds: %d searches, peak %d/frame, %d quiet frames\n",
           rate, checks, peak, quiet);
    assert(peak == 2);
    assert(checks >= 220 && checks <= 244);
    assert(quiet >= 10 * rate - 122);
    assert(allocations == 0); // No pointer or raycast list for an empty field.
    // Actual input still reaches Unity immediately between background checks.
    calls = 0;
    bunker_pad_request(PAD_BTN_B);
    bunker_pad_frame(NULL, 0);
    assert(calls && lookups("OutGameAndroidBackKey"));
    // Force a complete state refresh after a long gap.
    tick += rate;
    searches = 0;
    bunker_pad_frame(NULL, 0);
    assert(searches == 6);
    // A prompt becomes visible and goes away. The only allocation pair
    // belongs to the visible prompt's coverage check.
    PadState pad;
    for (prompt = 1; prompt >= 0; --prompt) {
        tick += rate;
        allocations = 0;
        bunker_pad_state(&pad);
        bunker_pad_frame(NULL, 0);
        bunker_pad_state(&pad);
        assert(pad.confirm == prompt);
        assert(allocations == 2 * prompt);
    }
    // Only the last prompt has a tap action. A fresh scan checks all three,
    // then each background scan revalidates that one candidate.
    prompt = 3;
    available = 4;
    for (int scan = 0; scan < 3; ++scan) {
        tick += rate;
        visits = 0;
        bunker_pad_state(&pad);
        bunker_pad_frame(NULL, 0);
        bunker_pad_state(&pad);
        assert(pad.confirm && visits == (scan ? 1 : 3));
    }
    // A press must use the original priority even if the hint is still valid.
    available = 5;
    bunker_pad_request(PAD_BTN_A);
    bunker_pad_frame(NULL, 0);
    assert(tapped == 1);
    // Invalidate the hint, then shrink the array and remove the last action.
    for (int n = 3; n > 0; --n) {
        tick += rate;
        prompt = n;
        available = n == 1 ? 0 : 2;
        bunker_pad_state(&pad);
        bunker_pad_frame(NULL, 0);
        bunker_pad_state(&pad);
        assert(pad.confirm == (n > 1));
    }

    // Entering battle publishes a complete snapshot. In steady play the
    // portrait, dialog and popover checks must not bunch up every 250 ms.
    battle = 1;
    tick += rate;
    bunker_pad_frame(NULL, 0);
    bunker_pad_state(&pad);
    assert(pad.screen == PAD_SCREEN_BATTLE && pad.park && pad.park_x == .25f);
    const char *queries[] = {"BattleSystemMenuPresenter", "BattleAllyCostumeSkillPresenter",
                             "VariableChoicesParameter", "PopoverAction", "AttributePopoverAction"};
    int before[5];
    for (int i = 0; i < 5; ++i) before[i] = lookups(queries[i]);
    peak = checks = allocations = 0;
    for (int i = 0; i < 10 * rate; ++i) {
        ++tick;
        searches = 0;
        bunker_pad_frame(NULL, 0);
        bunker_pad_state(&pad);
        assert(pad.park && pad.park_x == .25f);
        if (searches > peak) peak = searches;
        checks += searches;
    }
    printf("%d FPS battle, 10 seconds: %d searches, peak %d/frame\n", rate, checks, peak);
    assert(peak == 1);
    for (int i = 0; i < 5; ++i) {
        int count = lookups(queries[i]) - before[i];
        assert(count >= 36 && count <= 40);
    }
    assert(allocations <= 80); // One pointer and one list per portrait refresh.

    // Pressing RB switches allies immediately, even between polls.
    bunker_pad_request(PAD_BTN_RB);
    bunker_pad_frame(NULL, 0);
    bunker_pad_state(&pad);
    assert(pad.park && pad.park_x == .75f);
    dead = 1;
    for (popup = 2; popup >= 0; --popup) {
        for (int i = 0; i < rate / 2; ++i) {
            ++tick;
            bunker_pad_frame(NULL, 0);
            bunker_pad_state(&pad);
        }
        assert(pad.park && pad.park_x == .25f && pad.popover == !!popup);
    }
    // Real-time selection comes from the driver. Leaving battle clears the ring.
    dead = 0;
    DesktopBattleSelection(2);
    tick += rate;
    bunker_pad_frame(NULL, 0);
    bunker_pad_state(&pad);
    assert(pad.park && pad.park_x == .75f);
    DesktopBattleSelection(0);
    battle = 0;
    tick += rate;
    bunker_pad_frame(NULL, 0);
    bunker_pad_state(&pad);
    assert(pad.screen == PAD_SCREEN_FIELD && !pad.park);

    // The header hides its two counts while they live, and asks nothing of them once they are destroyed.
    FILE *choices = fopen("skip_startup.conf", "w");
    fputs("hide_reward_counts=on\n", choices);
    fclose(choices);
    bunker_startup_load("skip_startup.conf");
    counts = 0;
    bunker_startup_header(&header);
    assert(counts == 2);
    gone = 1;
    calls = 0;
    bunker_startup_header(&header);
    assert(counts == 2 && !calls);
'''


def mock_scene(bunker):
    """WORLD of Bunker's own test, read without running that file: it needs pytest."""
    source = (bunker / "android/tools/test_controller_frame.py").read_text(encoding="utf-8")
    return next(ast.literal_eval(node.value) for node in ast.parse(source).body
                if isinstance(node, ast.Assign) and node.targets[0].id == "WORLD")


def main(bunker):
    core = bunker / "android/app/src/main/cpp"
    world = mock_scene(bunker)
    instrument = world.replace("static int kinds;", CLOCK + "\nstatic int kinds;")
    instrument = instrument.replace("const char *name = m->pointer;", "++calls; const char *name = m->pointer;")
    instrument = instrument.replace('if (!strcmp(name, "FindObjectsOfType")) {',
                                    'if (!strcmp(name, "FindObjectsOfType")) { ++searches;')
    instrument = instrument.replace('static void *object_new(void *k) {',
                                    'static void *object_new(void *k) { ++allocations;')
    instrument = instrument.replace('static uintptr_t length(void *a) {', '''static uintptr_t length(void *a) {
    if (a == allies) return 2;
    if (a == icons) return prompt;''')
    instrument = instrument.replace('return b == &yes ?', '''
    if (b == point || b == &size || b == &one || b == &front) return b;
    return b == &yes ?''')
    instrument = instrument.replace('return screen;', '''return screen;
        if (battle && !strcmp(kind, "BattleSystemMenuPresenter")) return screen;
        if (battle && !strcmp(kind, "BattleAllyCostumeSkillPresenter")) return allies;
        if (popup == 1 && !strcmp(kind, "PopoverAction")) return screen;
        if (popup == 2 && !strcmp(kind, "AttributePopoverAction")) return screen;
        if (prompt && !strcmp(kind, "AccessIconAction")) return icons;''', 1)
    instrument = instrument.replace('if (obj == &splash &&', '''
    if (battle) {
        if (!strcmp(name, "get_IsOpenPopOver")) return &yes;
        if (!strcmp(name, "get_width") || !strcmp(name, "get_height")) return &size;
        if (!strcmp(name, "get_Count")) return &one;
        if (!strcmp(name, "get_Item")) return &front;
        if (!strcmp(name, "WorldToScreenPoint")) return point;
        if (obj == &left || obj == &right) {
            if (!strcmp(name, "get_isActiveAndEnabled")) return &yes;
            if (!strcmp(name, "get_transform")) return obj;
            if (!strcmp(name, "IsChildOf") && obj == args[0]) return &yes;
            if (!strcmp(name, "TransformPoint")) {
                point[0] = obj == &left ? 25 : 75;
                front = obj;
            }
        }
    }
    for (int i = 0; i < prompt; ++i) if (obj == icons[i]) {
        if (!strcmp(name, "get_isActiveAndEnabled")) return &yes;
        if (!strcmp(name, "get_OnDisableTouch")) return NULL;
        if (!strcmp(name, "Invoke")) tapped = i + 1;
    }
    if (obj == &splash &&''', 1)
    instrument = instrument.replace('if (obj == &table &&', '''
    if ((obj == &gift || obj == &mission) && !strcmp(f, "m_CachedPtr")) *(void **)out = gone ? NULL : obj;
    if (obj == &left || obj == &right) {
        if (!strcmp(f, "_isAlive")) *(uint8_t *)out = obj == &left || !dead;
        if (!strcmp(f, "_actorIndex")) *(int *)out = obj == &left ? 1 : 2;
        if (!strcmp(f, "_battleAllyCostumeSkillView") || !strcmp(f, "_skillButton")) *(void **)out = obj;
    }
    for (int i = 0; i < prompt; ++i) if (obj == icons[i]) {
        if (!strcmp(f, "_isVisible")) *(uint8_t *)out = 1;
        if (!strcmp(f, "_currentAccessIconParameter")) { ++visits; *(void **)out = obj; }
        if (!strcmp(f, "OnTap") && (available & (1 << i))) *(void **)out = obj;
    }
    if (obj == &table &&''', 1)
    instrument = instrument.replace("int main(void)", "int main(int argc, char **argv)")
    with tempfile.TemporaryDirectory() as tmp:
        dest = Path(tmp)
        stage_desktop(core, dest)
        (dest / "test.c").write_text(instrument.replace("%s\nreturn 0;", BODY + "\nreturn 0;"))
        subprocess.run(["cc", "-std=gnu11", "-O2", "-Dclock_gettime=test_clock", "-I", core,
                        dest / "test.c", dest / "controller_actions.c", core / "controller_rules.c",
                        "-lm", "-o", dest / "controller"], check=True)
        for rate in (30, 60, 90, 120, 144):
            subprocess.run([dest / "controller", str(rate)], check=True, cwd=dest)


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
