"""Collect the game's shader programs from the player's own game files.

    python shader_library.py LIST BUNDLES PLAYER OUT

The graphics driver builds a shader program when a scene first needs it, and
the game stands still meanwhile. shader-build.h hands the driver all of them
before the game starts. This script puts them in one file for it, with the
texts and attribute locations that Unity itself uses, so that the driver finds
them again in its own store.

LIST (shader-bundles.txt) names files that together hold every program the game
can use. BUNDLES is the game's assetbundle folder and PLAYER the data folder of
the Unity player. A file that is missing or damaged is left out. Whole percentages go to stdout.
It stops when its stdin closes.

OUT holds "RESHADE1", then in little-endian 32-bit numbers how many texts and
programs there are, the length of each text, and for each program the texts of
its vertex shader, its fragment shader and its attribute names (separated by
spaces, in the order of their locations). The texts themselves come last.
"""
from concurrent.futures import ProcessPoolExecutor
import multiprocessing
import os
from pathlib import Path
import re
import struct
import sys
import threading

sys.path.insert(0, str(Path(__file__).resolve().parent))
import desktop_bundles
import lz4.block
import UnityPy
from UnityPy.files import SerializedFile

MAGIC = b"RESHADE1"
PROGRAM = re.compile(rb"#ifdef VERTEX\n([^\0]*?)\n#endif\n#ifdef FRAGMENT\n([^\0]*)\n#endif")
ATTRIBUTE = re.compile(rb"^\s*(?:layout\([^)]*\)\s*)?in\s+(?:(?:high|medium|low)p\s+)?\w+\s+(in_([A-Z]+)(\d*))\s*;", re.M)
# Unity 2019 puts this number, five others and the names of the options it was built with in front of each program.
HEADER = struct.pack("<I", 201806140)
# Options of Unity's post-processing that the game never turns on: pictures for headsets, and effects of no scene here.
NO_EFFECT = {b"STEREO_INSTANCING_ENABLED", b"STEREO_DOUBLEWIDE_TARGET", b"GRAIN", b"DISTORT", b"CHROMATIC_ABERRATION",
             b"COLOR_GRADING_HDR_3D", b"COLOR_GRADING_LDR_2D"}
# Unity's older lighting. The game's render pipeline has its own and takes only the shadows from these.
OLDER = ("Standard", "Legacy Shaders/Diffuse", "Legacy Shaders/VertexLit", "Legacy Shaders/Transparent/",
         "Hidden/Internal-Deferred", "Hidden/Internal-PrePassLighting", "Hidden/Internal-ScreenSpaceShadows",
         "Hidden/Internal-DepthNormalsTexture", "Hidden/Internal-MotionVectors", "Hidden/Internal-ODSWorldTexture")
# Shaders that come with that pipeline, for all of its settings. The game's are lights per pixel and cascaded shadows.
ANY_LIGHTING = ("Lightweight Render Pipeline/Lit", "_SG_standard_01")
# Unity numbers the attributes a program uses in the order of its vertex channels.
CHANNELS = [b"POSITION", b"NORMAL", b"TANGENT", b"COLOR", b"TEXCOORD", b"BLENDWEIGHT", b"BLENDWEIGHTS", b"BLENDINDICES"]
# Fights use these most, so they come first: the player can skip the rest.
FIRST = ("Applibot/", "Dark/", "Lightweight Render Pipeline/Dark/")


def unmask(raw, name):
    """Reverse the game's mask of a bundle's first 256 bytes, or of all of it."""
    if raw[:1] not in (b"1", b"2"):
        return raw
    path = name.removesuffix(".assetbundle").replace("/", ")").encode()
    mask = bytearray(2 * len(path))
    mask[::2] = path
    mask[::-2] = bytes(c ^ 255 for c in path)
    key = 0xBB
    for byte in mask:
        key = (key >> 1 | (key & 1) << 7) ^ byte
    end = min(256, len(raw)) if raw[:1] == b"1" else len(raw)
    clear = bytes(raw[i] ^ mask[i % len(mask)] ^ key for i in range(1, end))
    return b"U" + clear + raw[end:]


def engine_text(text):
    """The text as Unity hands it to the driver, after desktop_shader.py's change of its version line."""
    return re.sub(rb"\A#version 3[012]0 es", b"#version 450   ", text).rstrip()


def attributes(vertex):
    found = {name: (CHANNELS.index(channel), int(number or 0)) for name, channel, number in ATTRIBUTE.findall(vertex)
             if channel in CHANNELS}
    return b" ".join(sorted(found, key=found.get))


def options(chunk, end):
    """The options that the program whose text starts at END was built with."""
    found, header = set(), chunk.rfind(HEADER, 0, end)
    if header < 0:
        return found
    place = header + 24
    for _ in range(2):  # those of every shader, then the shader's own
        count, = struct.unpack_from("<I", chunk, place)
        place += 4
        for _ in range(count):
            size, = struct.unpack_from("<I", chunk, place)
            found.add(chunk[place + 4:place + 4 + size])
            place += 4 + (size + 3) // 4 * 4
    return found


def unused(name, built_with):
    """Whether the game never draws with a program of the shader NAME."""
    if name.startswith("Hidden/PostProcessing/"):
        return not NO_EFFECT.isdisjoint(built_with)
    if name.startswith(OLDER):
        return b"SHADOWS_DEPTH" not in built_with
    return name in ANY_LIGHTING and (b"_ADDITIONAL_LIGHTS_VERTEX" in built_with or
                                     built_with & {b"_MAIN_LIGHT_SHADOWS", b"_MAIN_LIGHT_SHADOWS_CASCADE"} == {b"_MAIN_LIGHT_SHADOWS"})


def shader_programs(shader):
    """(vertex, fragment) of each program in a Shader object that the game can use with OpenGL."""
    name = shader.m_ParsedForm.m_Name
    for platform, places, sizes, lengths in zip(shader.platforms, shader.offsets, shader.compressedLengths,
                                                shader.decompressedLengths):
        if platform not in (9, 15):  # OpenGL ES 3, which the player converts, and OpenGL
            continue
        for place, size, length in zip(places, sizes, lengths):
            chunk = lz4.block.decompress(bytes(shader.compressedBlob[place:place + size]), length)
            for program in PROGRAM.finditer(chunk):
                vertex, fragment = program.groups()
                if b"\n#ifdef GEOMETRY\n" not in fragment and not unused(name, options(chunk, program.start())):
                    yield engine_text(vertex), engine_text(fragment)


def file_programs(source):
    """The programs in one file of the list, as (shader name, vertex, fragment)."""
    path, name = source
    try:
        loaded = UnityPy.load(unmask(Path(path).read_bytes(), name)).file
        found = []
        for asset in [loaded] if isinstance(loaded, SerializedFile) else loaded.files.values():
            for item in asset.objects.values() if isinstance(asset, SerializedFile) else ():
                if item.type.name == "Shader":
                    shader = item.read()
                    found += {(shader.m_ParsedForm.m_Name, *program): None for program in shader_programs(shader)}
        return found
    except FileNotFoundError:
        return None
    except Exception as error:
        print(f"{name}: {error!r}", file=sys.stderr)
        return None


def write_library(programs, out):
    texts, rows = {}, []
    for vertex, fragment in programs:
        rows += (texts.setdefault(text, len(texts)) for text in (vertex, fragment, attributes(vertex)))
    pending = out.with_name(out.name + ".part")
    with pending.open("wb") as stream:
        numbers = [len(texts), len(programs), *map(len, texts), *rows]
        stream.write(MAGIC + struct.pack(f"<{len(numbers)}I", *numbers))
        stream.writelines(texts)
    os.replace(pending, out)


def stop_with_stdin():
    """Stop this program and its workers when its stdin closes. The workers get an empty stdin of their own,
    because Windows would let them wait for the reading here before they can start."""
    launcher = os.fdopen(os.dup(0), "rb")
    with open(os.devnull, "rb") as nothing:
        os.dup2(nothing.fileno(), 0)

    def wait():
        launcher.read()
        for worker in multiprocessing.active_children():
            worker.terminate()
        os._exit(1)

    threading.Thread(target=wait, daemon=True).start()


def collect(listing, bundles, player, out):
    names = listing.read_text("utf-8").split()
    # The list's own name for the player's data folder.
    sources = [(str(player / name[7:]) if name.startswith("player/") else str(bundles / name), name) for name in names]
    programs, read = {}, 0
    workers = max(1, min(4, (os.cpu_count() or 1) // 2))
    with ProcessPoolExecutor(workers, multiprocessing.get_context("spawn"), desktop_bundles.configure_worker) as pool:
        for done, found in enumerate(pool.map(file_programs, sources, chunksize=4), 1):
            read += found is not None
            for name, *program in found or ():
                programs.setdefault(tuple(program), name)
            print(f"progress {100 * done // len(sources)}", flush=True)
    ordered = sorted(programs, key=lambda program: not programs[program].startswith(FIRST))
    write_library(ordered, out)
    print(f"{len(ordered)} programs from {read} of {len(sources)} files", flush=True)


if __name__ == "__main__":
    stop_with_stdin()
    collect(*map(Path, sys.argv[1:]))
