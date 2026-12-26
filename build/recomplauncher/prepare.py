"""Prepare a RecompLauncher install using its bundled Python and the player's files."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile

SETUP = Path(__file__).resolve().parent
sys.path.append(str(SETUP))  # The launcher starts this isolated from its folder (-I).
from game_apk import complete_apk

INSTALL = SETUP.parent
DATA = Path(os.environ.get("RECOMPLAUNCHER_DATA", INSTALL / "recompdata")).resolve()
# Lunar Tear's internal filename remains fixed for both editions.
MASTER = "20240404193219.bin.e"
WINDOWS = os.name == "nt"
EDITIONS = {"global": "Global", "jp": "Japanese (JP)"}


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def has_resources(assets):
    revision = assets / "assets/revisions/0"
    return any((base / "list.bin").is_file() and (base / "assetbundle").is_dir() and (base / "resources").is_dir()
               and ((base / "info.json").is_file() or (revision / "info.json").is_file())
               for base in (revision, revision / "android"))


def home(region):
    """Where an edition's Linux launcher runs: the folder with the player's files, as Play.sh's."""
    return DATA / "jp" if region == "jp" else DATA


def linux_play(args):
    recipe = json.loads((SETUP / "recipe.json").read_bytes())
    region = recipe.get("region")
    runtime = Path(sys.executable).resolve().parents[2]
    # RecompLauncher adds the game the player chose. Without it, this installation's own edition.
    chosen = [arg.partition("=")[2] for arg in args if arg.startswith("--edition=")]
    if chosen and chosen[-1] != region:
        if chosen[-1] not in recipe.get("editions", ()):
            raise ValueError(f"This installation has no {chosen[-1]} edition.")
        ports = home(region) / state_name(region) / "server-ports.json"
        region = chosen[-1]
        runtime = INSTALL / region / "runtime" / recipe["version"]
        # RecompLauncher's Server ports setting is written for the first edition only.
        if ports.is_file() and (home(region) / state_name(region)).is_dir():
            shutil.copyfile(ports, home(region) / state_name(region) / "server-ports.json")
    launcher = runtime / "launcher"
    if not launcher.is_file() or not home(region).is_dir():
        raise ValueError(f"Set up the {EDITIONS[region]} edition in RecompLauncher first.")
    # The profile puts Unity's options after --. Bunker's own flag goes before it.
    window = "--launcher" if "--launcher" in args else "--no-launcher"
    args = [window, *(arg for arg in args if arg != "--launcher" and not arg.startswith("--edition="))]
    os.chdir(home(region))
    os.execv(launcher, [str(launcher), *args])


def state_name(region):
    return ".reincomp-jp" if region == "jp" else ".reincomp"


def prepare_windows(apk, master, patched, metadata, work, jp=False):
    # Microsoft's Fixed Version runtime needs app container read/execute
    # permissions on Windows 10. Only the bundled browser gets these grants.
    if sys.getwindowsversion().build < 22000 and (INSTALL / "WebView2/msedgewebview2.exe").is_file():
        subprocess.run([Path(os.environ["SystemRoot"]) / "System32/icacls.exe", INSTALL / "WebView2",
                        "/grant", "*S-1-15-2-1:(OI)(CI)(RX)", "*S-1-15-2-2:(OI)(CI)(RX)"], check=False)
    game = work / "game"
    game.mkdir()
    shutil.copyfile(SETUP / "GameAssembly.template", game / "GameAssembly.dll")
    shutil.copyfile(INSTALL / "game/portable-emblem.json", game / "portable-emblem.json")
    metadata_file = work / "global-metadata.dat"
    metadata_file.write_bytes(metadata)
    # UnityPy holds mapped files until its interpreter exits on Windows.
    subprocess.run([sys.executable, "-I", "-B", "-X", "utf8", INSTALL / "game/package_assets.py",
                    apk, work, metadata_file, *(["--jp"] if jp else [])], check=True)
    shutil.copyfile(master, work / "data/original-master.bin.e")
    shutil.copyfile(patched, work / "data/import-master.bin.e")
    for directory in (game, work / "data"):
        for src in directory.rglob("*"):
            if src.is_file():
                dest = INSTALL / src.relative_to(work)
                dest.parent.mkdir(parents=True, exist_ok=True)
                src.replace(dest)


def prepare_linux(apk, original, patched, metadata, work, runtime, state):
    sys.path.insert(0, str(runtime / "tools"))
    from web_launch import prepare_player
    shutil.copyfile(apk, work / "game.apk")
    (work / "global-metadata.dat").write_bytes(metadata)
    root = state.parent
    for name in ("game.apk", "global-metadata.dat"):
        (work / name).replace(root / name)
    shutil.copyfile(patched, root / patched.name)
    shutil.copyfile(original, root / "original-master.bin.e")
    shutil.copyfile(INSTALL / "notices.zip", root / "notices.zip")
    player = state / ("player-" + runtime.name)
    if player.is_dir() and not (player / "Reincarnation_Data/globalgamemanagers").is_file():
        player.rename(work / "incomplete-player")
    prepare_player(root, state)


def check_inputs(recipe, apk, master):
    jp = recipe.get("region") == "jp"
    master_name = recipe.get("masterName", MASTER)
    if master_name != ("20240405123139.bin.e" if jp else MASTER):
        raise ValueError("The master data recipe does not match the game region.")
    apk_hash, master_hash = digest(apk), digest(master)
    if apk_hash == recipe["apkSHA256"] and master_hash == recipe["masterSHA256"]:
        return master_name

    edition, other = ("Japanese (JP)", "Global") if jp else ("Global", "Japanese (JP)")
    alternative = recipe.get("alternative", {})
    other_apk = apk_hash == alternative.get("apkSHA256")
    other_master = master_hash == alternative.get("masterSHA256")
    # An installation with both editions shows each as a game of its own.
    both = "archive" not in alternative
    message = f"This is the {edition} {'edition' if both else 'package'}. "
    if other_apk and other_master and both:
        game = "Global" if jp else "Japanese, JP"
        raise ValueError(message + f"Both files are {other}. Open NieR Re[in]carnation ({game}) "
                         "in RecompLauncher and choose them there.")
    if other_apk and other_master:
        raise ValueError(message + f"Both files are {other}. Extract {alternative['archive']} "
                         "into a separate folder and select it with Add a build in RecompLauncher.")
    if other_apk:
        message += f"The APK is {other}. "
    if other_master:
        message += f"The master data is {other}. "
    expected = []
    if apk_hash != recipe["apkSHA256"]:
        expected.append(f"the original {edition} 3.7.1 ARM64 APK")
    if master_hash != recipe["masterSHA256"]:
        expected.append(master_name)
    raise ValueError(message + "Choose " + " and ".join(expected) + ".")


def prepare(apk, master, dump):
    recipe = json.loads((SETUP / "recipe.json").read_bytes())
    jp = recipe.get("region") == "jp"
    print("progress 0.02 Checking the APK and master data", flush=True)
    master_name = check_inputs(recipe, apk, master)
    info = dump.stat()
    receipt = {"version": recipe["version"], "dump": [str(dump), info.st_size, info.st_mtime_ns]}
    DATA.mkdir(parents=True, exist_ok=True)
    ready = DATA / ("ready-jp" if jp else "ready")
    state = INSTALL / "data" if WINDOWS else DATA / ("jp/.reincomp-jp" if jp else ".reincomp")
    assets = state / ("assets" if WINDOWS else "resources")
    runtime = INSTALL if WINDOWS else Path(sys.executable).resolve().parents[2]
    server = runtime / ("server/bunker-server.exe" if WINDOWS else "bunker-server")
    installed_master = assets / "assets/release" / MASTER
    player = INSTALL / "game/WindowsPlayer_Data" if WINDOWS else state / ("player-" + runtime.name) / "Reincarnation_Data"
    previous = json.loads(ready.read_bytes()) if ready.exists() else {}
    if not dump.is_file() or dump.suffix.lower() not in (".zip", ".7z"):
        raise ValueError("Choose the Android resource dump as a ZIP or 7z archive.")
    same_dump = previous.get("dump") == receipt["dump"] and has_resources(assets)
    if previous == receipt and same_dump and installed_master.is_file() and (player / "globalgamemanagers").is_file():
        print("progress 1 Game files are ready", flush=True)
        return
    ready.unlink(missing_ok=True)
    state.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=DATA) as tmp:
        work = Path(tmp)
        spec = recipe["metadata"]
        with ZipFile(apk) as source:
            metadata = bytearray(source.read(spec["path"]))
        for edit in spec["edits"]:
            offset, value = edit["offset"], bytes.fromhex(edit["bytes"])
            metadata[offset:offset + len(value)] = value
        if hashlib.sha256(metadata).hexdigest() != spec["patchedSHA256"]:
            raise ValueError("The prepared APK metadata failed its checksum.")
        print("progress 0.12 Patching master data", flush=True)
        patched = work / master_name
        subprocess.run([sys.executable, "-I", "-B", "-X", "utf8", SETUP / "patch_masterdata.py",
                        "--input", master, "--output", patched], check=True)
        print("progress 0.25 Preparing Unity player assets", flush=True)
        if WINDOWS:
            prepare_windows(apk, master, patched, metadata, work, jp)
        else:
            prepare_linux(apk, master, patched, metadata, work, runtime, state)
        print("progress 0.55 Importing the Android resource dump", flush=True)
        command = [server, "import", "-assets", assets, "-master", patched]
        if not same_dump:
            command.extend(["-dump", dump])
        with subprocess.Popen(command, stdout=subprocess.PIPE, text=True) as proc:
            for line in proc.stdout:
                item = json.loads(line)
                if item.get("total", 0) > 0:
                    fraction = min(1, item["done"] / item["total"])
                    print(f"progress {0.55 + 0.44 * fraction:.3f} Importing resources", flush=True)
            if proc.wait():
                raise ValueError("Bunker could not import the resource dump.")
        if not has_resources(assets):
            raise ValueError("The dump is missing the Android resource catalog.")
        pending = work / "ready"
        pending.write_text(json.dumps(receipt))
        pending.replace(ready)
    print("progress 1 Game files are ready", flush=True)


def same_file(source, copy):
    # exFAT keeps a file's time to two seconds.
    return (copy.is_file() and copy.stat().st_size == source.stat().st_size
            and abs(copy.stat().st_mtime_ns - source.stat().st_mtime_ns) <= 2_000_000_000)


def install_edition(region, version):
    """Complete the other edition's installation in its folder and return it.

    The download has only the files that differ from this edition's. The rest are copied, so
    that an update which changes one edition's file never reaches into the other's.
    """
    tree = INSTALL / region
    names = json.loads((tree / "setup/shared.json").read_bytes())
    for index, name in enumerate(names):
        if index % 200 == 0:
            print(f"progress {0.01 * index / len(names):.4f} Copying the files both editions share", flush=True)
        source, copy = INSTALL / name, tree / name
        if not same_file(source, copy):
            copy.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, copy)
    # Each release brings its own Linux runtime folder. Only this one's copy is used.
    for old in (tree / "runtime").glob("*"):
        if old.is_dir() and old.name != version:
            shutil.rmtree(old)
    return tree


def chosen_files(arguments):
    """The player's files by name. RecompLauncher leaves out the ones that were not chosen."""
    files = {}
    for argument in arguments:
        name, _, path = argument.removeprefix("--").partition("=")
        if not argument.startswith("--") or not path:
            raise ValueError("Expected the original APK, master data and resource archive.")
        files[name] = Path(path).resolve()
    return files


def prepare_editions(files):
    recipe = json.loads((SETUP / "recipe.json").read_bytes())
    editions = [region for region in recipe.get("editions", [recipe["region"]])
                if f"apk-{region}" in files or f"master-{region}" in files]
    if not editions or "resources" not in files:
        raise ValueError("Choose the original APK and master data of the edition you own, and the Android resource dump.")
    for region in editions:
        apk, master = files.get(f"apk-{region}"), files.get(f"master-{region}")
        if not apk or not master:
            raise ValueError(f"Choose both the {EDITIONS[region]} APK and its master data.")
        if region == recipe["region"]:
            prepare_own(apk, master, files["resources"])
            continue
        tree = install_edition(region, recipe["version"])
        python = tree / ("pods/python/python.exe" if WINDOWS else f"runtime/{recipe['version']}/python/bin/python3")
        # That installation's own copy of this script prepares it and reports its own errors.
        status = subprocess.run([python, "-I", "-B", tree / "setup/prepare.py", apk, master, files["resources"]]).returncode
        if status:
            sys.exit(status)


def prepare_own(game, master_data, resources):
    print("progress 0.01 Checking the APK and master data", flush=True)
    DATA.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=DATA) as folder:
        apk = complete_apk(game, Path(folder), lambda region: (SETUP / f"originals/{region}.bin").read_bytes())
        prepare(apk, master_data, resources)


if __name__ == "__main__":
    try:
        if not WINDOWS and sys.argv[1:2] == ["--play"]:
            linux_play(sys.argv[2:])
        if any(arg.startswith("--") for arg in sys.argv[1:]):
            prepare_editions(chosen_files(sys.argv[1:]))
        elif len(sys.argv) != 4:
            sys.exit("Expected the original APK, master data and resource archive.")
        else:
            prepare_own(*(Path(arg).resolve() for arg in sys.argv[1:]))
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
