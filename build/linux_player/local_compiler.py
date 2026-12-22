"""Linux Global first-launch driver. Used only by explicit offline kits."""
import base64
from concurrent.futures import ThreadPoolExecutor, as_completed
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
from zipfile import ZipFile
import zlib

KIT = Path(__file__).resolve().parents[1] / "compiler"
NATIVE = KIT.parent / "tools/native"
CLANG = NATIVE / "clang"
TARGET = "x86_64-linux-gnu"
POLL = "--speed --inline-poll=state --direct-calls=state --inline-stores"
# The pinned Global initializer has 607 independent store sequences. These
# are the same complete-store boundaries as recompiler/native/staged.mjs.
CUTS = tuple(0x826ac718 + 0xc60*i for i in range(33))
SEPARATE = {0x825b208c, 0x826abb34, *CUTS}
# High fan-out entries took much longer than their address ranges suggest
# in the Global startup measurements. Begin those while all lanes are free.
EXPENSIVE = {0x841e55f0, 0x831b4ae8, 0x828c1ef4, 0x828a3b4c}
# Restoring a save can take different paths through these Global modules
# between the download prompt and the Cage. Keep both modules resident.
SAVE_MODULES = {301, 842}
# These first appear while restoring a save after the title screen. Build
# them in observed order while the player starts, ahead of speculative work.
SAVE_PREFETCH = (269, 272, 268)
# External functions called from the Global IL2CPP objects. Index after the
# game's trace table. Data references use a local, frozen filter in each DSO.
HELPERS = """__bunker_guest_call __bunker_guest_call_finish __bunker_guest_poll_requested
__bunker_guest_poll_slow __bunker_guest_transfer_pending __remill_aarch64_clear_exclusive
__remill_aarch64_load_exclusive __remill_aarch64_load_exclusive_pair
__remill_aarch64_store_exclusive __remill_aarch64_store_exclusive_pair
__remill_atomic_begin __remill_atomic_end __remill_barrier_load_store
__remill_barrier_store_store __remill_error __remill_jump __remill_sync_hyper_call""".split()


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def generation():
    recipe = sha(KIT / "plan.json") + sha(Path(__file__))
    return hashlib.sha256(recipe.encode()).hexdigest()[:16]


def startup_entries(heads, profile, wrapped):
    tiers = zlib.decompress(base64.b64decode(profile["tiers"]))[-len(heads):]
    if len(tiers) != len(heads) or max(tiers) > 6:
        raise ValueError("Invalid startup profile")
    required = set(wrapped)
    for key in ("shutdown", "login", "savedTitle", "savedCage"):
        required.update(profile[key])
    if not required.issubset(heads):
        raise ValueError("Missing startup entries")
    required.update(pc for pc, tier in zip(heads, tiers) if tier <= 3)
    return required


def startup_batches(heads, resident):
    """Pack only hot entries, using the next original head to estimate size."""
    batch, size = [], 0
    for i, pc in enumerate(heads):
        if pc not in resident:
            continue
        length = heads[i+1] - pc if i+1 < len(heads) else 64
        if batch and (len(batch) >= 128 or size + length > 11000 or pc in SEPARATE):
            yield batch
            batch, size = [], 0
        if pc in SEPARATE:
            yield [pc]
        else:
            batch.append(pc)
            size += length
    if batch:
        yield batch


def partition(jobs, heads, resident):
    # Keep the original 512-slot module numbers for deferred calls. A mixed
    # object contains only its cold entries. Hot entries go into separate
    # objects, retaining the original trace boundaries for the lifter.
    cold = set()
    for index, entries, boundaries, digest in jobs:
        rest = [pc for pc in entries if pc not in resident]
        jobs[index] = (index, rest, boundaries, digest)
        if rest:
            cold.add(index)
    start = len(jobs)
    for batch in startup_batches(heads, resident):
        jobs.append((len(jobs), batch, *jobs[0][2:]))
    # Append the remaining objects intact so the profiled batches stay stable.
    early = sorted(i for i in cold if i//8 in SAVE_MODULES)
    resident.update(pc for i in early for pc in jobs[i][1])
    return [*range(start, len(jobs)), *early], cold.difference(early)


def worker_count(background):
    available = len(os.sched_getaffinity(0))
    memory = int(re.search(r"MemAvailable:\s+(\d+)", Path("/proc/meminfo").read_text())[1]) // 1048576
    return max(1, min(memory, available-1, 2 if background else 13))


def inputs(root, cache, plan):
    profile = json.loads((KIT/"profile-global.json").read_bytes())
    heads = [int(s, 16) for s in (KIT/"heads-il2cpp.txt").read_bytes().split()]
    if len(heads) != 536477 or sorted(set(heads)) != heads:
        raise ValueError("Unsupported Linux trace list")
    apk = root/"game.apk"
    lib = cache/"libil2cpp.bunker.so"
    if not lib.is_file() or sha(lib) != plan["patched"]:
        if sha(apk) != profile["apk"]:
            raise ValueError("This compiler needs the original Global 3.7.1 ARM64 APK")
        with ZipFile(apk) as archive:
            image = bytearray(archive.read("lib/arm64-v8a/libil2cpp.so"))
        if hashlib.sha256(image).hexdigest() != plan["lib"]:
            raise ValueError("Unknown original game library")
        for offset, data in plan["patches"]:
            image[offset:offset+4] = bytes.fromhex(data)
        if hashlib.sha256(image).hexdigest() != plan["patched"]:
            raise ValueError("Patched game library mismatch")
        pending = cache/"lib.tmp"
        pending.write_bytes(image)
        pending.replace(lib)
    wrapped = [int(flag.split("sub_")[1], 16) for flag in plan["wrap"]]
    wrapped.extend(int(s,16) for s in (KIT/"spring_group.entries").read_text().split())
    wrapped.extend(int(pc, 16) for pc in json.loads((KIT/"linux-startup.json").read_bytes()))
    resident = startup_entries(heads, profile, wrapped)
    return heads, resident


def builder(root, state, mode, player):
    background = mode == "resume"
    if background:
        os.nice(15)
    for name, expected in json.loads((NATIVE/"manifest.json").read_bytes()).items():
        if Path(name).name != name or sha(NATIVE/name) != expected:
            raise ValueError("Damaged Linux compiler tool: "+name)
    os.environ["LD_LIBRARY_PATH"] = str(NATIVE)
    plan = json.loads((KIT/"plan.json").read_bytes())
    for name, expected in plan["files"].items():
        if Path(name).name != name or sha(KIT/name) != expected:
            raise ValueError("Damaged Linux compiler input: "+name)
    gen = generation()
    # Mixed groups differ from full release objects. Never reuse a changed
    # schedule's job numbers across modes or compiler versions.
    staged = mode != "all"
    cache = state/("compiler-"+(gen if staged else sha(KIT/"plan.json")[:16]))
    cache.mkdir(mode=0o700, exist_ok=True)
    if cache.is_symlink():
        raise ValueError("Invalid compiler cache")
    # Play.sh owns the installation lock. A group stop may have interrupted
    # a compiler before it could discard its temporary IR or module.
    scratch = cache/"work"
    if scratch.exists():
        shutil.rmtree(scratch)
    scratch.mkdir(mode=0o700)
    heads, resident = inputs(root, cache, plan)
    head_file = KIT/"heads-il2cpp.txt"
    if staged:
        if set(CUTS).intersection(heads):
            raise ValueError("Unexpected Global initializer boundaries")
        heads = sorted([*heads, *CUTS])
        resident.update(CUTS)
        head_file = scratch/"heads.txt"
        head_file.write_text("".join(f"{pc:#x}\n" for pc in heads))
    workers = worker_count(background)
    out = cache/"traces"
    compiled = player/"compiled"
    sys.path.insert(0, str(KIT))
    import lift_all
    start = time.monotonic()

    def schedule(lift, jobs):
        if len(jobs) != (len(heads)+63)//64:
            raise ValueError("Invalid Linux compiler job count")

        def build(index):
            index, result = lift(jobs[index])
            if result["defs"] != jobs[index][1]:
                raise ValueError(f"Inconsistent trace index in group {index}")
            return index

        if staged:
            selected, remaining = partition(jobs, heads, resident)
            if background:
                return resume(compiled, out, heads, remaining, build, workers, gen, jobs)
            order = sorted(selected, key=lambda i: (not EXPENSIVE.intersection(jobs[i][1]),
                                                     not SEPARATE.intersection(jobs[i][1])))
        else:
            selected = range(len(jobs))
            heavy = (2293, 6539, 5570, 2690)
            order = [*heavy, *(i for i in selected if i not in heavy)]
        print(f"Linux {mode}: {len(resident) if staged else len(heads)} of {len(heads)} entries, "
              f"{len(selected)} jobs, {workers} workers", flush=True)
        table = scratch/"directory.o" if staged else None
        with ThreadPoolExecutor(workers) as pool:
            # Prepare the linker inputs alongside ordinary jobs. These use
            # the same pool and never raise the foreground worker limit.
            split = len(order)*2//3
            pending = [pool.submit(build, i) for i in order[:split]]
            spring = pool.submit(make_spring, cache)
            if table:
                directory_job = pool.submit(assemble, table, directory(heads, resident, gen))
            pending.extend(pool.submit(build, i) for i in order[split:])
            last_report = start
            for n, future in enumerate(as_completed(pending), 1):
                future.result()
                now = time.monotonic()
                if now - last_report >= 1 or n == len(selected):
                    print(f"{now-start:.2f}s Compiling game code {n}/{len(selected)}", flush=True)
                    last_report = now
            spring.result()
            if table:
                directory_job.result()
        link_player(player, cache, plan, selected, table, gen)
        print(f"Built GameAssembly.so in {time.monotonic()-start:.2f}s", flush=True)

    lift_all.main(["--lib", str(cache/"libil2cpp.bunker.so"), "--bias", "0x80000000",
                   "--heads", str(head_file), "--target", TARGET, "--toolchain", str(KIT),
                   "--poll", str(KIT/"poll-instrument"), "--clang", str(CLANG), "--shard-size", "64",
                   "--jobs", str(workers), "--entry-only", "--out", str(out), "--patches", str(KIT/"patches.json"),
                   "--image-cache", str(cache/"images"), "--scratch", str(scratch)], schedule=schedule)


def make_spring(cache):
    spring = cache/"spring"
    if (spring/"spring.rsp").is_file() and (spring/"spring.o").is_file():
        return
    image, = (cache/"images").glob("*.bin")
    subprocess.run([sys.executable, "-IB", KIT/"build_spring_group.py", "--image", image,
                    "--image-sha256", image.stem, "--heads", KIT/"heads-il2cpp.txt", "--lifter", KIT/"remill-lift",
                    "--semantics", KIT, "--instrumenter", KIT/"poll-instrument", "--clang", CLANG,
                    "--output", spring, "--entries", KIT/"spring_group.entries", "--target", TARGET,
                    "--poll-flags", POLL], check=True)



def assemble(path, lines):
    source = path.with_suffix(".s")
    with source.open("w") as f:
        for line in lines:
            print(line, file=f)
        print('.section .note.GNU-stack,"",@progbits', file=f)
    subprocess.run([NATIVE/"as", "--64", "-o", path, source], check=True)


def directory(heads, resident, gen):
    yield ".data\n.p2align 3\n.globl linux_slots\nlinux_slots:"
    yield f".rept {len(heads)}\n.quad linux_resolve\n.endr"
    yield '.section .data.rel.ro,"aw",@progbits\n.p2align 3'
    # The extra initializer boundaries must be reachable through ordinary
    # runtime dispatch as well as direct calls. Use the same sorted indices.
    yield ".globl linux_game_traces\n.hidden linux_game_traces\nlinux_game_traces:"
    for pc in heads:
        yield f".quad 0x{pc:x},sub_{pc:x}"
    yield ".globl linux_game_trace_count\n.hidden linux_game_trace_count"
    yield f"linux_game_trace_count: .quad {len(heads)}"
    yield f".globl linux_generation\nlinux_generation: .quad 0x{gen}"
    yield f".globl linux_helper_count\nlinux_helper_count: .quad {len(HELPERS)}"
    yield ".globl linux_helpers\nlinux_helpers: .quad " + ",".join(HELPERS)
    yield ".text"
    for i, pc in enumerate(heads):
        if pc not in resident:
            yield f".globl sub_{pc:x}\nsub_{pc:x}: movl " + "$" + f"{i}, %ecx\njmp *linux_slots+{8*i}(%rip)"


def link_player(player, cache, plan, selected, table, gen):
    print("Linking Linux game code…", flush=True)
    result = player/"GameAssembly.so"
    with tempfile.TemporaryDirectory(dir=cache) as scratch:
        tmp = Path(scratch)
        objs = sorted(KIT.glob("host-*.o"))
        if table:
            objs.remove(KIT/plan["traceTable"])
            objs.extend([KIT/"loader.o", table])
        objs.extend(cache/"traces"/f"shard-{i:05d}.o" for i in selected)
        # A response file avoids ARG_MAX, including installs with spaces.
        rsp = tmp/"link.rsp"
        rsp.write_text("".join(json.dumps(str(obj), ensure_ascii=False)+"\n" for obj in objs))
        # Match the release driver without requiring the GCC development
        # packages on the player's machine. Avoid stale absolute cache paths.
        spring = cache/"spring"
        flags = plan["wrap"] + shlex.split((spring/"spring.rsp").read_text())[1:]
        wraps = [arg for flag in flags for arg in flag.removeprefix("-Wl,").split(",")]
        subprocess.run([NATIVE/"ld", "--build-id", "--eh-frame-hdr", "-m", "elf_x86_64", "--hash-style=gnu",
                        "--as-needed", "-shared", "-z", "relro", "-o", tmp/result.name, NATIVE/"crti.o",
                        NATIVE/"crtbeginS.o", "-z", "defs", "--version-script="+str(KIT/"exports.map"),
                        *wraps, spring/"spring.o", "-soname", "GameAssembly.so", "@"+str(rsp), KIT/"field.a",
                        "-l:libatomic.so.1", "-l:libcrypto.so.3", "-l:libGL.so.1", "-l:libX11.so.6",
                        "-l:libstdc++.so.6", "-l:libm.so.6", "-l:libgcc_s.so.1", "-l:libc.so.6",
                        "-l:ld-linux-x86-64.so.2", "-l:libgcc_s.so.1", NATIVE/"crtendS.o", NATIVE/"crtn.o"], check=True)
        (tmp/result.name).replace(result)
    if table:
        (player/"compiled").mkdir()
        (player/"compiled/generation").write_text(gen)


def module_source(module, gen, entries, imports):
    yield ".bss\n.p2align 3\n.globl __bunker_guest_override_filter"
    yield ".hidden __bunker_guest_override_filter\n__bunker_guest_override_filter: .zero 8192"
    yield ".data\n.p2align 3\n.globl staged_module\nstaged_module:"
    yield f".quad 0x{gen},{module},{len(entries)},{len(imports)},__bunker_guest_override_filter"
    for i, pc in entries:
        yield f".quad {i},sub_{pc:x}"
    for j, (_, index) in enumerate(imports):
        yield f".quad {index}\n.Limport{j}: .quad 0"
    yield ".text"
    for j, (name, _) in enumerate(imports):
        yield f".globl {name}\n.hidden {name}\n{name}: jmp *.Limport{j}(%rip)"


def link_module(module, indices, compiled, out, jobs, lookup, gen):
    entries = [(lookup[f"sub_{pc:x}"], pc) for index in indices for pc in jobs[index][1]]
    objs = [out/f"shard-{index:05d}.o" for index in indices]
    own = {f"sub_{pc:x}" for _,pc in entries}
    symbols = subprocess.check_output([NATIVE/"nm", "-u", *objs], text=True)
    needed = set(re.findall(r"^\s+U (\w+)$", symbols, re.M)) - own
    imports = sorted((name, lookup[name]) for name in needed if name in lookup)
    with tempfile.TemporaryDirectory(dir=out.parent/"work") as scratch:
        temp = Path(scratch)
        assemble(temp/"imports.o", module_source(module, gen, entries, imports))
        (temp/"symbols").write_text("{ global: staged_module; local: *; };")
        subprocess.run([NATIVE/"ld", "-shared", "-z", "defs", "--version-script="+str(temp/"symbols"),
                        "-o", temp/"module.so", *objs, temp/"imports.o", "-l:libm.so.6"], check=True)
        (temp/"module.so").replace(compiled/f"{module}.so")


def resume(compiled, out, heads, remaining, build, workers, gen, jobs):
    if (compiled/"generation").read_text() != gen:
        raise ValueError("Incompatible startup runtime")
    groups = {}
    for i in sorted(remaining):
        groups.setdefault(i//8, []).append(i)
    groups = {k:v for k,v in groups.items() if not (compiled/f"{k}.so").is_file()}
    priority = {k: groups[k] for k in SAVE_PREFETCH if k in groups}
    groups = priority | groups
    lookup = {f"sub_{pc:x}":i for i,pc in enumerate(heads)}
    lookup.update({name:len(heads)+i for i,name in enumerate(HELPERS)})
    print(f"Remaining modules {len(groups)}", flush=True)
    with ThreadPoolExecutor(workers) as pool:
        while groups:
            # Leave a worker free during ordinary play. Use both for the
            # short save prefetch and for requests blocking a game thread.
            mid = next(iter(groups))
            lanes = workers if mid in priority else 1
            for request in compiled.glob("need-*"):
                match = re.fullmatch(r"need-(\d+)", request.name)
                if match and int(match[1]) in groups:
                    mid = int(match[1])
                    lanes = workers
                    break
                request.unlink(missing_ok=True)
            indices = groups[mid]
            pending = [i for i in indices if not (out/f"shard-{i:05d}.done").exists()]
            if pending:
                list(pool.map(build, pending[:lanes]))
                continue
            list(pool.map(build, indices))
            link_module(mid, indices, compiled, out, jobs, lookup, gen)
            (compiled/f"need-{mid}").unlink(missing_ok=True)
            del groups[mid]
            print(f"Ready module {mid}", flush=True)
    (compiled/"complete").write_text(gen)


def watch_launcher():
    # Only the launcher holds the write end. If it disappears, terminate
    # this private process group, including any in-flight tool invocations.
    while os.read(0, 1):
        pass
    os.killpg(os.getpid(), signal.SIGKILL)


if __name__ == "__main__":
    mode, base, state, dest = sys.argv[1:]
    if mode not in ("background", "all", "resume"):
        raise SystemExit("Unknown Linux compilation mode")
    if os.environ.pop("REINCOMP_COMPILER_WATCH", "") == "1":
        if os.getpgrp() != os.getpid():
            raise SystemExit("Compiler needs its own process group")
        threading.Thread(target=watch_launcher, daemon=True).start()
    try:
        builder(Path(base), Path(state), mode, Path(dest))
    except BaseException:
        if mode == "resume":
            (Path(dest)/"compiled/failed").touch()
        raise
