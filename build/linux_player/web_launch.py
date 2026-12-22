"""Prepare the Unity player for the native Linux browser download.

    python3 web_launch.py prepare-player ROOT

The launcher in the runtime starts the server, Bunker and the game, and runs this
for the one step that is Python's.
"""
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import tempfile

RUNTIME = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(__file__).resolve().parent))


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
    with tempfile.TemporaryDirectory(dir=state) as tmp:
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
            stage(root / "game.apk", work, (root / "global-metadata.dat").read_bytes(),
                  linux=True, japanese=state.name == ".reincomp-jp")
            if compiler:
                with log.open("wb") as output:
                    for line in compiler.stdout:
                        output.write(line)
                        output.flush()
                        if b"Compiling game code" in line or b"Linking Linux" in line:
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
