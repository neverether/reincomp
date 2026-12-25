"""Exercise the pinned desktop build and the rendered launcher without a player save."""
from datetime import datetime, timedelta, timezone
import json
import os
from pathlib import Path
import re
import shutil
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from urllib.parse import urlsplit

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import native_release  # noqa: E402

CHECKOUT = os.environ.get("BUNKER_CHECKOUT")


@unittest.skipUnless(CHECKOUT, "set BUNKER_CHECKOUT to a prepared checkout")
class DesktopAssets(unittest.TestCase):
    def test_game_patches_load_with_their_neighbours(self):
        self.assertTrue(callable(native_release.game_patch(Path(CHECKOUT)).patch_library))

    def test_mobile_movement_stages_twice(self):
        from prepare_mobile_mods import stage_mobile_movement

        with TemporaryDirectory() as temp:
            root = Path(temp)
            main = Path("android/app/src/main")
            files = (main / "cpp/desktop-move.h", main / "cpp/pad-native-game.h",
                     main / "python/android_controller.py", main / "python/android_platforms.py",
                     Path("translations/bunker/en.json"))
            for path in files:
                (root / path).parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(Path(CHECKOUT) / path, root / path)
            for _ in range(2):
                stage_mobile_movement(root)
            cpp = root / main / "cpp"
            self.assertEqual((cpp / "desktop-move.h").read_bytes(),
                             (native_release.NATIVE / "desktop-move.h").read_bytes())
            self.assertIn("using desktop_move::configure;", (cpp / "pad-native-game.h").read_text())
            controller = (root / main / "python/android_controller.py").read_text(encoding="utf-8")
            self.assertIn('DEFAULTS["native_movement"] = "on"', controller)
            labels = json.loads((root / "translations/bunker/en.json").read_bytes())
            self.assertIn("Enabled by default", labels["pods.controller.setting.native_movement_info"])

    def test_launcher_pages_have_their_texts(self):
        # A text Bunker no longer has would show as its name, as the save import question once did.
        labels = json.loads((Path(CHECKOUT) / "translations/bunker/en.json").read_bytes())
        missing = []
        for page in sorted(native_release.NATIVE.glob("*.html")):
            for name in sorted(set(re.findall(r"""\bt\(\s*['"]([a-z0-9_.]+)['"]""", page.read_text(encoding="utf-8")))):
                # A name a page completes itself, as 'launcher.about.' + part, is the start of some text's.
                if name not in labels and not any(label.startswith(name) for label in labels):
                    missing.append(f"{page.name}: {name}")
        self.assertEqual(missing, [])

    def test_windows_server_keeps_regional_details_and_consumable_names(self):
        server = Path(CHECKOUT) / "server"
        details = (server / "internal/service/bunker_gacha_details.go").resolve()
        with TemporaryDirectory() as temp:
            overlay = native_release.windows_server_overlay(server, Path(temp))
            files = json.loads(overlay.read_bytes())["Replace"]
            source = Path(files.get(str(details), details)).read_text(encoding="utf-8")
            regional = (server / "internal/translation/translator.go").resolve()
            self.assertIn("UseJapaneseText(", Path(files.get(str(regional), regional)).read_text(encoding="utf-8"))
            self.assertIn("desktopConsumableName(key)", source)
            self.assertIn("masterdata.JapaneseTerms(*entry)", source)

    def test_shared_ui_is_staged_once(self):
        with TemporaryDirectory() as temp:
            work = Path(temp)
            app = work / "app"
            shutil.copytree(Path(CHECKOUT) / "android/app/src/main/python", app)
            for _ in range(2):
                native_release.prepare_desktop_app(app)
            self.assertTrue((app / "input_bindings.py").is_file())
            self.assertTrue((app / "desktop_cursor.py").is_file())
            controller = (app / "lunar_base/web/templates/controller.html").read_text(encoding="utf-8")
            self.assertEqual(controller.count('include "desktop-cursor.html"'), 1)
            self.assertEqual(controller.count('name="background_gamepad"'), 1)
            for ext in ("js", "css"):
                self.assertTrue((app / "lunar_base/web/static" / ext / f"desktop-cursor.{ext}").is_file())
            self.assertIn("binding-picker", (app / "lunar_base/web/static/js/controls.js").read_text(encoding="utf-8"))
            for _ in range(2):
                native_release.add_mod_pages(app)
            self.assertTrue((app / "bunker_http/static.py").is_file())
            shared = Path(CHECKOUT) / "android/app/src/main/python"
            for name in ("external_mods/game.py", "external_mods/bundles.py", "archive/draws.json",
                         "patcher/patch_masterdata.py", "patcher/master_digest.py", "japanese_campaigns.json"):
                self.assertEqual((app / name).read_bytes(), (shared / name).read_bytes(), name)
            self.assertIn("static_prefix", (app / "lunar_base/web/templates/base.html").read_text(encoding="utf-8"))
            home = (app / "lunar_base/web/templates/index.html").read_text(encoding="utf-8")
            self.assertEqual(home.count('program("/mods"'), 1)
            self.assertNotIn('program("/external-mods"', home)
            self.assertIn("pods.home.mods_packs_about", home)
            base = (app / "lunar_base/web/templates/base.html").read_text(encoding="utf-8")
            self.assertIn("BunkerAppearance.liveStatus", base)
            self.assertIn("beforeShow", (app / "lunar_base/web/static/js/appearance.js").read_text(encoding="utf-8"))
            for template in (base, (app / "archive/templates/base.html").read_text(encoding="utf-8")):
                self.assertLess(template.index("background:#22231f"), template.index("js/appearance.js"))
                self.assertIn('rel="preload" as="font"', template)
            self.assertEqual(base.count('class="mod-sources"'), 1)
            self.assertIn("def game_texts(", (app / "bunker_text.py").read_text(encoding="utf-8"))
            self.assertIn("pendingList", (app / "android_language.py").read_text(encoding="utf-8"))
            self.assertIn("CREATE TEMP VIEW line", (app / "archive/content.py").read_text(encoding="utf-8"))
            self.assertEqual(base.count('/static/external-mods.css'), 1)
            self.assertIn('/static/external-mods.css', base.partition('</head>')[0])
            self.assertNotIn('<a href="/external-mods"', base)
            self.assertIn('data-weapon-type', (app / "lunar_base/web/templates/user_weapons.html").read_text(encoding="utf-8"))
            self.assertNotIn("filter:brightness(1.5)", (app / "lunar_base/web/static/css/content.css").read_text(encoding="utf-8"))
            display = (app / "lunar_base/web/static/js/display.js").read_text(encoding="utf-8")
            self.assertIn('("fps")', display)
            self.assertNotIn("dp-timing", display)
            self.assertNotIn("dp-pulse", display)
            server = Path(CHECKOUT) / "server"
            sources = native_release.overview_overlay(server, work)
            for name, marker in (("home.js", "restTimer"), ("home.js", "state?.covered"),
                                 ("home.html", 'class="ambient-dial"'), ("home.css", "animation-play-state:paused")):
                original = (server / "mobile/overview" / name).resolve()
                self.assertIn(marker, sources.get(original, original).read_text(encoding="utf-8"))

    def test_background_gamepad_settings(self):
        from fastapi import FastAPI
        from fastapi.testclient import TestClient

        def movement(html):
            return html.partition('name="native_movement"')[2].partition("</select>")[0]

        with TemporaryDirectory() as temp, patch.dict(sys.modules), patch.object(sys, "path", sys.path.copy()):
            app = Path(temp) / "app"
            shutil.copytree(Path(CHECKOUT) / "android/app/src/main/python", app)
            native_release.prepare_desktop_app(app)
            sys.path.insert(0, str(app))
            import android_controller
            import android_platforms
            from lunar_base.web import config

            config.GAME_DB_PATH = Path(temp) / "game.db"
            pointer = "custom,48,0,95," + "fffaf0ff" * (96 * 96)
            for profiles in (False, True):
                api = FastAPI()
                api.include_router(android_platforms.router if profiles else android_controller.router)
                client = TestClient(api, follow_redirects=False)
                for device in ("windows", "linux", "android", "ios"):
                    desktop = device in android_platforms.DESKTOP
                    api.state.desktop_pods = desktop
                    api.state.desktop_controller = device
                    config.DATA_DIR = Path(temp) / device
                    config.DATA_DIR.mkdir(exist_ok=True)
                    path = (android_platforms.folder(device) if profiles else config.DATA_DIR) / "controller.conf"
                    url = "/controller?platform=" + device
                    page = client.get(url)
                    self.assertEqual(page.status_code, 200)
                    self.assertIn("Gamepad input", page.text)
                    self.assertIn('name="gamepad"', page.text)
                    self.assertIn('value="on" selected', movement(page.text))
                    self.assertNotIn('Starts off.', page.text)
                    client.post(url, data={"platform": device})
                    self.assertIn("native_movement=on\n", path.read_text())
                    client.post(url, data={"platform": device, "native_movement": "off"})
                    self.assertIn('value="off" selected', movement(client.get(url).text))
                    client.post(url, data={"platform": device, "cursor_speed": "fast"})
                    self.assertEqual(android_controller.read_settings(path)["native_movement"], "off")
                    select = page.text.partition('name="background_gamepad"')
                    self.assertEqual(bool(select[1]), desktop)
                    if not desktop:
                        client.post(url, data={"platform": device, "background_gamepad": "on"})
                        self.assertNotIn("background_gamepad", path.read_text())
                        continue
                    self.assertIn('value="off" selected', select[2].partition("</select>")[0])
                    fields = {"platform": device, "ring_fade": "hidden", "gamepad": "off"}
                    client.post(url, data={**fields, "background_gamepad": "on", "pointer": pointer})
                    self.assertIn("background_gamepad=on\n", path.read_text()[:4096])
                    select = client.get(url).text.partition('name="background_gamepad"')[2]
                    self.assertIn('value="on" selected', select.partition("</select>")[0])
                    client.post(url, data={"platform": device, "ring_fade": "hidden"})  # older forms
                    self.assertEqual(android_controller.read_settings(path)["gamepad"], "off")
                    self.assertEqual(android_controller.read_settings(path)["background_gamepad"], "on")
                    before = path.read_bytes()
                    client.post(url, data={**fields, "background_gamepad": "invalid"})
                    self.assertEqual(path.read_bytes(), before)
                    client.post(url, data={**fields, "background_gamepad": "off"})
                    self.assertEqual(android_controller.read_settings(path)["background_gamepad"], "off")
                    self.assertEqual(android_controller.read_settings(path)["ring_fade"], "hidden")
                    self.assertEqual(android_controller.desktop_cursor.read(path), pointer)


@unittest.skipUnless(CHECKOUT, "set BUNKER_CHECKOUT to a prepared checkout")
class BrowserChecks(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from playwright.sync_api import Error, sync_playwright
            import jinja2
        except ImportError:
            raise unittest.SkipTest("requires Playwright and Jinja2")
        driver = sync_playwright().start()
        cls.addClassCleanup(driver.stop)
        for options in ({}, {"channel": "chrome"}):
            try:
                cls.browser = driver.chromium.launch(headless=True, **options)
                break
            except Error:
                continue
        else:
            raise unittest.SkipTest("requires Chromium or Chrome")
        cls.addClassCleanup(cls.browser.close)
        cls.app = Path(CHECKOUT) / "android/app/src/main/python"
        cls.labels = json.loads((cls.app / "bunker_en.json").read_bytes())


class ArchiveControls(BrowserChecks):
    def test_close_up_label_with_focus_and_hover(self):
        from jinja2 import Template
        viewer = self.app / "archive"
        controls = Template((viewer / "templates/_expressions.html").read_text("utf-8")).render(
            expressions=[], t=self.labels.get)
        page = self.browser.new_page(viewport={"width": 393, "height": 852})
        self.addCleanup(page.close)
        page.set_content(f"""<html data-design="visual" data-service="archive" data-page="characters" data-view="viewer">
            <body><main><div class="af-studio af-open"><section class="af-controls"><div id="af-face">
            {controls}</div></section></div></main></body></html>""")
        web, archive = self.app / "lunar_base/web/static/css", self.app / "archive/static"
        for css in (web / "automata.css", archive / "archive.css", web / "visual.css",
                    archive / "exhibits.css", archive / "folio.css", archive / "reading.css",
                    archive / "catalogue.css", viewer / "static/viewer.css"):
            page.add_style_tag(path=css)
        button = page.locator("#face-focus")
        self.assertEqual(button.inner_text(), "Close-up")
        for theme in ("light", "dark"):
            with self.subTest(theme=theme):
                page.evaluate("value=>document.documentElement.dataset.theme=value", theme)
                button.focus()
                button.hover()
                for pressed in ("true", "false"):
                    # Check the first paint and the settled hover. A colour transition
                    # used to briefly paint the text and background the same colour.
                    button.evaluate("(b,v)=>b.setAttribute('aria-pressed',v)", pressed)
                    for _ in range(2):
                        self.assertTrue(button.evaluate("""b=>{
                            const s=getComputedStyle(b);
                            return s.color!==s.backgroundColor && b.scrollWidth<=b.clientWidth+1;
                        }"""))
                        page.evaluate("() => Promise.all(document.getAnimations().filter(a => "
                                      "a instanceof CSSTransition).map(a => a.finished))")


class ModSelection(BrowserChecks):
    def test_empty_library_copy_stays_centered_in_the_detail_pane(self):
        page = self.browser.new_page()
        self.addCleanup(page.close)
        css = (native_release.NATIVE / "external-mods.css").read_text(encoding="utf-8")
        page.set_content(f"""<style>:root {{ --sans: monospace; --fs-ui: 13px; }}
            {css}</style>
            <main class="em-manager"><div class="em-work"><aside></aside>
            <section id="detail"><div class="em-empty">
            <h2>Install your first mod</h2>
            <p>Import a ZIP or copy a mod into your mods folder and refresh the library.</p>
            <button class="p-main">Import ZIP</button>
            </div></section></div></main>""")
        for width, height in ((952, 478), (1280, 720), (1440, 950), (390, 844)):
            with self.subTest(width=width, height=height):
                page.set_viewport_size({"width": width, "height": height})
                self.assertTrue(page.locator(".em-empty").evaluate("""el => {
                    const mid = box => box.left + box.width / 2;
                    const center = mid(el.getBoundingClientRect());
                    const range = document.createRange();
                    range.selectNodeContents(el.querySelector("p"));
                    return [...range.getClientRects(), el.querySelector("button").getBoundingClientRect()]
                        .every(rect => Math.abs(mid(rect) - center) < 1);
                }"""))

    def test_source_link_keeps_its_label_and_only_the_current_page_is_underlined(self):
        from jinja2 import Template
        with TemporaryDirectory() as temp:
            app = Path(temp) / "app"
            shutil.copytree(Path(CHECKOUT) / "android/app/src/main/python", app)
            native_release.prepare_desktop_app(app)
            native_release.add_mod_pages(app)
            base = (app / "lunar_base/web/templates/base.html").read_text(encoding="utf-8")
            start = base.index('<nav class="mod-sources"')
            nav = Template(base[start:base.index('</nav>', start) + len('</nav>')])
            styles = '\n'.join((app / "lunar_base/web/static" / file).read_text(encoding="utf-8") for file in
                               ("css/automata.css", "css/visual.css", "css/programs.css",
                                "css/panels.css", "css/mods.css", "external-mods.css"))
        page = self.browser.new_page(viewport={"width": 854, "height": 480})
        self.addCleanup(page.close)
        for theme in ("light", "dark"):
            for active in ("mods", "external-mods"):
                with self.subTest(theme=theme, active=active):
                    page.mouse.move(0, 0)
                    page.set_content(f'<html data-design="visual" data-theme="{theme}" class="v-ready">'
                                     f'<style>{styles}</style><body><main>{nav.render(active=active, t=self.labels.get)}</main></body></html>')
                    link = page.locator(".mod-sources a")
                    current = page.locator('.mod-sources [aria-current="page"]')
                    self.assertEqual(current.inner_text(), "Built-in mods" if active == "mods" else "External mods")
                    bounds = link.bounding_box()
                    page.keyboard.press("Tab")
                    self.assertTrue(link.evaluate("e => e.matches(':focus-visible')"))
                    for state in ("focus", "hover", "press"):
                        if state == "hover":
                            link.hover()
                        elif state == "press":
                            page.mouse.down()
                        page.evaluate("() => Promise.all(document.getAnimations().filter(a => "
                                      "a instanceof CSSTransition).map(a => a.finished))")
                        self.assertEqual(link.bounding_box(), bounds, state)
                        self.assertTrue(link.evaluate("""e => {
                            const s = getComputedStyle(e);
                            return s.backgroundColor === 'rgba(0, 0, 0, 0)' && s.color !== s.backgroundColor &&
                                   s.borderBottomColor === s.backgroundColor;
                        }"""), state)
                        self.assertTrue(current.evaluate("""e => {
                            const s = getComputedStyle(e);
                            return parseFloat(s.borderBottomWidth) > 0 && s.borderBottomColor === s.color;
                        }"""), state)
                    page.mouse.move(0, 0)
                    page.mouse.up()


class LauncherPolling(BrowserChecks):
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        from native_player.resource_setup import render_page
        cls.html = render_page(Path(CHECKOUT) / "android/app/src/main/python", "test", "test")

    def setUp(self):
        page = self.page = self.browser.new_page()
        self.addCleanup(page.close)
        self.errors, self.actions = [], []
        page.on("pageerror", lambda error: self.errors.append(str(error)))
        page.set_default_timeout(4000)
        self.state = dict(theme="light", ready=True, message="", saveBytes=123, archiveBytes=0,
                          services=False, running=False, busy=False, deployed=False, updating=False,
                          autoDeploy=False, portableUpdate=True)
        self.reads = 0
        self.snapshot = ""

        def serve(route):
            endpoint = urlsplit(route.request.url).path
            if endpoint == "/":
                route.fulfill(body=self.html, content_type="text/html")
            elif endpoint == "/preferences":
                route.fulfill(json=dict(newDesign=False, updates=False, theme="light"))
            elif endpoint == "/overview":
                route.fulfill(body=self.snapshot, content_type="text/html")
            elif endpoint == "/state":
                self.reads += 1
                route.fulfill(json=self.state)
            elif endpoint == "/update":
                route.fulfill(json=dict(version="2.0", current="1.0", available=True, portable=True))
            elif route.request.method == "POST":
                self.actions.append(endpoint)
                route.fulfill(status=204)
            else:
                route.fulfill(status=404)

        page.route("http://launcher.test/**", serve)
        page.add_init_script("window.chrome ??= {}; window.chrome.webview = new EventTarget()")
        now = datetime(2026, 1, 1, tzinfo=timezone.utc)
        page.clock.install(time=now)
        page.clock.pause_at(now + timedelta(minutes=1))
        page.goto("http://launcher.test/")
        page.evaluate("async () => { await refreshing }")

    def advance(self, ms):
        self.page.clock.fast_forward(ms)
        self.page.evaluate("async () => { await refreshing }")

    def tearDown(self):
        self.assertEqual(self.errors, [])

    def test_return_keeps_an_unchanged_overview_and_covers_replacement_paint(self):
        page = self.page

        def refresh(revision, balance):
            self.state["overview"] = revision
            self.snapshot = (f"<p>{balance}</p>"
                             "<script>parent.postMessage({type:'bunker-home',action:'ready'},'*')</script>")
            page.evaluate("() => {settings.newDesign=true; refreshOnReturn=true; return update()}")
            page.wait_for_function("loaded && !pending")

        refresh("a", 100)
        page.evaluate("() => {window.initialFrame = overview}")
        refresh("b", 100)
        self.assertTrue(page.evaluate("overview === initialFrame"))
        refresh("c", 101)
        self.assertTrue(page.evaluate("overview !== initialFrame && !overview.hidden"))
        self.assertTrue(page.evaluate("initialFrame.isConnected && initialFrame.inert"))
        self.assertIn("101", page.locator("#overview").get_attribute("srcdoc"))
        page.clock.run_for(80)
        self.assertFalse(page.evaluate("initialFrame.isConnected"))

    def test_stop_keeps_overview_and_locks_actions_until_services_stop(self):
        page = self.page
        self.state.update(overview="same", services=True, running=True)
        self.snapshot = "<script>parent.postMessage({type:'bunker-home',action:'ready'},'*')</script>"
        page.evaluate("() => {settings.newDesign=true;return update()}")
        page.wait_for_function("loaded && !pending")
        page.evaluate("() => {window.initialFrame=overview}")
        self.state.update(overview="", busy=True, message="Stopping Lunar Tear…")
        page.evaluate("() => document.getElementById('stop').click()")
        self.assertTrue(page.evaluate("() => el('deploy').disabled && !JSON.parse(previousStatus).canEdit"))
        page.wait_for_function("!requestingStop && !refreshing")
        self.assertEqual(self.actions, ["/stop"])
        self.assertTrue(page.evaluate("overview===initialFrame && !overview.hidden && terminal.hidden"))
        self.assertTrue(page.evaluate("JSON.parse(previousStatus).busy && !JSON.parse(previousStatus).canPlay"))
        self.assertEqual(page.locator("#server").text_content(), "Stopping Lunar Tear…")
        self.state.update(overview="same", services=False, running=False, busy=False, message="Stopped")
        self.advance(650)
        self.assertTrue(page.evaluate("overview===initialFrame && !overview.hidden && terminal.hidden"))
        self.assertTrue(page.evaluate("!JSON.parse(previousStatus).busy && JSON.parse(previousStatus).canPlay"))

    def overview(self, revision, updates="true"):
        """Shows the new design, whose frame answers as Bunker's does, and returns the frame."""
        self.state.update(overview=revision)
        self.snapshot = f"<script>parent.postMessage({{type:'bunker-home',action:'ready',updates:{updates}}},'*')</script>"
        self.page.evaluate("() => {settings.newDesign=true;return update()}")
        self.page.wait_for_function("loaded && !pending")
        self.page.evaluate("() => {window.initialFrame=overview}")
        return self.page.frames[-1]

    def status(self):
        """What the new design was last told, after a check that it is the page on screen."""
        self.assertTrue(self.page.evaluate("loaded && !overview.hidden && terminal.hidden"))
        return json.loads(self.page.evaluate("previousStatus"))

    def test_new_design_stays_from_deploy_until_the_game_appears(self):
        page, frame = self.page, self.overview("same")
        self.assertEqual((self.status()["busy"], self.status()["play"]), (False, ""))
        self.state.update(deployed=True, services=True, running=True, message="Checking game files for cache sharing · 40%",
                          left="About 20 seconds left.")
        page.evaluate("() => act('deploy')")
        status = self.status()
        self.assertEqual((status["busy"], status["play"], status["canPlay"], status["canEdit"]), (True, "Starting", False, False))
        self.assertEqual(status["update"], dict(title="Checking game files for cache sharing", progress=40, working=True,
                                                detail="About 20 seconds left."))
        self.assertEqual(status["notice"], "")
        self.state.update(message="Preparing shaders for your graphics card (42%). About 40 seconds left.", left="",
                          shaders=dict(percent=42, left="About 40 seconds left."))
        self.advance(650)
        banner = self.status()["update"]
        self.assertEqual((banner["title"], banner["progress"], banner["actions"]), ("Preparing shaders", 42, dict(cancel="Skip")))
        self.assertEqual(banner["detail"], "About 40 seconds left. This keeps battles smooth.")
        self.assertFalse(page.locator("#shader-dialog").is_visible())
        frame.evaluate("() => parent.postMessage({type:'bunker-home',action:'update-cancel'},'*')")
        page.wait_for_function("skippingShaders && !refreshing")
        self.assertEqual(self.actions, ["/deploy", "/skip-shaders"])
        banner = self.status()["update"]
        self.assertEqual((banner["detail"], banner["actions"]), ("Finishing…", {}))
        self.state.update(message="Starting the game…", shaders=None)
        self.advance(650)
        self.assertEqual((self.status()["update"], self.status()["notice"]), (None, "Starting the game…"))
        self.state.update(deployed=False, services=False, running=False, message="Lunar Tear is stopped.")
        self.advance(650)
        self.assertEqual((self.status()["busy"], self.status()["play"], self.status()["canPlay"]), (False, "", True))
        self.assertTrue(page.evaluate("overview===initialFrame"))

    def test_new_design_shows_a_running_update_once(self):
        self.overview("same")
        self.state.update(updating=True, message="Downloading re[in]comp 2.0 · 42%", left="About 40 seconds left.")
        self.page.evaluate("() => act('install-update')")
        self.assertEqual(self.status()["update"], dict(title="Downloading re[in]comp 2.0", progress=42, working=True,
                                                       detail="About 40 seconds left."))
        self.assertEqual(self.status()["notice"], "")

    def test_import_keeps_the_new_design_and_then_shows_the_game_files(self):
        page = self.page
        self.state.update(ready=False)
        self.overview("setup.guest.1")
        self.state.update(overview="", busy=True, message="Importing NieR.7z · 42%")
        page.evaluate("() => act('choose')")
        status = self.status()
        self.assertEqual((status["busy"], status["update"]["title"], status["update"]["progress"]), (True, "Importing NieR.7z", 42))
        self.assertEqual((status["update"]["detail"], status["notice"]), (self.labels["launcher.main.keep_open"], ""))
        self.state.update(left="About 3 minutes left.")
        self.advance(650)
        self.assertEqual(self.status()["update"]["detail"], "About 3 minutes left.\n" + self.labels["launcher.main.keep_open"])
        self.assertTrue(page.evaluate("overview===initialFrame"))
        # Auto deploy starts the game at once.
        self.snapshot += "<p>The page with the game files</p>"
        self.state.update(overview="guest.2", ready=True, busy=False, deployed=True, services=True, message="Starting Lunar Tear…")
        self.advance(650)
        page.wait_for_function("overview!==initialFrame && !pending")
        self.assertEqual((self.status()["busy"], self.status()["update"]), (True, None))

    def test_new_design_loads_while_shaders_are_prepared(self):
        # As with Auto deploy: the start can be this far when the page has loaded.
        page = self.page
        page.evaluate("""() => {
            shellRoot.classList.add('starting');
            window.dialogs = 0;
            new MutationObserver(() => dialogs++).observe(document.querySelector('#shader-dialog'), {attributes:true});
        }""")
        self.state.update(deployed=True, message="Preparing shaders…", shaders=dict(percent=0, left=""))
        self.overview("same")
        self.advance(650)
        self.assertEqual((self.status()["update"]["title"], self.status()["update"]["detail"]),
                         ("Preparing shaders", "This keeps battles smooth."))
        self.assertEqual(page.evaluate("dialogs"), 0)

    def test_shaders_show_while_the_new_design_takes_long(self):
        page = self.page
        page.evaluate("() => {settings.newDesign=true;shellRoot.classList.add('starting')}")
        self.state.update(deployed=True, message="Preparing shaders…", shaders=dict(percent=0, left=""), overview="slow")
        self.snapshot = "<script>addEventListener('message',()=>parent.postMessage({type:'bunker-home',action:'ready',updates:true},'*'))</script>"
        page.evaluate("() => update()")
        page.wait_for_function("pending?.frame")
        dialog = page.locator("#shader-dialog")
        self.assertFalse(dialog.is_visible())
        page.evaluate("() => reveal()")  # the original page, after 3.5 seconds
        self.advance(650)
        self.assertTrue(dialog.is_visible())
        page.evaluate("() => pending.frame.contentWindow.postMessage('','*')")
        page.wait_for_function("loaded && !pending")
        self.assertFalse(dialog.is_visible())
        self.assertEqual(self.status()["update"]["title"], "Preparing shaders")

    def test_shader_dialog_serves_the_original_page_and_older_overviews(self):
        page = self.page
        shaders = dict(deployed=True, message="Preparing shaders…", shaders=dict(percent=42, left="About 40 seconds left."))
        for older in (False, True):
            with self.subTest(older=older):
                self.actions.clear()
                if older:
                    self.overview("same", updates="false")
                self.state.update(shaders)
                page.evaluate("() => update()")
                self.assertTrue(page.locator("#shader-dialog").is_visible())
                self.assertEqual(page.locator("#shader-meter").get_attribute("aria-valuenow"), "42")
                self.assertEqual(page.evaluate("overview.hidden"), not older)
                page.locator("#skip-shaders").click()
                page.wait_for_function("!refreshing")
                self.assertEqual(self.actions, ["/skip-shaders"])
                self.assertTrue(page.locator("#skip-shaders").is_disabled())
                self.assertEqual(page.locator("#shader-left").text_content(), "Finishing…")
                self.state.update(deployed=False, shaders=None, message="")
                self.advance(650)
                self.assertFalse(page.locator("#shader-dialog").is_visible())
                self.assertFalse(page.locator("#skip-shaders").is_disabled())

    def test_unchanged_state_quiets_down_and_hidden_pages_resume_immediately(self):
        page = self.page
        page.evaluate("""() => {
            window.changes = 0;
            new MutationObserver(list => changes += list.length).observe(document.body,
                {attributes:true, childList:true, characterData:true, subtree:true});
        }""")
        before = self.reads
        self.advance(4000)
        self.assertEqual(self.reads, before)
        self.advance(1000)
        self.assertEqual(self.reads, before + 1)
        self.assertEqual(page.evaluate("changes"), 0)
        page.evaluate("""() => {
            Object.defineProperty(document, 'hidden', {value:true, configurable:true});
            document.dispatchEvent(new Event('visibilitychange'));
        }""")
        self.advance(30000)
        self.assertEqual(self.reads, before + 1)
        self.state.update(message="Returned")
        page.evaluate("""async () => {
            delete document.hidden;
            document.dispatchEvent(new Event('visibilitychange'));
            await refreshing;
        }""")
        self.assertEqual(self.reads, before + 2)
        self.assertEqual(page.locator("#message").text_content(), "Returned")

    def test_covering_overview_pauses_it_and_resumes_on_return(self):
        page = self.page
        self.state.update(overview="first")
        self.snapshot = "<script>parent.postMessage({type:'bunker-home',action:'ready'},'*')</script>"
        page.evaluate("() => {settings.newDesign=true;return update()}")
        page.wait_for_function("loaded && !pending")
        page.evaluate("""() => {
            window.showWebView = visible => chrome.webview.dispatchEvent(new MessageEvent(
                'message', {data:{type:'bunker-visibility', visible}}));
            window.initialFrame = overview;
            showWebView(false);
        }""")
        self.assertTrue(page.evaluate("!document.hidden && JSON.parse(previousStatus).covered"))
        before = self.reads
        self.advance(30000)
        self.assertEqual(self.reads, before)
        page.evaluate("async () => {showWebView(true);await refreshing}")
        self.assertEqual(self.reads, before + 1)
        self.assertTrue(page.evaluate("overview===initialFrame && !JSON.parse(previousStatus).covered"))

    def test_refreshes_during_a_slow_read_share_one_follow_up(self):
        counts = self.page.evaluate("""async () => {
            const request = window.fetch;
            let calls = 0, active = 0, peak = 0, release;
            const gate = new Promise(resolve => release = resolve);
            window.fetch = async (...args) => {
                if (args[0] !== 'state') return request(...args);
                peak = Math.max(peak, ++active);
                if (++calls === 1) await gate;
                try { return await request(...args) } finally { active-- }
            };
            const reads = [update(), update(), update()];
            release();
            await Promise.all(reads);
            return {calls, peak};
        }""")
        self.assertEqual(counts, dict(calls=2, peak=1))

    def test_startup_offer_waits_for_choice_over_the_same_dashboard(self):
        page = self.page
        self.state.update(overview="dashboard")
        self.snapshot = "<script>parent.postMessage({type:'bunker-home',action:'ready'},'*')</script>"
        page.evaluate("() => {settings.newDesign=true;return update()}")
        page.wait_for_function("loaded && !pending")
        page.evaluate("""() => {
            window.originalHome=overview;
            settings.updates=true;
            settings.autoInstall=false;
            const request=window.fetch;
            const gate=new Promise(finish=>window.finishCheck=finish);
            window.fetch=async (...args)=>{
                if(args[0]==='update')await gate;
                return request(...args);
            };
            window.checking=checkUpdate(false,true);
        }""")
        self.assertTrue(page.locator("#deploy").is_disabled())
        page.evaluate("async () => {finishCheck(); await checking; await refreshing}")
        self.assertTrue(page.locator("#release").is_visible())
        self.assertIn("1.0", page.locator("#installed-version").inner_text())
        self.assertIn("2.0", page.locator("#release-message").inner_text())
        self.assertEqual(self.actions, [])
        self.assertTrue(page.evaluate("originalHome===overview && !overview.hidden && terminal.hidden"))
        page.evaluate("async () => {el('later').click();await refreshing}")
        self.assertTrue(page.locator("#release").is_hidden())
        self.assertFalse(page.locator("#deploy").is_disabled())
        self.assertEqual(self.actions, [])
        page.evaluate("async () => {await checkUpdate(false);await refreshing}")
        self.assertTrue(page.locator("#release").is_hidden())
        self.assertTrue(page.evaluate("originalHome===overview && !overview.hidden && terminal.hidden"))

    def test_failed_or_skipped_startup_check_releases_deploy(self):
        page = self.page
        page.evaluate("""async () => {
            settings.updates=settings.autoInstall=true;
            settings.skipped='2.0';
            await checkUpdate(false,true);await refreshing;
        }""")
        self.assertTrue(page.locator("#release").is_hidden())
        self.assertFalse(page.locator("#deploy").is_disabled())
        page.evaluate("""async () => {
            const request=window.fetch;
            settings.skipped='';
            window.fetch=(...args)=>args[0]==='update'?Promise.reject(Error("Offline")):request(...args);
            await checkUpdate(false,true);await refreshing;
        }""")
        self.assertTrue(page.locator("#release").is_hidden())
        self.assertFalse(page.locator("#deploy").is_disabled())
        self.assertEqual(self.actions, [])

    def test_same_state_still_accepts_a_new_auto_update_offer_once(self):
        page = self.page
        page.evaluate("""async () => {
            settings.updates = settings.autoInstall = true;
            await checkUpdate(false);
            await refreshing;
        }""")
        page.wait_for_function("() => !document.getElementById('install-update').disabled")
        self.advance(5000)
        self.assertEqual(self.actions, ["/install-update"])

    def test_changes_to_conflict_and_update_status_bypass_idle_paint(self):
        self.state.update(blocked=dict(attempt=1, port=8080))
        self.page.evaluate("() => update()")
        self.assertTrue(self.page.locator("#port-conflict").is_visible())
        self.page.evaluate("() => document.getElementById('port-conflict').close()")
        self.state.update(updating=True, updatePage="/worker")
        self.page.evaluate("() => update()")
        self.assertFalse(self.page.locator("#port-conflict").is_visible())
        self.assertEqual(self.page.locator("#update-worker").get_attribute("src"), "/worker")
        self.state.update(updating=False, updatePage="")
        self.advance(650)
        self.assertIsNone(self.page.locator("#update-worker").get_attribute("src"))

    def test_progress_and_commands_refresh_without_waiting_for_the_idle_timer(self):
        page = self.page
        self.state.update(busy=True, ready=False, message="Copying 42%")
        page.evaluate("() => update()")
        self.assertEqual(page.locator("#meter").get_attribute("aria-valuenow"), "42")
        self.state.update(message="Copying 94%", left="About 20 seconds left.")
        self.advance(650)
        self.assertEqual(page.locator("#meter").get_attribute("aria-valuenow"), "94")
        self.assertEqual(page.locator("#progress-label").text_content(), "Copying 94% · About 20 seconds left.")
        self.state.update(ready=True, busy=False, message="", left="", services=True, running=False)
        self.advance(650)
        self.assertTrue(page.locator("#exit").is_disabled())
        self.state.update(running=True)
        self.advance(650)
        self.assertFalse(page.locator("#exit").is_disabled())
        page.evaluate("() => act('check')")
        self.assertEqual(self.actions, ["/check"])
        self.assertFalse(page.locator("#check").is_disabled())
        self.state.update(busy=True, message="Stopping")
        page.evaluate("() => act('stop')")
        self.assertTrue(page.locator("#stop").is_disabled())
        self.state.update(services=False, running=False, busy=False, message="Stopped")
        self.advance(650)
        self.assertEqual(page.locator("#message").text_content(), "Stopped")
        self.assertFalse(page.locator("#import-save").is_disabled())


if __name__ == "__main__":
    unittest.main()
