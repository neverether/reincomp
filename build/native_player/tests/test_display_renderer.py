"""Pod Programs > Display's Renderer: GPU or Software (Mesa's llvmpipe), read by launcher/renderer.go."""
from pathlib import Path
import re
import sys
from urllib.parse import unquote
import tempfile
import types
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import desktop_display  # noqa: E402

try:
    from fastapi import FastAPI
    from fastapi.responses import RedirectResponse
    from fastapi.templating import Jinja2Templates
    from fastapi.testclient import TestClient
except ImportError:  # the page test needs Pod Programs' packages
    FastAPI = None

PAGE = Path(__file__).resolve().parents[1]/"desktop-display.html"
NVIDIA = desktop_display.Card("10de:2684", "NVIDIA GeForce RTX 4090", True)
RADEON = desktop_display.Card("1002:164e", "AMD Radeon(TM) Graphics", False)
RAN_ON_RADEON = "Renderer: AMD  Radeon(TM) Graphics\nVendor:   ATI Technologies Inc.\n"


class OfferSoftware(unittest.TestCase):
    def test_windows_needs_both_dlls(self):
        with tempfile.TemporaryDirectory() as tmp:
            game = Path(tmp)
            self.assertFalse(desktop_display.offer_software(game, linux=False))
            (game/"software").mkdir()
            (game/"software/opengl32.dll").write_bytes(b"mesa")
            self.assertFalse(desktop_display.offer_software(game, linux=False))
            (game/"software/libgallium_wgl.dll").write_bytes(b"mesa")
            self.assertTrue(desktop_display.offer_software(game, linux=False))

    def test_linux_uses_the_system_mesa(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertTrue(desktop_display.offer_software(Path(tmp), linux=True))


def stand_in_display(folder):
    """The parts of Bunker's android_display and bunker_text that the desktop page uses."""
    display = types.ModuleType("android_display")
    display.DEFAULTS = {"fps": "30", "resolution": "default", "textures": "full", "idle": "on", "shadows": "on",
                        "reflections": "on", "bloom": "on", "upscale": "off"}
    display.TEXTURES = [("full", "Full")]
    display.IDLE = [("on", "On"), ("off", "Off")]
    display.EFFECT = [("on", "On"), ("off", "Off")]
    display.conf_path = lambda: folder/"pods/display.conf"

    def parse_settings(lines):
        settings = dict(display.DEFAULTS)
        for line in lines:
            key, _, value = line.partition("=")
            if key.strip() in settings and (key.strip() != "upscale" or value.strip() in dict(display.UPSCALE)):
                settings[key.strip()] = value.strip()
        return settings

    def write_settings(fps, resolution, screen, path, textures, idle, heat, shadows, reflections, bloom, upscale):
        if upscale not in dict(display.UPSCALE):
            raise ValueError("unknown setting")
        path.write_text(f"fps={fps}\nresolution={resolution}\nscreen={screen}\ntextures={textures}\nidle={idle}\nheat={heat}\n"
                        f"shadows={shadows}\nreflections={reflections}\nbloom={bloom}\nupscale={upscale}\n")

    display.parse_settings, display.write_settings = parse_settings, write_settings
    display.redirect = lambda **query: RedirectResponse("/display?" + "&".join(f"{k}={v}" for k, v in query.items()), 303)
    templates = folder/"templates"
    templates.mkdir()
    (templates/"base.html").write_text("{% block content %}{% endblock %}")
    (templates/"desktop-display.html").write_text(PAGE.read_text())
    display.templates = Jinja2Templates(directory=str(templates))
    display.templates.env.globals["t"] = lambda key, default=None, **_: default or key
    text = types.ModuleType("bunker_text")
    text.t = lambda key, **values: " ".join([key, *filter(None, values.values())])
    return display, text


@unittest.skipIf(FastAPI is None, "needs fastapi, jinja2 and python-multipart")
class RendererPage(unittest.TestCase):
    def page(self, conf=None, software=True, upscalers=True, nvidia=True, dlss=True, corners=None, cards=None, crashes=None, shaders=True,
             control=None):
        """CARDS are this computer's, by default one; [] when they cannot be listed and NVIDIA is all there is.
        CRASHES is the launcher's count of crashes while starting."""
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        folder = Path(tmp.name)
        (folder/"pods").mkdir()
        if conf is not None:
            (folder/"pods/display.conf").write_text(conf)
        if crashes is not None:
            (folder/"start-crashes").write_text(crashes)
        display, text = stand_in_display(folder)
        if corners:
            display.FRAME_STATS = corners
        if shaders:
            for name in ("shader_library.py", "shader-bundles.txt"):
                (folder/name).touch()
        if upscalers:
            for name in ("Fsr31.dll", "amd_fidelityfx_loader_vk.dll", "amd_fidelityfx_upscaler_vk.dll",
                         "Fsr31.so", "libffx_backend_vk_x64.so"):
                (folder/name).touch()
            if dlss:
                for name in ("DlssBridge.dll", "nvngx_dlss.dll", "libnvidia-ngx-dlss.so.310.9.16"):
                    (folder/name).touch()
        with mock.patch.dict(sys.modules, {"android_display": display, "bunker_text": text}), \
                mock.patch.object(desktop_display, "__file__", str(folder/"desktop_display.py")), \
                mock.patch.object(desktop_display, "offer_software", lambda *_: software), \
                mock.patch.object(desktop_display, "graphics_cards", lambda: [NVIDIA if nvidia else RADEON] if cards is None else cards), \
                mock.patch.object(desktop_display, "gpu_ids", lambda: ["VEN_10DE" if nvidia else "VEN_1002"]):
            desktop_display.install(control, "")
        app = FastAPI()
        app.include_router(display.router)
        self.conf, self.log, self.crashes = folder/"pods/display.conf", folder/"player.log", folder/"start-crashes"
        return TestClient(app)

    def form(self, **changes):
        return {"fps": "144", "resolution": "default", "textures": "full", "upscale": "dlss", "window_mode": "windowed", **changes}

    def test_keeps_frame_rate_by_default_and_saves_explicit_idle_choice(self):
        client = self.page()
        client.post("/display", data=self.form())
        self.assertIn("idle=off\nheat=off\n", self.conf.read_text())
        client.post("/display", data=self.form(idle="on"))
        self.assertIn("idle=on\nheat=off\n", self.conf.read_text())

    @mock.patch.dict("os.environ", {"SteamDeck": "1", "REINCOMP_DECK": ""})
    def test_deck_defaults_respect_saved_choices(self):
        html = self.page().get("/display").text
        self.assertIn('<option value="max" selected>', html)
        self.assertIn('<option value="720" selected>', html)
        html = self.page("fps=120\nresolution=640\n").get("/display").text
        self.assertIn('<option value="120" selected>', html)
        self.assertIn('<option value="640" selected>', html)

    def test_preparing_shaders_can_be_switched_off(self):
        client = self.page()
        html = client.get("/display").text
        self.assertIn('<option value="on" selected>Before the game starts</option>', html)
        self.assertIn('<span class="note" id="shaders-note" hidden>', html)
        client.post("/display", data=self.form(shaders="off"))
        self.assertIn("shaders=off\n", self.conf.read_text())
        client.post("/display", data=self.form())  # an older page, without the choice
        self.assertIn("shaders=off\n", self.conf.read_text())
        self.assertIn('<span class="note" id="shaders-note">', client.get("/display").text)
        client.post("/display", data=self.form(shaders="on"))
        self.assertNotIn("shaders=", self.conf.read_text())
        self.assertIn("error=", client.post("/display", data=self.form(shaders="later"), follow_redirects=False).headers["location"])
        # Software draws without the graphics card, and older packages have no list of the shaders.
        self.assertIn('<div id="shader-choice" hidden>', self.page("renderer=software\n").get("/display").text)
        html = self.page(shaders=False, software=False, cards=[]).get("/display").text
        self.assertNotIn('id="shaders"', html)
        self.assertNotIn('pods.visual.display.power', html)

    def test_texture_compression_can_be_switched_off(self):
        client = self.page()
        html = client.get("/display").text
        self.assertIn('<option value="on" selected>On</option>', html)
        self.assertIn('<option value="off">Off (more graphics memory)</option>', html)
        answer = client.post("/display", data=self.form(texture_compression="off"), follow_redirects=False)
        self.assertIn("Texture compression changes the next time the game starts.", unquote(answer.headers["location"]))
        self.assertIn("texture_compression=off\n", self.conf.read_text())
        self.assertIn('<option value="off" selected>Off (more graphics memory)</option>', client.get("/display").text)
        client.post("/display", data=self.form())  # an older page, without the choice
        self.assertIn("texture_compression=off\n", self.conf.read_text())
        self.assertIn("error=", client.post("/display", data=self.form(texture_compression="bc7"),
                                            follow_redirects=False).headers["location"])
        client.post("/display", data=self.form(texture_compression="on"))
        self.assertNotIn("texture_compression", self.conf.read_text())

    def test_unlimited_frame_rate(self):
        html = self.page("fps=144\n").get("/display").text
        self.assertIn('<option value="1000">Unlimited</option>', html)
        self.assertIn('<span class="note" id="unlimited-note" hidden>', html)
        client = self.page()
        client.post("/display", data=self.form(fps="1000"))
        self.assertIn("fps=1000\n", self.conf.read_text())
        html = client.get("/display").text
        self.assertIn('<option value="1000" selected>Unlimited</option>', html)
        self.assertIn('<span class="note" id="unlimited-note">', html)

    def test_frame_rate_overlay(self):
        self.assertNotIn('name="frame_stats"', self.page().get("/display").text)  # an older Bunker has none
        corners = [("off", "Off"), ("top_left", "Top left"), ("bottom_right", "Bottom right")]
        client = self.page(corners=corners)
        self.assertIn('<option value="off" selected>Off</option>\n    <option value="top_left">'.replace("\n    ", ""),
                      client.get("/display").text.replace("\n", ""))
        page = client.post("/display", data=self.form(frame_stats="bottom_right")).text
        self.assertIn('<option value="bottom_right" selected>', page)
        self.assertIn("frame_stats=bottom_right\n", self.conf.read_text())
        client.post("/display", data=self.form())  # a form without it keeps the choice
        self.assertIn("frame_stats=bottom_right\n", self.conf.read_text())
        client.post("/display", data=self.form(frame_stats="middle"))
        self.assertIn("frame_stats=bottom_right\n", self.conf.read_text())
        client.post("/display", data=self.form(frame_stats="off"))
        self.assertNotIn("frame_stats", self.conf.read_text())

    def test_settings_are_grouped_under_their_own_headings(self):
        html = self.page().get("/display").text
        self.assertEqual(re.findall(r'<h2 class="bracket-header" data-toc[^>]*>([^<]+)</h2>', html),
                         ["Screen", "pods.display.frame_rate", "Rendering", "pods.display.upscaling", "pods.display.effects",
                          "Scene color", "3D shadows"])

    def test_gpu_is_the_default(self):
        html = self.page().get("/display").text
        self.assertIn('<option value="gpu" selected>GPU</option>', html)
        self.assertIn('<option value="software">Software (slow)</option>', html)
        self.assertIn('<div id="software-note" hidden>', html)
        self.assertIn('id="upscaler-title">', html)
        self.assertIn('<div class="panel" id="upscaler">', html)

    def test_linux_upscalers(self):
        with mock.patch.object(sys, "platform", "linux"):
            client = self.page()
            for choice in ("fsr31", "dlss"):
                response = client.post("/display", data=self.form(upscale=choice, fsr_quality=0, fsr_sharpness=37))
                self.assertIn(f'<option value="{choice}" selected>', response.text)
                self.assertIn("fsr_quality=0\nfsr_sharpness=37\n", self.conf.read_text())
                self.assertNotIn('value="fsr4"', response.text)
                self.assertNotIn("Restart the game to apply", response.text)  # the running game takes it
            for options in ({"nvidia": False}, {"dlss": False}):
                html = self.page(**options).get("/display").text
                self.assertIn('value="fsr31"', html)
                self.assertNotIn('value="dlss"', html)
            self.assertNotIn('id="upscaler"', self.page(upscalers=False).get("/display").text)
        with mock.patch.object(sys, "platform", "win32"):
            self.assertIn('value="fsr4"', self.page().get("/display").text)

    def test_choose_a_graphics_card(self):
        client = self.page("fps=60\n", cards=[RADEON, NVIDIA])
        html = client.get("/display").text
        self.assertIn('<option value="auto" data-dlss selected>Automatic</option>', html)
        self.assertIn('<option value="1002:164e">AMD Radeon(TM) Graphics</option>', html)
        self.assertIn('<option value="10de:2684" data-dlss>NVIDIA GeForce RTX 4090</option>', html)
        self.assertNotIn("last ran on", html)
        self.assertIn("The renderer and the graphics card need the game restarted, which this page then offers to do.", html)
        response = client.post("/display", data=self.form(upscale="fsr31", gpu="1002:164e"), follow_redirects=False)
        self.assertIn("graphics card changes the next time the game starts", unquote(response.headers["location"]))
        self.assertIn("gpu=1002:164e\n", self.conf.read_text())
        client.post("/display", data=self.form(upscale="fsr31"))  # a form without the card keeps it
        self.assertIn("gpu=1002:164e\n", self.conf.read_text())
        self.log.write_text(RAN_ON_RADEON)
        html = client.get("/display").text
        self.assertIn('<option value="1002:164e" selected>', html)
        self.assertIn("Last ran on AMD Radeon(TM) Graphics.", html)
        saved = self.conf.read_text()
        response = client.post("/display", data=self.form(upscale="off", gpu="1002:ffff"), follow_redirects=False)
        self.assertIn("error=Choose a valid graphics card.", unquote(response.headers["location"]))
        self.assertEqual(self.conf.read_text(), saved)
        client.post("/display", data=self.form(upscale="off", gpu="auto"))
        self.assertNotIn("gpu=", self.conf.read_text())

    def test_one_card_leaves_nothing_to_choose(self):
        client = self.page("gpu=1002:164e\n")
        html = client.get("/display").text
        self.assertNotIn('id="gpu"', html)
        self.assertIn("The renderer needs the game restarted, which this page then offers to do.", html)
        client.post("/display", data=self.form())
        self.assertNotIn("gpu=", self.conf.read_text())

    def test_after_a_start_crash_on_the_chosen_card(self):
        client = self.page("gpu_reason=start-crash\n", cards=[RADEON, NVIDIA])
        self.assertIn('id="gpu-reason"', client.get("/display").text)
        client.post("/display", data=self.form(gpu="10de:2684"))
        self.assertNotIn("gpu_reason", self.conf.read_text())
        self.assertNotIn('id="gpu-reason"', client.get("/display").text)

    def test_dlss_needs_an_nvidia_card(self):
        off, note = '<option value="dlss" hidden disabled>', '<span class="note" id="dlss-note">DLSS needs an NVIDIA card.'
        client = self.page("upscale=dlss\n", cards=[RADEON, NVIDIA])
        self.assertIn('<option value="dlss" selected>', client.get("/display").text)
        # Automatic goes by the card of the game's latest start.
        self.log.write_text(RAN_ON_RADEON)
        html = client.get("/display").text
        self.assertIn(off, html)
        self.assertIn(note, html)
        self.assertIn('<option value="off" selected>', html)
        self.assertIn('<option value="auto" selected>Automatic</option>', html)
        for gpu in ("auto", "1002:164e"):
            response = client.post("/display", data=self.form(gpu=gpu), follow_redirects=False)
            self.assertIn("error=DLSS needs an NVIDIA card.", unquote(response.headers["location"]))
            self.assertEqual(self.conf.read_text(), "upscale=dlss\n")
        client.post("/display", data=self.form(gpu="10de:2684"))
        self.assertIn("upscale=dlss\n", self.conf.read_text())
        self.assertIn('<option value="dlss" selected>', client.get("/display").text)
        # With one card there is nothing to find out, and AMD's or Intel's alone never shows it.
        html = self.page("upscale=dlss\n", nvidia=False).get("/display").text
        self.assertNotIn('value="dlss"', html)
        self.assertNotIn('id="dlss-note"', html)

    def test_dlss_when_the_cards_cannot_be_listed(self):
        client = self.page("upscale=dlss\n", cards=[])
        self.assertIn('<option value="dlss" selected>', client.get("/display").text)
        self.assertNotIn('value="dlss"', self.page(cards=[], nvidia=False).get("/display").text)
        client = self.page("upscale=dlss\n", cards=[])
        self.log.write_text(RAN_ON_RADEON)
        html = client.get("/display").text
        self.assertIn('<option value="dlss" hidden disabled>', html)
        self.assertIn("DLSS needs an NVIDIA card. The game last ran on AMD Radeon(TM) Graphics.", html)
        self.log.write_text("Renderer: llvmpipe (LLVM 20.1.2, 256 bits)\nVendor:   Mesa\n")
        self.assertIn('<option value="dlss" selected>', client.get("/display").text)

    def test_hdr(self):
        client = self.page(upscalers=False)
        html = client.get("/display").text
        self.assertIn('id="hdr-controls" hidden', html)
        self.assertIn('Scene HDR', html)
        self.assertIn('F9', html)
        self.assertIn('value="160"', html)
        self.assertIn('for="hdr_color">100%</output>', html)
        self.assertIn('for="hdr_hue">0°</output>', html)
        self.assertIn('for="hdr_warmth">0</output>', html)
        self.assertIn('id="hdr-reset"', html)
        form = self.form(upscale="off", hdr="on", hdr_peak=1450, hdr_paper=220, hdr_ui=170, hdr_color=125,
                         hdr_hue=-37, hdr_warmth=12, hdr_contrast=124, hdr_midtones=86)
        self.assertEqual(client.post("/display", data=form, follow_redirects=False).status_code, 303)
        html = client.get("/display").text
        self.assertIn('<div id="hdr-controls">', html)
        self.assertIn('1450 nits', html)
        self.assertIn('for="hdr_color">125%</output>', html)
        self.assertIn('for="hdr_hue">-37°</output>', html)
        self.assertIn('for="hdr_warmth">12</output>', html)
        self.assertIn('for="hdr_contrast">124%</output>', html)
        self.assertIn('for="hdr_midtones">86%</output>', html)
        client.post("/display", data=self.form(upscale="off", renderer="software"))
        self.assertIn('id="hdr-settings" hidden', client.get("/display").text)
        for line in ("hdr=on", "hdr_peak=1450", "hdr_paper=220", "hdr_ui=170", "hdr_color=125",
                     "hdr_hue=-37", "hdr_warmth=12", "hdr_contrast=124", "hdr_midtones=86"):
            self.assertIn(line, self.conf.read_text().splitlines())

    def test_hdr_color_limits_and_older_settings(self):
        client = self.page("hdr=on\nhdr_color=125\nhdr_paper=260\n")
        html = client.get("/display").text
        self.assertIn('for="hdr_color">125%</output>', html)
        self.assertIn('for="hdr_midtones">100%</output>', html)
        for endpoint in (3, 4):
            values = {item[0]: item[endpoint] for item in desktop_display.HDR_COLORS}
            response = client.post("/display", data=self.form(**values), follow_redirects=False)
            self.assertEqual(response.status_code, 303)
            lines = self.conf.read_text().splitlines()
            self.assertIn("hdr_paper=260", lines)
            for key, value in values.items():
                self.assertIn(f"{key}={value}", lines)

    def test_invalid_hdr(self):
        client = self.page("hdr=invalid\nhdr_paper=7\nhdr_peak=99999\nhdr_ui=no\n")
        html = client.get("/display").text
        for level in (400, 160, 140):
            self.assertIn(f"{level} nits", html)
        before = self.conf.read_bytes()
        for bad in ({"hdr": "unknown"}, {"hdr_peak": 0}, {"hdr_paper": 401}, {"hdr_ui": -1},
                    {"hdr_color": -1}, {"hdr_color": 201}, {"hdr_hue": -181}, {"hdr_hue": 181},
                    {"hdr_contrast": 49}, {"hdr_midtones": 151}, {"hdr_warmth": -101}, {"hdr_warmth": 101}):
            client.post("/display", data=self.form(**bad))
            self.assertEqual(self.conf.read_bytes(), before)

    def test_hdr_and_sdr_color_on_both_players(self):
        for platform in ("linux", "win32"):
            with self.subTest(platform=platform), mock.patch.object(desktop_display.sys, "platform", platform):
                client = self.page("hdr=off\n")
                html = client.get("/display").text
                self.assertIn('id="hdr-controls" hidden', html)
                self.assertIn('id="hdr-colors" role="group"', html)
                self.assertIn('for="hdr_color">100%</output>', html)
                for mode in ("on", "off"):
                    form = self.form(hdr=mode, hdr_peak=900, hdr_ui=210, hdr_paper=260, hdr_color=100,
                                     hdr_hue=-17, hdr_warmth=31, hdr_contrast=89, hdr_midtones=105)
                    response = client.post("/display", data=form, follow_redirects=False)
                    self.assertEqual(response.status_code, 303)
                    fields = dict(line.split("=", 1) for line in self.conf.read_text().splitlines())
                    for name, value in form.items():
                        if name.startswith("hdr"):
                            self.assertEqual(fields[name], str(value))
                    self.assertIn('for="hdr_hue">-17°</output>', client.get("/display").text)

    def test_3d_shadows_on_both_players(self):
        for platform in ("linux", "win32"):
            with self.subTest(platform=platform), mock.patch.object(desktop_display.sys, "platform", platform):
                client = self.page("hdr_color=100\n")
                html = client.get("/display").text
                self.assertIn('id="shadow-controls"', html)
                self.assertIn('value="0" selected>Game default</option>', html)
                self.assertIn('for="shadow_strength">100%</output>', html)
                self.assertIn('for="shadow_detail">0%</output>', html)
                response = client.post("/display", data=self.form(
                    upscale="off", renderer="software", shadow_map="2048", shadow_strength=115, shadow_detail=30))
                self.assertIn('value="2048" selected>High (2048)</option>', response.text)
                self.assertIn('for="shadow_strength">115%</output>', response.text)
                self.assertIn('for="shadow_detail">30%</output>', response.text)
                # A save from an older form must preserve the new keys.
                client.post("/display", data=self.form(upscale="off", shadows="off"))
                lines = self.conf.read_text().splitlines()
                self.assertIn("shadows=off", lines)
                for setting in ("shadow_map=2048", "shadow_strength=115", "shadow_detail=30"):
                    self.assertEqual(lines.count(setting), 1)
                self.assertIn("hdr_color=100", lines)
                self.assertIn('id="shadow-cast" hidden', client.get("/display").text)
                client.post("/display", data=self.form(
                    upscale="off", shadow_map="4096", shadow_strength=0, shadow_detail=100))
                self.assertIn("shadow_strength=0", self.conf.read_text().splitlines())

    def test_invalid_shadow_options_do_not_replace_settings(self):
        client = self.page("shadow_map=1025\nshadow_strength=bad\nshadow_detail=-3\n")
        html = client.get("/display").text
        self.assertIn('value="0" selected>Game default</option>', html)
        self.assertIn('for="shadow_strength">100%</output>', html)
        self.assertIn('for="shadow_detail">0%</output>', html)
        before = self.conf.read_bytes()
        for change in ({"shadow_map": "3000"}, {"shadow_strength": -1}, {"shadow_strength": 151},
                       {"shadow_detail": -1}, {"shadow_detail": 101}):
            client.post("/display", data=self.form(**change))
            self.assertEqual(self.conf.read_bytes(), before)

    def test_software_hides_the_upscalers_and_says_why(self):
        html = self.page("upscale=dlss\nrenderer=software\n").get("/display").text
        self.assertIn('<option value="software" selected>', html)
        self.assertIn('<div id="software-note">', html)
        self.assertIn('id="upscaler-title" hidden>', html)
        self.assertIn('<div class="panel" id="upscaler" hidden>', html)
        self.assertIn("which is slow: about 10–25 FPS at 540p", html)
        self.assertIn("FSR and DLSS are not available.", html)
        self.assertNotIn('id="software-reason"', html)

    def test_software_after_start_crashes(self):
        """launcher/renderer.go counts the crashes in data/start-crashes. display.conf keeps the player's choice."""
        for crashes, says in (("2 1.9.1", "so it will use Software for one start."), ("2", "After that, it will try your graphics card again."),
                              ("3 1.9.1", "so it will use Software until the next update.")):
            with self.subTest(crashes=crashes):
                client = self.page("renderer=gpu\nupscale=dlss\n", crashes=crashes)
                html = client.get("/display").text
                self.assertIn('<option value="gpu">GPU</option><option value="for_now" selected>Software (temporary)</option>'
                              '<option value="software">', html)
                self.assertIn('<div id="software-note">', html)
                self.assertIn('<div class="panel" id="upscaler" hidden>', html)
                self.assertIn(says, html.split('id="software-reason"', 1)[1].split("</p>", 1)[0])
                # Saving something else changes neither the player's choice nor the launcher's.
                client.post("/display", data=self.form(renderer="for_now", bloom="off"), follow_redirects=False)
                self.assertIn("renderer=gpu\n", self.conf.read_text())
                self.assertIn("bloom=off\n", self.conf.read_text())
                self.assertEqual(self.crashes.read_text(), crashes)

    def test_a_choice_ends_software_for_now(self):
        for choice, now in (("gpu", '<option value="gpu" selected>'), ("software", '<option value="software" selected>')):
            with self.subTest(choice=choice):
                client = self.page("renderer=gpu\n", crashes="3 1.9.1")
                response = client.post("/display", data=self.form(renderer=choice), follow_redirects=False)
                self.assertIn("renderer changes the next time the game starts", unquote(response.headers["location"]))
                self.assertIn(f"renderer={choice}\n", self.conf.read_text())
                self.assertFalse(self.crashes.exists())
                html = client.get("/display").text
                self.assertIn(now, html)
                self.assertNotIn("Software (temporary)", html)

    def test_one_start_crash_changes_nothing_here(self):
        for crashes in ("1 1.9.1", "", "x y"):
            html = self.page("renderer=gpu\n", crashes=crashes).get("/display").text
            self.assertIn('<option value="gpu" selected>', html)
            self.assertNotIn("Software (temporary)", html)

    def test_a_form_from_before_the_gpu_worked_again(self):
        """The game started on the GPU, which took the count away, while the page was still open."""
        client = self.page("renderer=gpu\n")
        response = client.post("/display", data=self.form(renderer="for_now", bloom="off"), follow_redirects=False)
        self.assertNotIn("error", response.headers["location"])
        self.assertIn("renderer=gpu\n", self.conf.read_text())
        self.assertIn("bloom=off\n", self.conf.read_text())

    def test_chosen_software_is_not_for_now(self):
        html = self.page("renderer=software\n", crashes="2 1.9.1").get("/display").text
        self.assertIn('<option value="software" selected>', html)
        self.assertNotIn("Software (temporary)", html)

    def test_software_that_an_older_version_chose_after_a_crash(self):
        """The launcher goes back to the GPU at the next start (startRenderer)."""
        html = self.page("renderer=software\nrenderer_reason=start-crash\n").get("/display").text
        self.assertIn('<option value="gpu" selected>', html)
        self.assertNotIn('id="software-reason"', html)

    def test_not_offered_without_mesa(self):
        html = self.page("renderer=software\n", software=False, crashes="3 1.9.1").get("/display").text
        self.assertNotIn('id="renderer"', html)
        self.assertIn('id="upscaler-title">', html)
        self.assertIn('<div class="panel" id="upscaler">', html)

    def test_save(self):
        client = self.page("renderer=gpu\nupscale=dlss\n")
        response = client.post("/display", data=self.form(renderer="software"), follow_redirects=False)
        self.assertEqual(response.status_code, 303)
        self.assertIn("renderer changes the next time the game starts", unquote(response.headers["location"]))
        conf = self.conf.read_text()
        # The upscaler choice stays for a return to GPU; the launcher leaves it off while Software is chosen.
        self.assertIn("renderer=software\n", conf)
        self.assertIn("upscale=dlss\n", conf)

    def test_save_drops_the_crash_reason(self):
        client = self.page("renderer=software\nrenderer_reason=start-crash\n")
        client.post("/display", data=self.form(renderer="gpu"), follow_redirects=False)
        conf = self.conf.read_text()
        self.assertIn("renderer=gpu\n", conf)
        self.assertNotIn("renderer_reason", conf)

    def test_a_form_without_the_renderer_keeps_it(self):
        client = self.page("renderer=software\n")
        client.post("/display", data=self.form(), follow_redirects=False)
        self.assertIn("renderer=software\n", self.conf.read_text())

    def test_unknown_renderer(self):
        client = self.page("renderer=gpu\n")
        response = client.post("/display", data=self.form(renderer="vulkan"), follow_redirects=False)
        self.assertIn("error=Choose a valid renderer.", unquote(response.headers["location"]))
        self.assertEqual(self.conf.read_text(), "renderer=gpu\n")

    def test_software_without_mesa_is_refused(self):
        client = self.page("renderer=gpu\n", software=False)
        response = client.post("/display", data=self.form(renderer="software"), follow_redirects=False)
        self.assertIn("error=", unquote(response.headers["location"]))

    # Supersampling: the scene drawn larger than the window and shrunk, by the plugin with no upscaler.
    def test_supersampling_is_offered_with_the_plugin_and_off_by_default(self):
        html = self.page().get("/display").text
        self.assertIn('<select id="supersample" name="supersample">', html)
        self.assertLess(html.index('id="fsr-sharpness"'), html.index('id="supersample"'))
        self.assertLess(html.index('id="hdr-settings"'), html.index('id="supersample"'))
        row = html.split('for="supersample"', 1)[1].split('</label>', 1)[0]
        self.assertIn('<details class="info">', row)
        self.assertIn('Not recommended', row)
        self.assertIn('4×', row.split('</details>', 1)[0])
        self.assertIn('<option value="off" selected>Off</option>', html)
        self.assertIn('<option value="150">1.5× the window</option>', html)
        self.assertIn('<option value="200">2× the window</option>', html)

    def test_windows_supersampling_is_not_offered_without_the_plugin(self):
        with mock.patch.object(sys, "platform", "win32"):
            self.assertNotIn('name="supersample"', self.page(upscalers=False).get("/display").text)

    def test_supersampling_is_offered_on_linux_where_the_player_itself_does_it(self):
        with mock.patch.object(sys, "platform", "linux"):
            client = self.page("renderer=gpu\n", upscalers=False)
        self.assertIn('<select id="supersample" name="supersample">', client.get("/display").text)
        client.post("/display", data=self.form(upscale="off", supersample="150"), follow_redirects=False)
        self.assertIn("supersample=150\n", self.conf.read_text())

    def test_supersampling_is_saved_and_read_back(self):
        client = self.page("renderer=gpu\n")
        client.post("/display", data=self.form(upscale="off", supersample="200"), follow_redirects=False)
        self.assertIn("supersample=200\n", self.conf.read_text())
        self.assertIn('<option value="200" selected>2× the window</option>', client.get("/display").text)

    def test_a_form_without_supersampling_keeps_it(self):
        client = self.page("supersample=150\n")
        client.post("/display", data=self.form(), follow_redirects=False)
        self.assertIn("supersample=150\n", self.conf.read_text())

    def test_vsync_is_off_until_chosen_and_is_saved_and_read_back(self):
        client = self.page("renderer=gpu\n")
        html = client.get("/display").text
        self.assertIn('<select id="vsync" name="vsync">', html)
        self.assertIn('<option value="off" selected>Off</option>', html.split('id="vsync"', 1)[1].split("</select>", 1)[0])
        client.post("/display", data=self.form(vsync="on"), follow_redirects=False)
        self.assertIn("vsync=on\n", self.conf.read_text())
        self.assertIn('<option value="on" selected>On</option>', client.get("/display").text)
        client.post("/display", data=self.form(), follow_redirects=False)  # a form without it keeps it
        self.assertIn("vsync=on\n", self.conf.read_text())
        client.post("/display", data=self.form(vsync="off"), follow_redirects=False)
        self.assertNotIn("vsync", self.conf.read_text())
        response = client.post("/display", data=self.form(vsync="half"), follow_redirects=False)
        self.assertIn("error=Choose a valid V-Sync setting.", unquote(response.headers["location"]))

    def test_a_save_reaches_the_running_game_and_shows_what_waits_for_a_restart(self):
        client = self.page("renderer=gpu\n", control="http://launcher")
        for answer, shown in ((b"", None), (b"HDR changes the next time the game starts.\n",
                                            "Saved. HDR changes the next time the game starts.")):
            reply = mock.MagicMock()
            reply.__enter__.return_value.read.return_value = answer
            with mock.patch.object(desktop_display, "urlopen", return_value=reply) as sent:
                response = client.post("/display", data=self.form(vsync="on", resolution="1080"), follow_redirects=False)
            self.assertEqual(sent.call_args.args[0].full_url, "http://launcher/display?resize=0")
            location = unquote(response.headers["location"]).replace("+", " ")
            self.assertNotIn("error=", location)
            if shown:
                self.assertIn("message=" + shown, location)
            else:  # the game has already changed: nothing about a restart or Deploy
                self.assertEqual(location.rpartition("message=")[2], "pods.runtime.saved")

    def test_a_saved_renderer_offers_to_restart_the_running_game(self):
        client = self.page("renderer=gpu\n", control="http://launcher")
        self.assertNotIn('id="restart-game"', client.get("/display").text)
        reply = mock.MagicMock()
        answer = reply.__enter__.return_value
        answer.read.return_value = b"The renderer changes when the game restarts."
        answer.headers.get.side_effect = lambda name: "1" if name == "X-Bunker-Restart" else None
        with mock.patch.object(desktop_display, "urlopen", return_value=reply):
            response = client.post("/display", data=self.form(renderer="software", resolution="1080"), follow_redirects=False)
        self.assertIn("message=Saved. The renderer changes when the game restarts.",
                      unquote(response.headers["location"]).replace("+", " "))
        html = client.get("/display").text
        self.assertIn('<form action="/display/restart" method="post" class="panel" id="restart-game">', html)
        self.assertIn("The renderer changes when the game restarts. The game closes and opens again", html)
        with mock.patch.object(desktop_display, "urlopen", return_value=mock.MagicMock()) as sent:
            response = client.post("/display/restart", follow_redirects=False)
        self.assertEqual(sent.call_args.args[0].full_url, "http://launcher/restart")
        self.assertIn("message=The game is restarting.", unquote(response.headers["location"]).replace("+", " "))
        self.assertNotIn('id="restart-game"', client.get("/display").text)

    def test_no_restart_is_offered_without_a_running_game(self):
        client = self.page("renderer=gpu\n")
        response = client.post("/display", data=self.form(renderer="software", resolution="1080"), follow_redirects=False)
        self.assertIn("The renderer changes the next time the game starts.", unquote(response.headers["location"]).replace("+", " "))
        self.assertNotIn('id="restart-game"', client.get("/display").text)
        self.assertIn("error=The game is not running.",
                      unquote(client.post("/display/restart", follow_redirects=False).headers["location"]).replace("+", " "))

    def test_1080p_is_the_default_and_the_1600_by_900_window_is_gone(self):
        for conf in ("renderer=gpu\n", "resolution=default\nrenderer=gpu\n"):
            choices = self.page(conf).get("/display").text.split('id="resolution"', 1)[1].split("</select>", 1)[0]
            self.assertNotIn("1600", choices)
            self.assertNotIn('value="default"', choices)
            self.assertIn('<option value="1080" selected>1080p</option>', choices)
            self.assertIn('<option value="900">900p</option>', choices)

    def test_unknown_supersampling_is_refused(self):
        client = self.page("renderer=gpu\n")
        response = client.post("/display", data=self.form(supersample="400"), follow_redirects=False)
        self.assertIn("error=Choose a valid supersampling.", unquote(response.headers["location"]))
        self.assertEqual(self.conf.read_text(), "renderer=gpu\n")


if __name__ == "__main__":
    unittest.main()
