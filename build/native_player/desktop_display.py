"""Desktop choices for Pod Programs' authenticated Display page."""
from itertools import islice
import os
from pathlib import Path
import sys
from tempfile import NamedTemporaryFile
from typing import NamedTuple
from urllib.error import HTTPError
from urllib.request import Request as ControlRequest, urlopen

from fastapi import APIRouter, Form, Request

WINDOW_MODES = {"windowed": "Windowed", "borderless": "Borderless fullscreen", "exclusive": "Exclusive fullscreen"}
# Off: frames go out as soon as they are drawn, above the screen's refresh rate too, and may tear.
# On: every frame waits for the screen, so the frame rate stops at its refresh rate.
VSYNC = {"off": "Off", "on": "On"}
# On: the converted world and model textures are stored as DXT1/DXT5 (desktop_bundles.py). Off: as RGBA32,
# four to eight times the graphics memory. Each has its own converted cache, filled as the game loads.
TEXTURE_COMPRESSION = {"on": "On", "off": "Off (more graphics memory)"}
SHADOW_MAPS = {"0": "Game default", "2048": "High (2048)", "4096": "Ultra (4096)"}
SHADOW_LEVELS = (("shadow_strength", "Cast strength", 100, 0, 150),
                 ("shadow_detail", "Dark detail", 0, 0, 100))
# Software draws with Mesa's llvmpipe on the CPU, for a GPU driver that crashes the game or leaves it
# black. The launcher reads renderer= from display.conf (launcher/renderer.go).
RENDERERS = {"gpu": "GPU", "software": "Software (slow)"}
# Shown instead of GPU while the launcher draws with Software after crashes. It keeps count in data/start-crashes.
FOR_NOW = "for_now"
# The scene drawn larger than the window and shrunk to it (the plugin's REINCOMP_SUPERSAMPLE on Windows, the display
# file's supersample on Linux; launcher/display.go, launcher/linux.go):
# the game has no anti-aliasing, and this smooths its edges for that many more pixels every frame.
SUPERSAMPLE = {"off": "Off", "150": "1.5× the window", "200": "2× the window"}
HDR_LEVELS = (("hdr_peak", "Peak brightness", 400, 400, 4000),
              ("hdr_paper", "Paper white", 160, 80, 400),
              ("hdr_ui", "UI brightness", 140, 80, 400))
# Keep the original hdr_color key so existing saturation settings survive upgrades.
HDR_COLORS = (("hdr_color", "Saturation", 100, 0, 200),
              ("hdr_hue", "Hue", 0, -180, 180),
              ("hdr_warmth", "Warmth", 0, -100, 100),
              ("hdr_contrast", "Contrast", 100, 50, 150),
              ("hdr_midtones", "Midtones", 100, 50, 150))
# Mesa's DLLs, which the Windows launcher places beside the player for a Software start.
SOFTWARE_DLLS = ("opengl32.dll", "libgallium_wgl.dll")
# Windows' class of display adapters: one subkey per adapter with a driver.
DISPLAY_CLASS = r"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}"


class Card(NamedTuple):
    id: str  # PCI vendor and device, "10de:2684": gpu= in display.conf
    name: str
    dlss: bool  # NVIDIA's, with its own driver


def windows_cards():
    """The cards in this PC that have an OpenGL driver. gpu-choice.h finds the chosen one the same way."""
    import ctypes
    from ctypes import c_int, c_uint, c_ulong, c_void_p

    class Adapter(ctypes.Structure):  # D3DKMT_ADAPTERINFO
        _fields_ = [("handle", c_uint), ("luid", c_ulong * 2), ("sources", c_ulong), ("regions", c_int)]

    class Adapters(ctypes.Structure):  # D3DKMT_ENUMADAPTERS2
        _fields_ = [("count", c_ulong), ("list", ctypes.POINTER(Adapter))]

    class Question(ctypes.Structure):  # D3DKMT_QUERYADAPTERINFO
        _fields_ = [("handle", c_uint), ("type", c_int), ("answer", c_void_p), ("size", c_uint)]

    if hasattr(ctypes.WinDLL("ntdll"), "wine_get_version"):
        return []  # Proton draws with Linux's OpenGL, which has its own choice of card
    gdi = ctypes.WinDLL("gdi32")
    adapters = (Adapter * 64)()
    listed = Adapters(len(adapters), adapters)
    if gdi.D3DKMTEnumAdapters2(ctypes.byref(listed)) < 0:
        return []
    cards = {}
    for adapter in adapters[:listed.count]:
        driver, names, ids = ctypes.create_unicode_buffer(264), ctypes.create_unicode_buffer(1040), (c_uint * 7)()
        # KMTQAITYPE_UMOPENGLINFO, _ADAPTERREGISTRYINFO and _PHYSICALADAPTERDEVICEIDS
        answered = all(gdi.D3DKMTQueryAdapterInfo(ctypes.byref(Question(
            adapter.handle, kind, ctypes.addressof(answer), ctypes.sizeof(answer)))) >= 0
            for kind, answer in ((2, driver), (8, names), (31, ids)))
        gdi.D3DKMTCloseAdapter(ctypes.byref(c_uint(adapter.handle)))
        if answered and driver.value:
            card = f"{ids[1]:04x}:{ids[2]:04x}"
            cards.setdefault(card, Card(card, names.value, ids[1] == 0x10DE))
    return sorted(cards.values(), key=lambda card: card.name)


def pci_name(system, vendor, device):
    """A card's name in the system's list of PCI devices: the part in brackets of "Navi 32 [Radeon RX 7800 XT]"."""
    maker = {"10de": "NVIDIA", "1002": "AMD", "8086": "Intel"}.get(vendor, "Graphics card")
    for path in ("usr/share/hwdata/pci.ids", "usr/share/misc/pci.ids"):
        try:
            lines = (system/path).read_text(encoding="utf-8", errors="replace").splitlines()
        except OSError:
            continue
        own = False
        for line in lines:
            if line[:1] not in ("", "#", "\t"):
                own = line.startswith(vendor + "  ")
            elif own and line.startswith(f"\t{device}  "):
                name = line[7:]
                return f"{maker} {name[name.find('[') + 1:].rstrip(']')}"
    return f"{maker} ({vendor}:{device})"


def linux_cards(system=Path("/")):
    """The cards that can draw. launcher/linux.go names the chosen one to its driver."""
    cards = {}
    for node in sorted(system.glob("sys/class/drm/renderD*/device")):
        try:
            vendor, device = ((node/name).read_text().strip().removeprefix("0x") for name in ("vendor", "device"))
        except OSError:
            continue  # not a PCI device
        driver, name = (node/"driver").resolve().name, ""
        if driver == "nvidia":
            try:
                about = (system/"proc/driver/nvidia/gpus"/node.resolve().name/"information").read_text()
                name = next((line.split(":", 1)[1].strip() for line in about.splitlines() if line.startswith("Model:")), "")
            except OSError:
                pass
        card = f"{vendor}:{device}"
        cards.setdefault(card, Card(card, name or pci_name(system, vendor, device), driver == "nvidia"))
    return sorted(cards.values(), key=lambda card: card.name)


def graphics_cards():
    """This computer's cards, or [] when they cannot be listed."""
    try:
        return linux_cards() if sys.platform == "linux" else windows_cards()
    except (OSError, AttributeError):
        return []


def gpu_ids(registry=None):
    """Display adapter PCI IDs, or None if unreadable. Windows also remembers the removed ones here."""
    if registry is None and sys.platform == "linux":
        try:
            return ["VEN_" + path.read_text().strip().removeprefix("0x")
                    for path in Path("/sys/class/drm").glob("card[0-9]*/device/vendor")]
        except OSError:
            return None
    if registry is None:
        try:
            import winreg as registry
        except ImportError:
            return None
    ids = []
    try:
        with registry.OpenKey(registry.HKEY_LOCAL_MACHINE, DISPLAY_CLASS) as root:
            index = 0
            while True:
                try:
                    name = registry.EnumKey(root, index)
                except OSError:
                    break
                index += 1
                try:
                    with registry.OpenKey(root, name) as adapter:
                        ids.append(str(registry.QueryValueEx(adapter, "MatchingDeviceId")[0]))
                except OSError:
                    pass
    except OSError:
        return None
    return ids


def game_gpu(log):
    """The vendor and name of the GPU of the game's latest start, from Unity's log. None before the first start
    and after one with software rendering."""
    try:
        with open(log, encoding="utf-8", errors="replace") as lines:
            found = dict(line.split(":", 1) for line in islice(lines, 200) if line.startswith(("Vendor:", "Renderer:")))
    except OSError:
        return None
    vendor, name = found.get("Vendor", "").strip(), " ".join(found.get("Renderer", "").split(" (")[0].split("/PCI")[0].split())
    return (vendor, name) if vendor and not name.startswith("llvmpipe") else None


def offer_dlss(ids):
    """DLSS is offered where an NVIDIA GPU is installed. When the GPUs cannot be read it stays offered: the
    game itself turns DLSS off on another vendor's GPU."""
    return not ids or any("VEN_10DE" in i.upper() for i in ids)


def offer_software(folder, linux):
    """Linux has Mesa's llvmpipe in the system's OpenGL; Windows needs the copy in game/software."""
    return linux or all((folder/"software"/name).is_file() for name in SOFTWARE_DLLS)


def install(control, token):
    # desktop_runtime configures the Pod data directory before importing page modules.
    import android_display as display
    import bunker_text

    display.DEFAULTS.update(fps="144", resolution="1080", idle="off", heat="off")
    if (os.getenv("REINCOMP_DECK") or os.getenv("SteamDeck")) == "1":
        display.DEFAULTS.update(fps="max", resolution="720")
    # The most the players take (they stop at 1000). Bunker 2.10.2 has no word for it.
    unlimited = "pods.display.option.fps_unlimited"
    display.FPS = [(str(rate), f"{rate} FPS") for rate in (30, 60, 90, 120, 144, 165)] + [
        ("max", "pods.display.option.fps_max"),
        ("1000", unlimited if bunker_text.t(unlimited) != unlimited else "Unlimited")]
    display.RESOLUTIONS = [
        *[(str(edge), f"{edge}p") for edge in (540, 640, 720, 900, 1080, 1440, 2160)],
        ("native", "pods.display.option.res_native")]
    def present(*names):
        return all(Path(__file__).with_name(name).is_file() for name in names)
    linux = sys.platform == "linux"
    display.UPSCALE = [("off", "pods.display.option.upscale_off")]
    if linux:
        fsr = present("Fsr31.so", "libffx_backend_vk_x64.so")
        dlss = any(path.is_file() for path in Path(__file__).parent.glob("libnvidia-ngx-dlss.so.*"))
    else:
        fsr = present("Fsr31.dll", "amd_fidelityfx_loader_vk.dll", "amd_fidelityfx_upscaler_vk.dll")
        dlss = present("DlssBridge.dll", "nvngx_dlss.dll")
    if fsr:
        display.UPSCALE.append(("fsr31", "AMD FSR 3.1"))
        if not linux:
            display.UPSCALE.append(("fsr4", "AMD FSR 4"))
    cards = graphics_cards()
    dlss = fsr and dlss and (any(card.dlss for card in cards) if cards else offer_dlss(gpu_ids()))
    if dlss:
        display.UPSCALE.append(("dlss", "NVIDIA DLSS"))
    game_log = display.conf_path().parent.parent/"player.log"
    crash_file = game_log.with_name("start-crashes")

    def runs_dlss(gpu):
        """Whether DLSS works with this choice of card. For "auto" the game's latest start shows which one
        it draws on; before that the game itself turns DLSS off on another vendor's GPU."""
        for card in cards:
            if card.id == gpu or len(cards) == 1:
                return card.dlss
        ran = game_gpu(game_log)
        return not ran or "NVIDIA" in ran[0]
    # On Windows the plugin sets the render scale; the Linux player does it itself (linux_player/supersample.cpp).
    supersampling = linux or present("Fsr31.dll")
    renderers = RENDERERS if offer_software(Path(__file__).parent, linux) else {"gpu": RENDERERS["gpu"]}
    # The launcher builds the game's shaders before it starts (launcher/shaders.go).
    prepares_shaders = present("shader_library.py", "shader-bundles.txt")
    # The frame rate overlay came with Bunker 2.9; an older one has no choices to offer.
    corners = getattr(display, "FRAME_STATS", [])
    router = APIRouter()

    def start_crashes():
        """How often in a row the game crashed while it was starting on the GPU (launcher/renderer.go)."""
        try:
            return int(crash_file.read_text().split()[0])
        except (OSError, ValueError, IndexError):
            return 0

    def settings():
        try:
            lines = display.conf_path().read_text().splitlines()
        except OSError:
            lines = []
        result = display.parse_settings(lines)
        stored = {}
        for line in lines:
            key, separator, value = line.partition("=")
            if separator:
                stored[key.strip()] = value.strip()
        gpu = stored.get("gpu")
        result["gpu"] = gpu if len(cards) > 1 and gpu in [card.id for card in cards] else "auto"
        # The launcher went back to Automatic after a crash; the page's next save drops the reason.
        result["gpu_reason"] = stored.get("gpu_reason", "")
        if result["upscale"] == "dlss" and not runs_dlss(result["gpu"]):
            result["upscale"] = "off"
        mode = stored.get("window_mode")
        result["window_mode"] = mode if mode in WINDOW_MODES else "windowed"
        renderer = stored.get("renderer")
        # A reason means that reincomp 1.9.1 or older chose Software after a crash. The next start undoes that.
        result["renderer"] = renderer if renderer in renderers and not stored.get("renderer_reason") else "gpu"
        result["start_crashes"] = start_crashes()
        if result["renderer"] == "gpu" and "software" in renderers and result["start_crashes"] >= 2:
            result["renderer"] = FOR_NOW
        supersample = stored.get("supersample")
        result["supersample"] = supersample if supersample in SUPERSAMPLE else "off"
        result["frame_stats"] = stored["frame_stats"] if stored.get("frame_stats") in dict(corners) else "off"
        result["shaders"] = "off" if stored.get("shaders") == "off" else "on"
        result["vsync"] = "on" if stored.get("vsync") == "on" else "off"
        result["texture_compression"] = "off" if stored.get("texture_compression") == "off" else "on"
        # A file from before 1.11 may hold "default", the 1600 × 900 window that is no longer offered.
        if result.get("resolution") not in dict(display.RESOLUTIONS):
            result["resolution"] = display.DEFAULTS["resolution"]
        result["hdr"] = "on" if stored.get("hdr") == "on" else "off"
        size = stored.get("shadow_map")
        result["shadow_map"] = size if size in SHADOW_MAPS else "0"
        for key, _, default, minimum, maximum in (("fsr_quality", "", 1, 0, 4), ("fsr_sharpness", "", 20, 0, 100),
                                                  *HDR_LEVELS, *HDR_COLORS, *SHADOW_LEVELS):
            try:
                value = int(stored.get(key, default))
            except ValueError:
                value = default
            result[key] = value if minimum <= value <= maximum else default
        return result

    @router.get("/display")
    def view(request: Request, message: str = "", error: str = ""):
        choices = [("auto", "Automatic"), *((card.id, card.name) for card in cards)] if len(cards) > 1 else []
        ran, now = game_gpu(game_log), settings()
        offered = [*renderers.items()]
        if now["renderer"] == FOR_NOW:
            offered.insert(1, (FOR_NOW, "Software (temporary)"))
        return display.templates.TemplateResponse(request, "desktop-display.html", {
            "active": "display", "settings": now, "fps": display.FPS, "upscalers": display.UPSCALE,
            "cards": [(value, name, runs_dlss(value)) for value, name in choices], "ran_on": ran[1] if ran else "",
            "runs_dlss": runs_dlss,
            "window_modes": WINDOW_MODES.items(), "vsyncs": VSYNC.items(), "texture_compressions": TEXTURE_COMPRESSION.items(), "resolutions": display.RESOLUTIONS, "textures": display.TEXTURES, "idle": display.IDLE,
            "effects": display.EFFECT, "message": message, "error": error, "restart_waiting": restart["waiting"], "linux": linux, "renderers": offered,
            "supersampling": SUPERSAMPLE.items() if supersampling else (), "corners": corners, "shaders": prepares_shaders,
            "hdr_levels": HDR_LEVELS, "hdr_colors": HDR_COLORS,
            "shadow_maps": SHADOW_MAPS.items(), "shadow_levels": SHADOW_LEVELS})

    # A saved renderer or graphics card that the running game cannot take: the page offers to restart it.
    restart = {"waiting": ""}

    @router.post("/display/restart")
    def restart_game():
        restart["waiting"] = ""
        if not control:
            return display.redirect(error="The game is not running.")
        request = ControlRequest(f"{control}/restart", data=b"", headers={"X-Bunker-Token": token})
        try:
            with urlopen(request, timeout=10):
                pass
        except HTTPError as exc:
            return display.redirect(error=exc.read(512).decode(errors="replace").strip())
        except OSError:
            return display.redirect(error="The launcher did not respond. Close the game and start it again.")
        return display.redirect(message="The game is restarting.")

    @router.post("/display")
    def save(fps: str = Form(...), resolution: str = Form(...), textures: str = Form("full"),
             idle: str = Form("off"), shadows: str = Form("on"), reflections: str = Form("on"), bloom: str = Form("on"),
             upscale: str = Form("off"), fsr_quality: int | None = Form(None, ge=0, le=4),
             fsr_sharpness: int | None = Form(None, ge=0, le=100),
             shadow_map: str | None = Form(None), shadow_strength: int | None = Form(None, ge=0, le=150),
             shadow_detail: int | None = Form(None, ge=0, le=100),
             hdr: str | None = Form(None), hdr_peak: int | None = Form(None, ge=400, le=4000),
             hdr_paper: int | None = Form(None, ge=80, le=400), hdr_ui: int | None = Form(None, ge=80, le=400),
             hdr_color: int | None = Form(None, ge=0, le=200), hdr_hue: int | None = Form(None, ge=-180, le=180),
             hdr_warmth: int | None = Form(None, ge=-100, le=100),
             hdr_contrast: int | None = Form(None, ge=50, le=150),
             hdr_midtones: int | None = Form(None, ge=50, le=150),
             window_mode: str = Form(None), renderer: str = Form(None), supersample: str = Form(None),
             frame_stats: str = Form(None), gpu: str = Form(None), shaders: str = Form(None),
             vsync: str = Form(None), texture_compression: str = Form(None)):
        previous = settings()
        if gpu is None:
            gpu = previous["gpu"]
        if gpu != "auto" and (len(cards) < 2 or gpu not in [card.id for card in cards]):
            return display.redirect(error="Choose a valid graphics card.")
        if upscale == "dlss" and not runs_dlss(gpu):
            return display.redirect(error="DLSS needs an NVIDIA card.")
        if shadow_map is None:
            shadow_map = previous["shadow_map"]
        if shadow_map not in SHADOW_MAPS:
            return display.redirect(error="Choose a valid shadow resolution.")
        if hdr is None:
            hdr = previous["hdr"]
        if hdr not in ("on", "off"):
            return display.redirect(error="Choose a valid HDR mode.")
        if shaders is None:
            shaders = previous["shaders"]
        if shaders not in ("on", "off"):
            return display.redirect(error="Choose when to prepare shaders.")
        if vsync is None:
            vsync = previous["vsync"]
        if vsync not in VSYNC:
            return display.redirect(error="Choose a valid V-Sync setting.")
        if texture_compression is None:
            texture_compression = previous["texture_compression"]
        if texture_compression not in TEXTURE_COMPRESSION:
            return display.redirect(error="Choose a valid texture compression.")
        if fsr_quality is None:
            fsr_quality = previous["fsr_quality"]
        if fsr_sharpness is None:
            fsr_sharpness = previous["fsr_sharpness"]
        if window_mode is None:
            window_mode = previous["window_mode"]
        if renderer in (None, FOR_NOW):  # for now: whatever holds by the time the form is sent
            renderer = previous["renderer"]
        if supersample is None:
            supersample = previous["supersample"]
        if frame_stats is None:
            frame_stats = previous["frame_stats"]
        if frame_stats != "off" and frame_stats not in dict(corners):
            return display.redirect(error="Choose a valid corner for the frame rate overlay.")
        if supersample not in SUPERSAMPLE:
            return display.redirect(error="Choose a valid supersampling.")
        if window_mode not in WINDOW_MODES:
            return display.redirect(error="Choose a valid window mode.")
        if renderer not in (*renderers, previous["renderer"]):
            return display.redirect(error="Choose a valid renderer.")
        path = display.conf_path()
        stage = None
        try:
            with NamedTemporaryFile(dir=path.parent, delete=False) as temp:
                stage = Path(temp.name)
            display.write_settings(fps, resolution, "full", path=stage, textures=textures, idle=idle, heat="off",
                                   shadows=shadows, reflections=reflections, bloom=bloom, upscale=upscale)
            with stage.open("a") as target:
                target.write(f"fsr_quality={fsr_quality}\nfsr_sharpness={fsr_sharpness}\n")
                target.write(f"window_mode={window_mode}\nrenderer={renderer if renderer in renderers else 'gpu'}\n")
                if gpu != "auto":
                    target.write(f"gpu={gpu}\n")
                if supersample != "off":
                    target.write(f"supersample={supersample}\n")
                if frame_stats != "off":
                    target.write(f"frame_stats={frame_stats}\n")
                if shaders == "off":
                    target.write("shaders=off\n")
                if vsync == "on":
                    target.write("vsync=on\n")
                if texture_compression == "off":
                    target.write("texture_compression=off\n")
                target.write(f"shadow_map={shadow_map}\n")
                for key, level in (("shadow_strength", shadow_strength), ("shadow_detail", shadow_detail)):
                    target.write(f"{key}={level if level is not None else previous[key]}\n")
                target.write(f"hdr={hdr}\n")
                for key, level in (("hdr_peak", hdr_peak), ("hdr_paper", hdr_paper), ("hdr_ui", hdr_ui),
                                   ("hdr_color", hdr_color), ("hdr_hue", hdr_hue), ("hdr_warmth", hdr_warmth),
                                   ("hdr_contrast", hdr_contrast), ("hdr_midtones", hdr_midtones)):
                    target.write(f"{key}={level if level is not None else previous[key]}\n")
            if renderer != FOR_NOW:
                crash_file.unlink(missing_ok=True)  # the choice made here counts from now on
            os.replace(stage, path)
        except (ValueError, OSError) as exc:
            return display.redirect(error=str(exc))
        finally:
            if stage is not None:
                stage.unlink(missing_ok=True)
                stage.with_name(stage.name+".tmp").unlink(missing_ok=True)
        note = ""
        if control:
            resize = int(previous["resolution"] != resolution)
            request = ControlRequest(f"{control}/display?resize={resize}", data=b"", headers={"X-Bunker-Token": token})
            try:
                # The running game takes the save at once. The launcher answers with what waits for the next start.
                with urlopen(request, timeout=10) as answer:
                    note = answer.read(512).decode(errors="replace").strip()
                    restart["waiting"] = note if answer.headers.get("X-Bunker-Restart") else ""
            except HTTPError as exc:
                return display.redirect(error=exc.read(512).decode(errors="replace").strip())
            except OSError:
                return display.redirect(error="Display settings saved for the next launch. The player did not respond.")
        if restart["waiting"]:
            return display.redirect(message="Saved. " + note)
        if renderer != previous["renderer"]:
            # The renderer is chosen as the player starts; a running game keeps its own.
            return display.redirect(message="Saved. The renderer changes the next time the game starts.")
        if gpu != previous["gpu"]:
            return display.redirect(message="Saved. The graphics card changes the next time the game starts.")
        if texture_compression != previous["texture_compression"]:
            return display.redirect(message="Saved. Texture compression changes the next time the game starts.")
        if note:
            return display.redirect(message="Saved. " + note)
        return display.redirect(message=bunker_text.t("pods.runtime.saved", next="").strip())

    display.router = router
