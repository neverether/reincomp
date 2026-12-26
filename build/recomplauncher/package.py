"""Package RecompLauncher's two desktop installs from verified public release inputs."""
import argparse
import filecmp
import gzip
import hashlib
import json
from pathlib import Path
import shutil
import sys
import tarfile
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE.parent))
from portable_inputs import NOTICES, RELEASE, digest, download
from desktop_release import ORIGINALS, VERSION, check_region, desktop_release, local_runtime, web_file
from game_regions import PROFILES
from webview2 import bootstrapper, bundle as bundle_webview2

WHEELS = {
    "4d/ec/fd869e2567cc9c01278a736cfd1697941ba0d4b81a43e0aa2e8d71dab208/msgpack-1.1.1-cp312-cp312-manylinux_2_17_x86_64.manylinux2014_x86_64.whl":
        "a494554874691720ba5891c9b0b39474ba43ffb1aaf32a5dac874effb1619e1a",
    "ea/66/6f2b7ddb457b19f73b82053ecc83ba768680609d56dd457dbc7e902c41aa/pycryptodome-3.21.0-cp36-abi3-manylinux_2_17_x86_64.manylinux2014_x86_64.whl":
        "0714206d467fc911042d01ea3a1847c847bc10884cf674c82e12915cfe1649f8",
}


def public_file(cache, item, base, local=None):
    if local and local.is_file():
        if digest(local) != item[1]:
            raise ValueError(f"Unexpected checksum for {local}")
        return local
    return download(cache, item, base)


def windows(folder, kit, cache, site, release):
    description = json.loads(kit.read("player.json"))
    with tempfile.TemporaryFile() as merged:
        for name, sha in description["parts"]:
            part = kit.read(name)
            if hashlib.sha256(part).hexdigest() != sha:
                raise ValueError(f"Corrupt player kit part {name}")
            merged.write(part)
        with ZipFile(merged) as files:
            for name in ["launcher.exe", *description["members"]]:
                files.extract(name, folder)
    (folder / "game/GameAssembly.dll").rename(folder / "setup/GameAssembly.template")
    portable = release["portable"]
    local = local_runtime(site, release)
    (folder / "game/windows-version.txt").write_text(portable["bunkerVersion"] + "\n")
    runtime = public_file(cache, ("runtime.json", portable["runtimeManifestSHA256"]), release["pages"],
                          local and local / "runtime.json")
    info = json.loads(runtime.read_bytes())
    if info["sourceExeSHA256"] != portable["sha256"] or info["kitSHA256"] != hashlib.sha256(kit.read("kit.json")).hexdigest():
        raise ValueError("The Windows runtime and browser kit must match the tagged player.")
    with tempfile.TemporaryFile() as packed:
        for i, part in enumerate(info["parts"], 1):
            name = f"runtime.part{i:03}"
            path = public_file(cache, (name, part["sha256"]), release["pages"], local and local / name)
            with path.open("rb") as source:
                shutil.copyfileobj(source, packed)
        packed.seek(0)
        with gzip.GzipFile(fileobj=packed) as source, (folder / "game/GuestRuntime.dll").open("wb") as out:
            shutil.copyfileobj(source, out, 1024 * 1024)
    if (folder / "game/GuestRuntime.dll").stat().st_size != info["size"]:
        raise ValueError("Incomplete guest runtime")


def linux(folder, cache, runtime_archive, pin):
    if sys.platform != "linux":
        raise ValueError("Package the native runtime on Linux to preserve executable permissions.")
    name = pin["asset"]
    base = f"https://github.com/veritr1x/reincomp/releases/download/v{VERSION}/"
    archive = public_file(cache, (name, pin["sha256"]), base, runtime_archive)
    runtime = f"runtime/{VERSION}"
    with tarfile.open(archive) as files:
        files.extractall(folder / runtime, filter="data")
    for rel, sha in WHEELS.items():
        url, name = rel.rsplit("/", 1)
        wheel = download(cache, (name, sha), "https://files.pythonhosted.org/packages/" + url + "/")
        with ZipFile(wheel) as files:
            files.extractall(folder / runtime / "python/lib/python3.12/site-packages")


def linux_profile(profile):
    python = f"runtime/{VERSION}/python/bin/python3"
    profile["prepare"]["program"] = [python]
    profile["prepare"]["done"] = ["{data}/ready", "{data}/.reincomp/player-" + VERSION + "/Reincarnation_Data/globalgamemanagers",
                                  "{data}/.reincomp/resources/assets/release/20240404193219.bin.e"]
    profile["start"] = {"program": [python], "args": ["-I", "-B", "{install}/setup/prepare.py", "--play", "--"]}
    profile["config"][0]["file"] = [{"path": "{data}/.reincomp/server-ports.json"}]
    port = next(setting for setting in profile["settings"] if setting["id"] == "assetPort")
    port["defaults"]["assetPort"] = "8080"
    profile["settings"] = [port, {"id": "startup", "label": "On launch", "in": "args", "choices": [
        {"label": "Start the game", "args": []}, {"label": "Open Bunker", "args": ["--launcher"]}]},
        {"id": "window", "label": "Window mode", "in": "args", "choices": [
        {"label": "Game setting", "args": []}, {"label": "Windowed", "args": ["-screen-fullscreen", "0"]},
        {"label": "Fullscreen", "args": ["-screen-fullscreen", "1"]}]}]
    profile["saves"] = [path.replace("{install}/data/server", "{data}/.reincomp/save") for path in profile["saves"]]
    profile["folders"]["logs"] = [{"path": "{data}/.reincomp"}]


def japanese_profile(profile):
    game = PROFILES["jp"]
    profile["name"] = "NieR Re[in]carnation (Japanese, JP)"
    profile["prepare"]["label"] = "Prepare the Japanese edition"
    # Easy Setup remembers paths by input ID. Only the resource dump can cross regions.
    inputs = {field["id"]: field for field in profile["inputs"]}
    args = profile["prepare"]["args"]
    for key, kind, label in (("game", "apk", "Japanese 3.7.1 ARM64 APK"),
                             ("master", "master", f"Japanese master data ({game['masterName']})")):
        field = inputs[key + "-global"]
        args[args.index("{input:" + field["id"] + "}")] = "{input:" + key + "-jp}"
        field["id"] = key + "-jp"
        field["label"] = label
        field["dumps"] = [{"name": label, "size": game[kind + "Size"], "crc32": game[kind + "CRC32"]}]
    # RecompLauncher can reuse its data directory across installations.
    for field in (profile["prepare"]["done"], profile["saves"]):
        field[:] = [item.replace("{data}/.reincomp/", "{data}/jp/.reincomp-jp/").replace("{data}/ready", "{data}/ready-jp")
                    for item in field]
    for entry in profile["folders"]["logs"] + profile["config"][0]["file"]:
        entry["path"] = entry["path"].replace("{data}/.reincomp", "{data}/jp/.reincomp-jp")


def combined_profile(platform):
    """One installation with both editions: RecompLauncher shows each as a game of its own."""
    profile, japanese = launcher_profile(platform, "global"), launcher_profile(platform, "jp")
    # The Japanese edition is a whole installation in the jp folder of the Global one.
    inside = lambda path: path.replace("{install}/", "{install}/jp/")
    profile["games"] = []
    for region, own in (("global", profile), ("jp", japanese)):
        fields = [field for field in own["inputs"] if field["id"] != "resources"]
        profile["games"].append({"id": region, "name": own["name"], "args": ["--edition=" + region],
                                 "inputs": [field["id"] for field in fields],
                                 "saves": own["saves"] if region == "global" else [inside(path) for path in own["saves"]]})
    resources = profile["inputs"].pop()
    profile["inputs"] += [field for field in japanese["inputs"] if field["id"] != "resources"] + [resources]
    profile["name"] = "NieR Re[in]carnation"
    setup = profile["prepare"]
    setup["label"] = "Prepare the game files"
    # Easy Setup for one game leaves out the arguments that name the other game's files.
    setup["args"] = setup["args"][:-3] + [f"--{kind}-{game['id']}={{input:{field}}}" for game in profile["games"]
                                           for kind, field in zip(("apk", "master"), game["inputs"])] + ["--resources={input:resources}"]
    # RecompLauncher wants every file of this list for either game, and each edition leaves its own.
    del setup["done"]
    # A list has one entry per place: the Japanese folder is opened when Global was never set up.
    logs = profile["folders"]["logs"]
    logs[0]["if"] = logs[0]["path"]
    logs += [{"path": inside(entry["path"])} for entry in japanese["folders"]["logs"]]
    return profile


def launcher_profile(platform, region):
    if region == "both":
        return combined_profile(platform)
    profile = json.loads((HERE / "recomplauncher.json").read_bytes())
    if platform == "linux":
        linux_profile(profile)
    if region == "jp":
        japanese_profile(profile)
    return profile


def archive_name(platform, region):
    suffix = "zip" if platform == "windows" else "tar.gz"
    # RecompLauncher installs the release file its list names (reincomp-*-<platform>-x64.*), or the
    # one whose name says most about this PC. Only that archive carries x64, so JP alone is never it.
    if region == "jp":
        return f"reincomp-jp-{VERSION}-{platform}.{suffix}"
    return f"reincomp-{VERSION}-{platform}-x64.{suffix}"


def setup_recipe(platform, region, plan, combined=False):
    game = PROFILES[region]
    other = "global" if region == "jp" else "jp"
    # The bundled script runs in isolation. Include the other fingerprints for diagnostics only.
    alternative = {"apkSHA256": PROFILES[other]["apkSHA256"], "masterSHA256": PROFILES[other]["masterSHA256"]}
    recipe = {"version": VERSION, "region": region, "apkSHA256": plan["apkSHA256"],
              "masterSHA256": game["masterSHA256"], "masterName": game["masterName"], "metadata": plan["metadata"],
              "alternative": alternative}
    if combined:
        recipe["editions"] = ["global", "jp"]
    else:
        alternative["archive"] = archive_name(platform, other)
    return recipe


def share(folder, other, name):
    """Keep in FOLDER/NAME only what differs in OTHER, a second edition's installation.

    The two differ in the launcher, the recompiled game and a few small files. Setup copies the
    rest from FOLDER, so the download and each update carry them once.
    """
    shared = []
    for file in sorted(other.rglob("*")):
        if not file.is_file():
            continue
        rel = file.relative_to(other)
        if file.is_symlink() or (folder / rel).is_symlink():
            raise ValueError(f"Unexpected link in the installation: {rel}")
        if (folder / rel).is_file() and filecmp.cmp(folder / rel, file, shallow=False):
            shared.append(rel.as_posix())
        else:
            dest = folder / name / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            file.replace(dest)
    if not shared or (folder / name / "setup/prepare.py").exists():
        raise ValueError("The two editions must come from the same release")
    (folder / name / "setup/shared.json").write_text(json.dumps(shared))


def install(args, region, folder, cache, kit_path, linux_runtime, originals):
    """One edition's installation, without its recomplauncher.json."""
    release = desktop_release(region, args.jp_lock)
    cache.mkdir(parents=True, exist_ok=True)
    kit_path = public_file(cache, release["kit"], release["kitBase"], kit_path)
    notices = public_file(cache, NOTICES, RELEASE, args.notices or (args.site and args.site / "bundles/notices.zip"))
    with ZipFile(kit_path) as kit:
        setup = folder / "setup"
        setup.mkdir(parents=True)
        _, plan = check_region(kit, region)
        recipe = setup_recipe(args.platform, region, plan, args.region == "both")
        (setup / "recipe.json").write_text(json.dumps(recipe))
        (setup / "patch_masterdata.py").write_bytes(kit.read("patch_masterdata.py"))
        shutil.copyfile(HERE / "prepare.py", setup / "prepare.py")
        shutil.copyfile(HERE.parent / "game_apk.py", setup / "game_apk.py")
        (setup / "originals").mkdir()
        for name, content in originals.items():
            (setup / name).write_bytes(content)
        if args.platform == "windows":
            windows(folder, kit, cache, args.site, release)
            bootstrapper(folder / "pods", cache)
            if args.offline_webview2:
                bundle_webview2(folder, cache)
            shutil.copyfile(notices, folder / "game/notices.zip")
        else:
            linux(folder, cache, linux_runtime, release["linux"])
            shutil.copyfile(notices, folder / "notices.zip")


def package(args):
    region = args.region
    args.out.mkdir(parents=True, exist_ok=True)
    originals = {name: web_file(name, args.bunker) for name in ORIGINALS}
    with tempfile.TemporaryDirectory(dir=args.out) as tmp:
        work = Path(tmp)
        folder = work / "install"
        if region == "both":
            # The kits name their runtime parts alike, so each edition keeps its own downloads.
            install(args, "global", folder, args.cache, args.kit, args.linux_runtime, originals)
            install(args, "jp", work / "jp", args.cache / "jp", args.jp_kit, args.jp_linux_runtime, originals)
            share(folder, work / "jp", "jp")
        else:
            install(args, region, folder, args.cache, args.kit, args.linux_runtime, originals)
        profile = launcher_profile(args.platform, region)
        (folder / "recomplauncher.json").write_text(json.dumps(profile, indent=2) + "\n", encoding="utf-8")
        name = archive_name(args.platform, region)
        result = work / name
        if args.platform == "windows":
            with ZipFile(result, "w", compression=ZIP_DEFLATED, compresslevel=4) as out:
                for file in sorted(folder.rglob("*")):
                    if file.is_file():
                        out.write(file, file.relative_to(folder))
        else:
            with tarfile.open(result, "w:gz", compresslevel=4) as out:
                for entry in sorted(folder.iterdir()):
                    out.add(entry, arcname=entry.name)
        result.replace(args.out / name)
        print(args.out / name, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=["windows", "linux"])
    parser.add_argument("--region", choices=("global", "jp", "both"), default="global",
                        help="both: the Global installation with the Japanese edition in its jp folder")
    parser.add_argument("--jp-lock", type=Path, help="JP desktop pins for a local release candidate")
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--kit", type=Path, help="local copy of the tagged public browser kit")
    parser.add_argument("--jp-kit", type=Path, help="with --region both: local copy of the JP browser kit")
    parser.add_argument("--offline-webview2", action="store_true", help="also include the complete x64 Fixed Version runtime")
    parser.add_argument("--site", type=Path, help="local verified Bunker Pages build")
    parser.add_argument("--notices", type=Path, help="local copy of the pinned notice pack")
    parser.add_argument("--linux-runtime", type=Path, help="local copy of the released native runtime")
    parser.add_argument("--jp-linux-runtime", type=Path, help="with --region both: local copy of the JP native runtime")
    parser.add_argument("--bunker", type=Path, help="Bunker checkout holding the pinned commit (default: read it from GitHub)")
    package(parser.parse_args())
