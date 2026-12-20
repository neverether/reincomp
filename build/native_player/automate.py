"""Drive a test player's own UI from a script (desktop-automation.h): no mouse, pad or window focus.

Start the Windows or Linux player with REINCOMP_AUTOMATION set to a command file (and
REINCOMP_VIRTUAL_PAD to a pad file for pad/stick), then:

    python build/native_player/automate.py [--file COMMAND_FILE] [--pad PAD_FILE] COMMAND ...

Seeing what is there
    list [words]                 controls a finger could press: #index, kind, name, place, text
    text [words]                 every text on screen with its place
    where [words]                screens, dialogs and scenes that are up
    inspect TARGET | at X Y      a control (or what is frontmost at a pixel), its parents and components
    state                        screen size, open dialogs, time scale
    shot PATH                    screenshot (PNG)
Pressing things (TARGET: "#index", a control's name, or text:words on it)
    tap TARGET [x,y]    hold TARGET    back    tapat X Y (pixels, as list and text give them)
    scroll TARGET up|down|left|right    scrollto TARGET top|bottom|0..1    slider TARGET 0..1
    type [#n] TEXT      open Gacha|Organization|Enhance|Quest|Map|Library|Menu
    touch X Y    drag X1 Y1 X2 Y2 [ms]    wheel X Y NOTCHES    (shares of the screen from the top left)
    key NAME|CODE       (these four are real input: the game takes them only while its window is in front)
    speed N
    pad BUTTONS [ms]    stick LX LY [ms] [BUTTONS]    (the virtual pad: A B X Y LB RB LT RT Start Back L3 R3 Up Down Left Right, joined with +)
The game's own objects (REF: Namespace.Class[#n], static:Namespace.Class or #index, then /field, /Method(), /index)
    objects CLASS [words]    get REF    fields REF [words]    methods REF [words]
    call REF METHOD [args]   set REF/field VALUE
Waiting and scripting
    wait WORDS [seconds]         until a control matches (as list filters)
    waittext WORDS [seconds]     until a text on screen matches
    gone WORDS [seconds]         until no control matches
    tapwhen TARGET [seconds]     wait for a control, then tap it
    sleep SECONDS
    script FILE                  one command a line (# comments); stops at the first that fails;
                                 a line starting with ? may fail (as in "? tap text:Skip")

COMMAND_FILE defaults to the REINCOMP_AUTOMATION environment variable, PAD_FILE to REINCOMP_VIRTUAL_PAD.
The exit code is 0 when the player answered ok. As a module: Player(file).run('tap', 'text:OK'),
.wait('text:Quests'), .tap_when('text:OK'), .shot(path), .pad('A'), .script(lines).
"""
import os, shlex, sys, time
from pathlib import Path

BUTTONS = {'up': 1, 'down': 2, 'left': 4, 'right': 8, 'start': 0x10, 'back': 0x20, 'l3': 0x40, 'r3': 0x80,
           'lb': 0x100, 'rb': 0x200, 'a': 0x1000, 'b': 0x2000, 'x': 0x4000, 'y': 0x8000}
QUOTED = {'call', 'set'}     # verbs whose arguments may hold spaces: sent quoted


class Player:
    def __init__(self, file=None, pad=None):
        file = file or os.environ.get('REINCOMP_AUTOMATION')
        if not file:
            raise SystemExit('Name the command file: --file PATH or REINCOMP_AUTOMATION')
        self.file, self.out = Path(file), Path(str(file) + '.out')
        pad = pad or os.environ.get('REINCOMP_VIRTUAL_PAD')
        self.pad_file = Path(pad) if pad else None

    def run(self, *words, timeout=30):
        """Send one command; returns (ok, text of the answer)."""
        words = [str(word) for word in words if str(word) != '']
        if words and words[0] in QUOTED:
            words = [f'"{word}"' if ' ' in word else word for word in words]
        number = time.time_ns() // 1000
        self.file.write_text(f'{number} {" ".join(words)}\n', encoding='utf-8')
        end = time.time() + timeout
        while time.time() < end:
            try:
                head, _, rest = self.out.read_text(encoding='utf-8', errors='replace').partition(' ')
            except OSError:
                head, rest = '', ''
            if head == str(number):
                return rest.startswith('ok'), rest.rstrip()
            time.sleep(0.05)
        return False, 'fail no answer: is the player running with REINCOMP_AUTOMATION set to this file?'

    def _until(self, seconds, look):
        end = time.time() + float(seconds)
        while True:
            done, text = look()
            if done or time.time() >= end:
                return done, text
            time.sleep(0.5)

    def wait(self, words, seconds=60):
        """Wait until a control matches words (as list filters them); returns (found, the list)."""
        def look():
            ok, text = self.run('list', words)
            return ok and not text.startswith('ok 0 of'), text
        return self._until(seconds, look)

    def wait_text(self, words, seconds=60):
        """Wait until a text on screen matches words."""
        def look():
            ok, text = self.run('text', words)
            return ok and not text.startswith('ok 0 texts'), text
        return self._until(seconds, look)

    def gone(self, words, seconds=60):
        """Wait until no control matches words."""
        def look():
            ok, text = self.run('list', words)
            return ok and text.startswith('ok 0 of'), text
        return self._until(seconds, look)

    def tap_when(self, target, seconds=60):
        """Tap a control as soon as it is there."""
        return self._until(seconds, lambda: self.run('tap', target))

    def open(self, screen, seconds=90):
        """Open a main screen (Gacha, Organization, Enhance, Quest, Map, Library, Menu) from the field or another screen."""
        end = time.time() + seconds
        while True:
            ok, text = self.run('open', screen)
            if not ok and 'on screen' not in text or text == 'ok arrived' or time.time() >= end:
                return text == 'ok arrived', text
            time.sleep(3)

    def shot(self, path, timeout=10):
        """Save a screenshot and wait for the file."""
        path = Path(path)
        path.unlink(missing_ok=True)
        ok, text = self.run('shot', str(path).replace('\\', '/'))
        end = time.time() + timeout
        while ok and time.time() < end and not (path.exists() and path.stat().st_size):
            time.sleep(0.1)
        return ok and path.exists(), text

    def pad(self, buttons='', ms=150, lx=0.0, ly=0.0):
        """Hold pad buttons (and the left stick) for ms, then let go. Needs the virtual pad file."""
        if not self.pad_file:
            return False, 'fail no pad file: --pad PATH or REINCOMP_VIRTUAL_PAD (set for the player too)'
        mask, lt, rt = 0, 0, 0
        for name in filter(None, str(buttons).lower().replace(',', '+').split('+')):
            if name == 'lt':
                lt = 1
            elif name == 'rt':
                rt = 1
            elif name in BUTTONS:
                mask |= BUTTONS[name]
            else:
                return False, f'fail no pad button {name}'
        self.pad_file.write_text(f'{float(lx)} {float(ly)} {mask} {lt} {rt}\n')
        time.sleep(float(ms) / 1000)
        self.pad_file.write_text('0 0 0 0 0\n')
        time.sleep(0.1)
        return True, 'ok pad'

    def command(self, args):
        """One command as the command line takes it; returns (ok, text)."""
        verb, rest = args[0], args[1:]
        seconds = lambda at, default=60: float(rest[at]) if len(rest) > at else default
        if verb == 'wait':
            return self.wait(rest[0], seconds(1))
        if verb == 'waittext':
            return self.wait_text(rest[0], seconds(1))
        if verb == 'gone':
            return self.gone(rest[0], seconds(1))
        if verb == 'tapwhen':
            return self.tap_when(rest[0], seconds(1))
        if verb == 'sleep':
            time.sleep(float(rest[0]))
            return True, 'ok slept'
        if verb == 'open':
            return self.open(rest[0])
        if verb == 'shot':
            return self.shot(rest[0])
        if verb == 'pad':
            return self.pad(rest[0] if rest else '', seconds(1, 150))
        if verb == 'stick':
            return self.pad(rest[3] if len(rest) > 3 else '', seconds(2, 500), rest[0], rest[1])
        if verb == 'script':
            return self.script(Path(rest[0]).read_text(encoding='utf-8').splitlines())
        return self.run(*args, timeout=60 if verb == 'drag' else 30)

    def script(self, lines, echo=True):
        """Run commands in order; stops at the first failure unless the line starts with '?'."""
        text = 'ok nothing to run'
        for line in lines:
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            optional = line.startswith('?')
            ok, text = self.command(shlex.split(line.lstrip('? '), posix=True))
            if echo:
                sys.stdout.buffer.write(f'> {line}\n{text}\n'.encode('utf-8'))
            if not ok and not optional:
                return False, f'fail stopped at: {line}'
        return True, 'ok script done'


def main(args):
    file = pad = None
    while args[:1] in (['--file'], ['--pad']):
        if args[0] == '--file':
            file = args[1]
        else:
            pad = args[1]
        args = args[2:]
    if not args:
        raise SystemExit(__doc__)
    ok, text = Player(file, pad).command(args)
    sys.stdout.buffer.write((text + '\n').encode('utf-8'))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
