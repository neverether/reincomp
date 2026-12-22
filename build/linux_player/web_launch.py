"""Prepare the Unity player for the native Linux browser download.

    python3 web_launch.py prepare-player ROOT

The launcher in the runtime starts the server, Bunker and the game, and runs this
for the one step that is Python's.
"""
from contextlib import contextmanager
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import tempfile

RUNTIME = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(__file__).resolve().parent))


def launch_dialog(kind):
    helper = RUNTIME / "tools/first-launch-ui"
    if (not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY"))
            or not helper.is_file()):
        return None
    env = os.environ.copy()
    # Use the same private GTK libraries as Bunker, only in the UI process.
    webkit = RUNTIME / "webkit"
    if (webkit / "lib/libgtk-3.so.0").is_file():
        env["LD_LIBRARY_PATH"] = str(webkit / "lib")
        env["XDG_DATA_DIRS"] = str(webkit / "share") + ":" + env.get("XDG_DATA_DIRS", "/usr/local/share:/usr/share")
    try:
        return subprocess.Popen([helper, kind], env=env, stdin=subprocess.PIPE if kind == "progress"
                                else subprocess.DEVNULL, stdout=subprocess.DEVNULL)
    except OSError:
        return None


def compiler_progress(line):
    match = re.search(rb"Compiling game code (\d+)/(\d+)", line)
    if match:
        done, total = map(int, match.groups())
        if 0 <= done <= total and total:
            return 10 + done * 84 // total, f"Compiling game code {done}/{total}"
    if b"Linking Linux game code" in line:
        return 95, "Linking game code"
    return None


@contextmanager
def setup_progress(interactive):
    ui = launch_dialog("progress") if interactive else None

    def report(value, text):
        if ui and ui.poll() is None:
            try:
                ui.stdin.write(f"{value} {text}\n".encode())
                ui.stdin.flush()
            except BrokenPipeError:
                pass  # A closed display must never invalidate a working install.

    try:
        yield report
    finally:
        if ui:
            try:
                ui.stdin.close()
            except BrokenPipeError:
                pass
            try:
                ui.wait(timeout=2)
            except subprocess.TimeoutExpired:
                ui.kill()
                ui.wait()


def compilation_mode():
    mode = os.environ.get("REINCOMP_COMPILE", "")
    if mode:
        if mode not in ("all", "background"):
            raise ValueError("REINCOMP_COMPILE must be all or background")
        return mode
    message = ("Compile in the background to start sooner. Work resumes on your next launch. "
               "New areas may pause while they load.\n\nCompile everything first to avoid "
               "background work while playing. This can take tens of minutes.")
    if os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY"):
        dialog = launch_dialog("choice")
        if dialog:
            result = dialog.wait()
            if result in (10, 11):
                return "background" if result == 10 else "all"
            if result == 2:
                raise ValueError("Setup cancelled")
        if shutil.which("zenity"):
            result = subprocess.run(["zenity", "--question", "--title=First launch", "--width=460",
                                     "--text="+message, "--ok-label=Compile in background",
                                     "--cancel-label=Cancel", "--extra-button=Compile everything first"],
                                    stdout=subprocess.PIPE, text=True)
            if result.stdout.strip() == "Compile everything first":
                return "all"
            if result.returncode == 0:
                return "background"
            raise ValueError("Setup cancelled")
        if os.environ.get("DISPLAY") and shutil.which("xmessage"):
            rc = subprocess.call(["xmessage", "-center", "-title", "First launch", "-buttons",
                                  "Compile in background:10,Compile everything first:11,Cancel:12",
                                  "-default", "Compile in background", message])
            if rc in (10, 11):
                return "background" if rc == 10 else "all"
            raise ValueError("Setup cancelled")
    if sys.stdin.isatty():
        print(message)
        answer = input("Compile in [b]ackground or [a]ll first? ").lower().strip()
        if answer in ("a", "all", "b", "background"):
            return "all" if answer.startswith("a") else "background"
    raise ValueError("Set REINCOMP_COMPILE=background or REINCOMP_COMPILE=all before launching")


def prepare_player(root, state):
    player = state / ("player-" + RUNTIME.name)
    if player.is_dir():
        if not (player / "GameAssembly.so").is_file():
            raise ValueError("Incomplete Linux installation. Restore the matching GameAssembly.so.")
        return player
    offline = (RUNTIME / "compiler/plan.json").is_file()
    if offline == (RUNTIME / "GameAssembly.so").is_file():
        raise ValueError("Expected either a prepared GameAssembly.so or an explicit Linux compiler kit")
    if offline and state.name != ".reincomp":
        raise ValueError("Only Global supports first-launch Linux compilation")
    mode = compilation_mode() if offline else None
    from package_assets import stage
    print("Preparing the Linux game data from your APK…", flush=True)
    interactive = offline and not os.environ.get("REINCOMP_COMPILE")
    with setup_progress(interactive) as report, tempfile.TemporaryDirectory(dir=state) as tmp:
        work = Path(tmp)
        compiler = None
        if offline:
            log = state / "compiler.log"
            compiler = subprocess.Popen([sys.executable, "-IBu", RUNTIME / "tools/local_compiler.py",
                                         mode, root, state, work], stdout=subprocess.PIPE, stdin=subprocess.PIPE,
                                        env=dict(os.environ, REINCOMP_COMPILER_WATCH="1"),
                                        stderr=subprocess.STDOUT, start_new_session=True)
            print(f"Compiling Linux game code. See {log}", flush=True)
        try:
            def assets(phase, pct):
                if phase == "extract":
                    report(pct // 20, "Extracting game files")
                else:
                    report(5 + pct // 20, "Converting game assets")

            stage(root / "game.apk", work, (root / "global-metadata.dat").read_bytes(),
                  linux=True, japanese=state.name == ".reincomp-jp",
                  progress=assets if interactive else None)
            if compiler:
                report(10, "Compiling game code")
                with log.open("wb") as output:
                    for line in compiler.stdout:
                        output.write(line)
                        output.flush()
                        status = compiler_progress(line)
                        if status:
                            report(*status)
                            print(line.decode(errors="replace").strip(), flush=True)
                if compiler.wait():
                    raise RuntimeError(f"Linux compilation failed. See {log}. Launch again to resume.")
        finally:
            if compiler and compiler.poll() is None:
                try:
                    os.killpg(compiler.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                compiler.wait()
            if compiler:
                compiler.stdin.close()
                compiler.stdout.close()
        report(98, "Installing game files")
        data = work / "Reincarnation_Data"
        for src in (RUNTIME / "Reincarnation_Data").rglob("*"):
            if src.is_file():
                dst = data / src.relative_to(RUNTIME / "Reincarnation_Data")
                dst.parent.mkdir(parents=True, exist_ok=True)
                dst.unlink(missing_ok=True)
                os.link(src, dst)
        if not offline:
            os.link(RUNTIME / "GameAssembly.so", work / "GameAssembly.so")
        for name in ("Reincarnation.x86_64", "UnityPlayer.so"):
            os.link(RUNTIME / name, work / name)
        (work / "tools").symlink_to(RUNTIME / "tools", target_is_directory=True)
        shutil.rmtree(work / "data")  # Temporary APK extraction made by stage().
        work.rename(player)
        report(100, "Game files ready")
    return player


if __name__ == "__main__":
    if sys.argv[1:2] != ["prepare-player"] or len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    try:
        install = Path(sys.argv[2])
        state = sys.argv[3] if len(sys.argv) == 4 else ".reincomp"
        if state not in (".reincomp", ".reincomp-jp"):
            raise ValueError("Unexpected player state folder")
        prepare_player(install, install / state)
    except (OSError, ValueError, RuntimeError) as error:
        sys.exit(str(error))
