"""Create an opt-in Linux Global compiler kit from a verified native host build.

The normal Linux release and browser builder continue to use GameAssembly.so.
The destination must be new. Only native host glue, tools and recipes travel
with the fallback. The guest image comes from the player's own APK.
"""
import argparse
import hashlib
import io
import json
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import tarfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def bundle_tools(out):
    """Carry the offline compiler and linker, keeping their libraries private."""
    native = out / "tools/native"
    native.mkdir()
    licenses = out / "licenses/compiler"
    licenses.mkdir()
    tools = [Path("/usr/lib/llvm-18/bin/clang")]
    tools.extend(Path(shutil.which(name)).resolve() for name in ("ld.bfd", "as", "nm"))
    packages = set()

    def copy(source, name):
        if (native / name).exists():
            return
        shutil.copy2(source, native / name)
        filename = source.resolve()
        owner = subprocess.check_output(["dpkg-query", "-S", str(filename)], text=True)
        packages.add(owner.split(":")[0])

    for tool, name in zip(tools, ("clang", "ld", "as", "nm")):
        copy(tool, name)
    for name in ("crti.o", "crtbeginS.o", "crtendS.o", "crtn.o"):
        copy(Path(subprocess.check_output(["g++", "-print-file-name="+name], text=True).strip()), name)
    tools.extend(out / "compiler" / name for name in ("remill-lift", "poll-instrument"))
    for tool in tools:
        linked = subprocess.check_output(["ldd", tool], text=True)
        if "not found" in linked:
            raise ValueError(f"Missing compiler libraries for {tool}")
        for name, src in re.findall(r"^\s*(\S+) => (/\S+)", linked, re.M):
            if name not in ("libc.so.6", "libm.so.6", "libdl.so.2", "libpthread.so.0",
                            "librt.so.1", "libgcc_s.so.1", "libstdc++.so.6"):
                copy(Path(src), name)
    for name in sorted(packages):
        shutil.copyfile(Path("/usr/share/doc") / name / "copyright", licenses / name)
    (native / "manifest.json").write_text(json.dumps({p.name: digest(p) for p in sorted(native.iterdir())}))


def bundle(runtime, assembly, lib, toolchain, launcher, out, dialog=None):
    if (assembly / "game-region.txt").read_text().strip() != "global":
        raise ValueError("Only the Global Linux build has a startup profile")
    if digest(runtime / "GameAssembly.so") != digest(assembly / "GameAssembly.so"):
        raise ValueError("Prepared runtime and host objects must match")
    profile = ROOT / "recompiler/native/profile-global.json"
    heads = ROOT / "game/heads-il2cpp.txt"
    if digest(heads) != json.loads(profile.read_bytes())["heads"]["il2cpp"]:
        raise ValueError("Unknown Global trace list")
    if out.exists() or out.resolve().is_relative_to(runtime.resolve()):
        raise ValueError("Use a new, separate output folder")
    installed = assembly / "libil2cpp.bunker.so"
    image, patched = lib.read_bytes(), installed.read_bytes()
    if len(image) != len(patched) or len(image) % 4:
        raise ValueError("Invalid input pair")
    # Only the checked, changed ARM words are needed from the Bunker patcher.
    patches = [(i, patched[i:i+4].hex()) for page in range(0, len(image), 4096)
               if image[page:page+4096] != patched[page:page+4096]
               for i in range(page, min(page+4096, len(image)), 4)
               if image[i:i+4] != patched[i:i+4]]
    if not 0 < len(patches) < 4096:
        raise ValueError("Unexpected Bunker patches")
    cmake = assembly / "cmake"
    args = shlex.split((cmake / "CMakeFiles/GameAssembly.dir/link.txt").read_text())
    wrap = [arg for arg in args if arg.startswith("-Wl,--wrap=")]
    objects = [cmake / name for part in args if part.startswith("@CMakeFiles/")
               for name in shlex.split((cmake / part[1:]).read_text())]
    guest = [p for p in objects if re.fullmatch(r"shard-\d{5}\.o", p.name)]
    if len(guest) != 8383 or any(p.name != f"shard-{i:05d}.o" for i,p in enumerate(guest)):
        raise ValueError("Expected all Global Linux objects in trace order")
    host = [p for p in objects if p.parent != guest[0].parent]
    if objects != host + guest or any(not p.is_relative_to(cmake) for p in host):
        raise ValueError("Unexpected link order")
    table, = (i for i, obj in enumerate(host) if obj.name == "game_traces.S.o")
    if (assembly / "unlinked.inc").read_text().strip():
        raise ValueError("A staged Linux kit requires a complete trace table")
    shutil.copytree(runtime, out, ignore=shutil.ignore_patterns("GameAssembly.so"))
    kit = out / "compiler"
    kit.mkdir()
    shutil.copyfile(launcher, out / "launcher")
    (out / "launcher").chmod(0o755)
    ui = out / "tools/first-launch-ui"
    if dialog:
        shutil.copyfile(dialog, ui)
    else:
        flags = subprocess.check_output(["pkg-config", "--cflags", "--libs", "gtk+-3.0"], text=True)
        subprocess.run(["gcc", "-O2", HERE / "first_launch_ui.c", "-o", ui, *shlex.split(flags)], check=True)
    ui.chmod(0o755)
    for script in ("web_launch.py", "local_compiler.py"):
        shutil.copyfile(HERE / script, out / "tools" / script)
    for script in ("package_assets.py", "desktop_bundles.py", "desktop_shader.py"):
        shutil.copyfile(ROOT / "build/native_player" / script, out / "tools" / script)
    for i, obj in enumerate(host):
        shutil.copyfile(obj, kit / f"host-{i:03d}.o")
    shutil.copyfile(cmake / "field-vm/x86_64-unknown-linux-gnu/release/libreincomp_field.a", kit / "field.a")
    shutil.copyfile(cmake / "player-exports.map", kit / "exports.map")
    for src in (heads, profile, HERE / "linux-startup.json", assembly / "patches.json", ROOT / "recompiler/lift_all.py",
                ROOT / "recompiler/tools/lift_new_traces.py", ROOT / "recompiler/tools/build_spring_group.py",
                ROOT / "build/native_player/abi-2019.4.29f1/spring_group.entries"):
        shutil.copyfile(src, kit / src.name)
    for name in ("remill-lift", "poll-instrument", "aarch64.bc"):
        shutil.copy2(toolchain / name, kit / name)
    bundle_tools(out)
    subprocess.run(["gcc", "-fPIC", "-fvisibility=hidden", "-O2", "-c", HERE / "staged_loader.c",
                    "-o", kit / "loader.o"], check=True)
    recipe = dict(lib=digest(lib), patched=digest(installed), patches=patches, wrap=wrap,
                  traceTable=f"host-{table:03d}.o",
                  files={p.name:digest(p) for p in sorted(kit.iterdir())})
    (kit / "plan.json").write_text(json.dumps(recipe, sort_keys=True))
    print(f"Created Linux fallback with {len(host)} native host objects at {out}")


def package(runtime, inputs, archive):
    """Use the original local download inputs. Never include saves or caches."""
    files = ["game.apk", "global-metadata.dat", "original-master.bin.e", "20240404193219.bin.e", "notices.zip"]
    for name in files:
        if not (inputs / name).is_file():
            raise FileNotFoundError(inputs / name)
    profile = json.loads((runtime / "compiler/profile-global.json").read_bytes())
    if digest(inputs / "game.apk") != profile["apk"]:
        raise ValueError("Expected the original Global APK")
    if (runtime / "GameAssembly.so").exists() or archive.is_relative_to(runtime):
        raise ValueError("Use a separate archive and a compiler-only runtime")
    tag = hashlib.sha256()
    for name in ("compiler/plan.json", "tools/native/manifest.json", "tools/local_compiler.py",
                 "tools/web_launch.py", "tools/first-launch-ui", "launcher"):
        tag.update(digest(runtime / name).encode())
    name = "runtime-" + tag.hexdigest()[:16]
    script = (HERE / "offline_play.sh").read_text().replace("@RUNTIME@", name).encode()
    base = "Reincarnation/"
    with tarfile.open(archive, "x") as tar:
        play = tarfile.TarInfo(base + "Play.sh")
        play.mode, play.size = 0o755, len(script)
        tar.addfile(play, io.BytesIO(script))
        for member in files:
            tar.add(inputs / member, base + member, recursive=False)
        tar.add(runtime, base + name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "assembly", "lib", "toolchain", "launcher", "out"):
        parser.add_argument("--"+key, type=Path, required=True)
    parser.add_argument("--package-inputs", type=Path, help="Folder with Global game inputs for a local tar")
    parser.add_argument("--archive", type=Path, help="Output .tar for --package-inputs")
    parser.add_argument("--dialog", type=Path, help="Use an already built first_launch_ui.c GTK executable")
    args = vars(parser.parse_args())
    inputs, archive = args.pop("package_inputs"), args.pop("archive")
    if bool(inputs) != bool(archive):
        parser.error("Use --package-inputs and --archive together")
    bundle(**{key:value.resolve() if value else None for key,value in args.items()})
    if inputs:
        package(args["out"].resolve(), inputs.resolve(), archive.resolve())
