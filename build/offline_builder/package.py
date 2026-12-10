"""Package the offline builder: reincomp-builder-<version>.zip (issue 24).

    python build/offline_builder/package.py --cache DIR --out DIR [--go GO]

The ZIP holds what Bunker's web builder serves for Windows and Linux (the
pinned browser kit, the prepared Windows runtime, the notice pack and the
site's desktop workers), the Linux runtime the Linux download installs, and
reincomp-builder for Windows and Linux, which serves them on this computer
only. Every input is checked against bunker.lock.json and release.lock.json;
the programs are built with the SHA-256 of the manifest of the files they
ship with, and refuse any other. Inputs come from the public releases unless
a local copy is given.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import urllib.request
from zipfile import ZIP_STORED, ZipFile, ZipInfo

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent / "recomplauncher"))
from portable_inputs import BUNKER, KIT, KIT_RELEASE, NOTICES, PORTABLE, RELEASE, digest
from package import PAGES, public_file

VERSION = (ROOT / "launcher/VERSION").read_text().strip()
LINUX = json.loads((ROOT / "release.lock.json").read_bytes())["linuxRuntime"]
# The site's desktop build code outside the kit, from the pinned Bunker commit.
WEB = ("windows-worker.js", "linux-worker.js", "desktop-inputs.js", "linux-play.sh")
README = """reincomp {version} offline builder (Bunker {bunker})

Builds the Windows EXE or the Linux download from your own game files, on
this computer, without the web builder's site and without a network.

You need the original Global 3.7.1 ARM64 APK and the original master data,
20240404193219.bin.e, and a web browser. No compiler or other tool is needed.

Windows: open reincomp-builder.exe.     Linux: run ./reincomp-builder
A page opens in your browser. Choose Windows or Linux, choose the two files
and click Build. The result is saved in the "output" folder beside the
builder: "Nier Reincarnation.exe", or NieR-Reincarnation-Linux-x86_64.tar.
The Linux tar already holds the runtime, so Play.sh downloads nothing.

Without a window (needs Edge, Chrome or Chromium):

  reincomp-builder --apk game.apk --master 20240404193219.bin.e
                   [--platform windows|linux] [--out FOLDER]

The builder checks every file in this folder against the release it was made
for before it starts, listens on this computer only (127.0.0.1) and makes no
network request. Keep the folder together: the program needs builder.json,
site and linux beside it. The Android and iOS builds are not part of it.

The notices of the software used are in site/bundles/notices.zip.
"""


def web_file(name, bunker):
    """A file of Bunker's web folder at the pinned commit."""
    commit = BUNKER["commit"]
    if bunker:
        return subprocess.run(["git", "-C", str(bunker), "show", f"{commit}:web/{name}"], check=True, capture_output=True).stdout
    owner = BUNKER["repository"].removeprefix("https://github.com/")
    request = urllib.request.Request(f"https://raw.githubusercontent.com/{owner}/{commit}/web/{name}",
                                     headers={"User-Agent": "reincomp-source-build"})
    with urllib.request.urlopen(request, timeout=180) as source:
        return source.read()


def stage(args, folder):
    site = folder / "site"
    windows = site / "windows"
    windows.mkdir(parents=True)
    kit_path = public_file(args.cache, KIT, KIT_RELEASE, args.kit)
    with ZipFile(kit_path) as kit:
        info = json.loads(kit.read("kit.json"))
        if set(kit.namelist()) != {"kit.json", *info["files"]}:
            raise ValueError("Unexpected browser kit members")
        if info.get("reincompVersion") != VERSION or info.get("bunkerVersion") != PORTABLE["bunkerVersion"]:
            raise ValueError("The browser kit is not this release's")
        for name in kit.namelist():
            path = (windows / name).resolve()
            if not path.is_relative_to(windows.resolve()) or "\\" in name or name.startswith("runtime/"):
                raise ValueError("Unexpected browser kit member " + name)
            data = kit.read(name)
            if name != "kit.json" and hashlib.sha256(data).hexdigest() != info["files"][name]:
                raise ValueError("Corrupt browser kit member " + name)
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        kit_sha = hashlib.sha256(kit.read("kit.json")).hexdigest()
    runtime = windows / "runtime"
    runtime.mkdir()
    local = args.site and args.site / "windows/runtime"
    manifest = public_file(args.cache, ("runtime.json", PORTABLE["runtimeManifestSHA256"]), PAGES, local and local / "runtime.json")
    prepared = json.loads(manifest.read_bytes())
    if prepared["sourceExeSHA256"] != PORTABLE["sha256"] or prepared["kitSHA256"] != kit_sha:
        raise ValueError("The Windows runtime and browser kit must match the tagged player.")
    shutil.copyfile(manifest, runtime / "runtime.json")
    for i, part in enumerate(prepared["parts"], 1):
        name = f"runtime.part{i:03}"
        shutil.copyfile(public_file(args.cache, (name, part["sha256"]), PAGES, local and local / name), runtime / name)
    bundles = site / "bundles"
    bundles.mkdir()
    notices = public_file(args.cache, NOTICES, RELEASE, args.notices)
    shutil.copyfile(notices, bundles / "notices.zip")
    (bundles / "notices.json").write_text(json.dumps({"parts": ["notices.zip"], "size": notices.stat().st_size}))
    for name in WEB:
        (site / name).write_bytes(web_file(name, args.bunker))
    if LINUX["asset"] != f"reincomp-linux-x86_64-{VERSION}.tar.gz" or LINUX["bunkerVersion"] != PORTABLE["bunkerVersion"]:
        raise ValueError("The native runtime pin must match the release.")
    (folder / "linux").mkdir()
    base = f"https://github.com/veritr1x/reincomp/releases/download/v{VERSION}/"
    shutil.copyfile(public_file(args.cache, (LINUX["asset"], LINUX["sha256"]), base, args.linux_runtime), folder / "linux" / LINUX["asset"])
    files = {path.relative_to(folder).as_posix(): digest(path) for path in sorted(folder.rglob("*")) if path.is_file()}
    builder = {"format": 1, "version": VERSION, "bunkerVersion": PORTABLE["bunkerVersion"],
               "windowsRuntime": PORTABLE["runtimeManifestSHA256"],
               "linuxRelease": {"reincompVersion": VERSION, **LINUX}, "files": files}
    (folder / "builder.json").write_text(json.dumps(builder, indent=1) + "\n", encoding="utf-8", newline="\n")
    (folder / "README.txt").write_text(README.format(version=VERSION, bunker=PORTABLE["bunkerVersion"]), encoding="utf-8", newline="\r\n")
    return digest(folder / "builder.json")


def programs(args, folder, manifest):
    for system, name in (("windows", "reincomp-builder.exe"), ("linux", "reincomp-builder")):
        env = {**os.environ, "GOOS": system, "GOARCH": "amd64", "CGO_ENABLED": "0", "GOFLAGS": "-mod=mod"}
        subprocess.run([str(args.go), "build", "-trimpath", "-buildvcs=false",
                        "-ldflags", f"-s -w -buildid= -X main.manifestSHA256={manifest}",
                        "-o", str(folder / name), "."], cwd=HERE, env=env, check=True)


def package(args):
    args.cache.mkdir(parents=True, exist_ok=True)
    args.out.mkdir(parents=True, exist_ok=True)
    name = f"reincomp-builder-{VERSION}"
    with tempfile.TemporaryDirectory(dir=args.out) as tmp:
        folder = Path(tmp) / name
        folder.mkdir()
        programs(args, folder, stage(args, folder))
        result = Path(tmp) / (name + ".zip")
        # Stored: nearly all of it is compressed already. Fixed times, so the same inputs make the same ZIP.
        with ZipFile(result, "w", compression=ZIP_STORED) as out:
            for file in sorted(folder.rglob("*")):
                if file.is_file():
                    info = ZipInfo(f"{name}/{file.relative_to(folder).as_posix()}", (1980, 1, 1, 0, 0, 0))
                    info.external_attr = (0o755 if file.name == "reincomp-builder" else 0o644) << 16
                    with file.open("rb") as source, out.open(info, "w", force_zip64=True) as dest:
                        shutil.copyfileobj(source, dest, 1 << 20)
        result.replace(args.out / result.name)
    print(args.out / (name + ".zip"), digest(args.out / (name + ".zip")), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--go", type=Path, default=shutil.which("go"), help="Go 1.25 or newer")
    parser.add_argument("--kit", type=Path, help="local copy of the tagged public browser kit")
    parser.add_argument("--site", type=Path, help="local folder with windows/runtime (a verified Bunker Pages build, or pack's publish folder laid out so)")
    parser.add_argument("--notices", type=Path, help="local copy of the pinned notice pack")
    parser.add_argument("--linux-runtime", type=Path, help="local copy of the released native runtime")
    parser.add_argument("--bunker", type=Path, help="Bunker checkout holding the pinned commit (default: read it from GitHub)")
    arguments = parser.parse_args()
    if not arguments.go:
        parser.error("Go was not found: give --go")
    package(arguments)
