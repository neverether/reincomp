"""Pod Programs' Display page for this computer: Bunker's settings for this player (SETTINGS in its android_display.py),
less what this computer cannot use, plus its graphics cards and preparing shaders."""
from itertools import islice
import os
from pathlib import Path
import sys
from typing import NamedTuple
from urllib.error import HTTPError
from urllib.request import Request as ControlRequest, urlopen

from fastapi import APIRouter, Form, Request

# Shown instead of GPU while the launcher draws with Software after crashes. It keeps count in data/start-crashes.
FOR_NOW = "for_now"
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

    linux = sys.platform == "linux"
    platform = "linux" if linux else "windows"
    offered, defaults = display.options(platform), display.defaults(platform)
    if (os.getenv("REINCOMP_DECK") or os.getenv("SteamDeck")) == "1":
        defaults.update(fps="max", resolution="720")
    def present(*names):
        return all(Path(__file__).with_name(name).is_file() for name in names)
    if linux:
        fsr = present("Fsr31.so", "libffx_backend_vk_x64.so")
        dlss = any(path.is_file() for path in Path(__file__).parent.glob("libnvidia-ngx-dlss.so.*"))
    else:
        fsr = present("Fsr31.dll", "amd_fidelityfx_loader_vk.dll", "amd_fidelityfx_upscaler_vk.dll")
        dlss = present("DlssBridge.dll", "nvngx_dlss.dll")
    cards = graphics_cards()
    dlss = fsr and dlss and (any(card.dlss for card in cards) if cards else offer_dlss(gpu_ids()))
    works = {"off"}
    if fsr:
        works |= {"fsr31", "fsr4"}
    if dlss:
        works.add("dlss")
    offered["upscale"] = [choice for choice in offered["upscale"] if choice[0] in works]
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
    if not linux and not present("Fsr31.dll"):
        del offered["supersample"]
    if not offer_software(Path(__file__).parent, linux):
        offered["renderer"] = [choice for choice in offered["renderer"] if choice[0] == "gpu"]
    # What the page also shows, from outside Bunker's SETTINGS.
    more = {"hdr": [(value, f"pods.display.option.hdr_{value}") for value in display.SCENE_CHOICES["hdr"]],
            "shadow_map": [(value, f"pods.display.option.shadow_{value}") for value in display.SCENE_CHOICES["shadow_map"]]}
    # The launcher builds the game's shaders before it starts (launcher/shaders.go).
    if present("shader_library.py", "shader-bundles.txt"):
        more["shaders"] = [("on", "Before the game starts"), ("off", "Off")]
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
        result = {**display.parse(lines, offered, defaults), **display.scene_options(display.conf_path())["scene"]}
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
        # A reason means that reincomp 1.9.1 or older chose Software after a crash. The next start undoes that.
        if stored.get("renderer_reason"):
            result["renderer"] = "gpu"
        result["start_crashes"] = start_crashes()
        if result["renderer"] == "gpu" and len(offered["renderer"]) > 1 and result["start_crashes"] >= 2:
            result["renderer"] = FOR_NOW
        result["shaders"] = "off" if stored.get("shaders") == "off" else "on"
        return result

    @router.get("/display")
    def view(request: Request, message: str = "", error: str = ""):
        choices = [("auto", "Automatic"), *((card.id, card.name) for card in cards)] if len(cards) > 1 else []
        ran, now = game_gpu(game_log), settings()
        renderers = [*offered["renderer"]]
        if now["renderer"] == FOR_NOW:
            renderers.insert(1, (FOR_NOW, "Software (temporary)"))
        return display.templates.TemplateResponse(request, "desktop-display.html", {
            "active": "display", "settings": now, "offered": {**offered, **more, "renderer": renderers},
            "cards": [(value, name, runs_dlss(value)) for value, name in choices], "ran_on": ran[1] if ran else "",
            "runs_dlss": runs_dlss, "message": message, "error": error, "restart_waiting": restart["waiting"],
            "linux": linux, "fsr_modes": [bunker_text.t(words) for _, words in offered["fsr_quality"]],
            "scene_levels": display.SCENE_LEVELS})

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
    def save(choices: display.DisplayForm, scene: display.SceneForm, gpu: str = Form(None), shaders: str = Form(None)):
        previous = settings()
        chosen = {**previous, **choices}
        if gpu is None:
            gpu = previous["gpu"]
        if gpu != "auto" and (len(cards) < 2 or gpu not in [card.id for card in cards]):
            return display.redirect(error="Choose a valid graphics card.")
        if chosen["upscale"] == "dlss" and not runs_dlss(gpu):
            return display.redirect(error="DLSS needs an NVIDIA card.")
        if shaders is None:
            shaders = previous["shaders"]
        if shaders not in ("on", "off"):
            return display.redirect(error="Choose when to prepare shaders.")
        renderer = choices.pop("renderer", FOR_NOW)
        if renderer == FOR_NOW:  # for now: whatever holds by the time the form is sent
            renderer = previous["renderer"]
        path = display.conf_path()
        pending = path.with_name(path.name + ".tmp")
        try:
            lines = display.conf_lines(previous, offered, {**choices, "renderer": "gpu" if renderer == FOR_NOW else renderer})
            if gpu != "auto":
                lines += f"gpu={gpu}\n"
            if shaders == "off":
                lines += "shaders=off\n"
            pending.write_text(lines + display.scene_lines(path, scene))
            if renderer != FOR_NOW:
                crash_file.unlink(missing_ok=True)  # the choice made here counts from now on
            os.replace(pending, path)
        except (ValueError, OSError) as exc:
            return display.redirect(error=str(exc))
        note = ""
        if control:
            resize = int(previous["resolution"] != chosen["resolution"])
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
        if chosen["texture_compression"] != previous["texture_compression"]:
            return display.redirect(message="Saved. Texture compression changes the next time the game starts.")
        if note:
            return display.redirect(message="Saved. " + note)
        return display.redirect(message=bunker_text.t("pods.runtime.saved", next="").strip())

    display.router = router
