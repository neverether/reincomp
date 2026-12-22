"""Exercise the real picker and player controls with a small in-memory catalog."""
import os
from pathlib import Path
import unittest

ARCHIVE = Path(os.environ.get("BUNKER_CHECKOUT", Path(__file__).resolve().parents[4] / "bunker")) / "android/app/src/main/python/archive"

# Supply the tab host and a delayed model loader. No game resources, WebGL or
# local server are required to exercise selection, navigation and cancellation.
PAGE = """
<!doctype html>
<html lang="en" data-design="visual" data-theme="dark">
<meta name="viewport" content="width=device-width, initial-scale=1">
<style>
*{box-sizing:border-box} [hidden]{display:none!important}
:root{--ink:#ede9d6;--paper:#20211d;--brass:#e6ca77;--line:#787;}
.actor-player{height:60px} #weapon-picker{height:400px}
</style>
<main>
{% from "_studio_icons.html" import glyph %}
<div class="af-actor">
  <div id="stage"></div>
  {% include "_player.html" %}
  <button id="weapon-launch" aria-controls="weapon-picker">Weapon</button>
  <button aria-controls="af-poses">Motion</button>
  {% include "_weapons.html" %}
  <div id="af-poses">{% include "_motions.html" %}</div>
</div>
</main>
<script type="module">
import {weapons} from "/weapons.js";
const buttons = document.querySelectorAll('button[aria-controls]');
for (const button of buttons) button.onclick = () => {
  for (const b of buttons) document.getElementById(b.getAttribute("aria-controls")).hidden = b !== button;
};
const stored = new Map();
window.BunkerView = {store(k,v){if(v!==undefined)stored.set(k,v);return stored.get(k)}};
const actor = {getObjectByName(){return {add(){}}}};
const scene = () => ({userData:{},getObjectByName(){},traverse(f){f(this)},removeFromParent(){}});
const loader = {async loadAsync(url){
  if(url.includes("wp001008")) await new Promise(resolve => window.release = resolve);
  if(url.includes("wp001009")) throw Error("Unavailable");
  return {scene:scene()};
}};
window.played = [];
window.gear = weapons(actor,loader,b=>{
  played.push(b.textContent);
  for (const button of document.querySelectorAll("[data-motion]")) button.classList.toggle("on",button===b);
  gear.pose({name:b.dataset.motion,tracks:[]},false);
  document.querySelector(".af-scrub").hidden=false;
},()=>{});
</script></html>
"""


class Equipment(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from jinja2 import Environment, FileSystemLoader
            from playwright.sync_api import Error, sync_playwright
        except ImportError:
            raise unittest.SkipTest("requires Playwright and Jinja2")
        driver = sync_playwright().start()
        cls.addClassCleanup(driver.stop)
        try:
            cls.browser = driver.chromium.launch(executable_path=os.environ.get("CHROMIUM"))
        except Error:
            raise unittest.SkipTest("set CHROMIUM to the local browser executable")
        cls.addClassCleanup(cls.browser.close)
        env = Environment(loader=FileSystemLoader(ARCHIVE / "templates"), autoescape=True)
        env.globals.update(t=lambda k, fallback="", **_: fallback or k.split(".")[-1],
                           mdl=lambda asset: asset, mtn=lambda _, clip: clip)
        cls.html = env.from_string(PAGE).render(
            actor=True, subject="ch001001", images=False,
            motions=[dict(group="battle", clip="anim_bt_ch001_idle_01_lp", label="Idle"),
                     dict(group="battle", clip="anim_bt_ch001_skill_001", label="Attack")])

    def setUp(self):
        self.page = self.browser.new_page(viewport={"width": 350, "height": 760}, has_touch=True)
        self.addCleanup(self.page.close)
        self.page.set_default_timeout(4500)
        self.errors = []
        self.page.on("pageerror", lambda e: self.errors.append(str(e)))
        self.page.route("https://archive.test/**", self.respond)
        self.page.goto("https://archive.test/viewer/ch001001")
        for name in ("weapons.css", "studio.css"):
            self.page.add_style_tag(content=(ARCHIVE / "static" / name).read_text(encoding="utf8"))
        self.page.locator("#weapon-launch").tap()
        self.page.locator("button[data-weapon]").first.wait_for()

    def respond(self, route):
        if route.request.url.endswith("/weapons"):
            rows = [dict(asset=f"wp001{i:03d}", id=i, kind=1, stars=4, name=f"Example sword {i}")
                    for i in range(1, 61)]
            rows[0]["name"] = rows[1]["name"] = "Example twins"
            route.fulfill(json=dict(rows=rows, preferred=1, paired=5, types={"1": "Sword"}))
        elif route.request.url.endswith("/weapons.js"):
            route.fulfill(path=ARCHIVE / "static/weapons.js", content_type="text/javascript")
        else:
            route.fulfill(body=self.html, content_type="text/html")

    def item(self, number):
        return self.page.locator(f'button[data-weapon="wp001{number:03d}"]')

    def test_names_and_position_persist_when_comparing(self):
        p = self.page
        self.assertEqual(p.locator("#weapon-options strong").first.text_content(), "Example sword 5")
        self.assertTrue(p.locator("#weapon-options strong").evaluate_all(
            "names => names.every(n=>n.clientWidth>40 && n.clientHeight>=12 && n.scrollHeight<=n.clientHeight+1)"))
        self.item(5).tap()
        p.locator("#battle-next").tap()
        p.locator("#weapon-search").fill("Example")
        p.locator("#weapon-type").select_option("1")
        self.item(4).evaluate("""b => {
            const pane = b.closest("#weapon-results");
            pane.scrollTop += b.getBoundingClientRect().top - pane.getBoundingClientRect().top;
        }""")
        for number in (4, 6):
            target = self.item(number).bounding_box()
            before = p.locator("#weapon-results").evaluate("el => el.scrollTop")
            self.assertGreater(before, 0)
            p.touchscreen.tap(target["x"] + target["width"] / 2, target["y"] + target["height"] / 2)
            self.assertEqual(self.item(number).get_attribute("aria-pressed"), "true")
            self.assertTrue(p.locator("#weapon-picker").is_visible())
            self.assertEqual(p.locator("#weapon-results").evaluate("el => el.scrollTop"), before)
            self.assertEqual(p.locator("#weapon-search").input_value(), "Example")
            self.assertEqual(p.locator("#weapon-type").input_value(), "1")
            self.assertEqual(p.evaluate("played"), ["Idle", "Attack"])
        p.locator("#weapon-layout").tap()
        self.assertEqual(p.locator("#weapon-picker").get_attribute("data-layout"), "list")
        self.assertEqual(self.item(6).get_attribute("aria-pressed"), "true")
        self.assertFalse(self.errors)

    def test_same_name_and_rarity_remain_distinct_after_filtering(self):
        p = self.page
        slot = p.locator("#choose-weapon")
        search = p.locator("#weapon-search")
        for number, width, height in [(1, 320, 690), (2, 667, 375)]:
            p.set_viewport_size({"width": width, "height": height})
            search.fill("twins")
            item = self.item(number)
            model = item.get_attribute("data-weapon")
            self.assertEqual(item.locator(".weapon-id").inner_text(), model)
            item.tap()
            search.fill("wp001003")
            self.assertEqual(item.count(), 0)
            self.assertEqual(slot.locator("strong").inner_text(), "Example twins")
            self.assertIn(model, slot.inner_text())
        self.item(3).tap()
        self.assertNotIn("wp001", slot.inner_text())
        self.assertFalse(self.errors)

    def test_late_request_and_error_do_not_replace_the_last_selection(self):
        p = self.page
        self.item(8).tap()
        p.wait_for_function("typeof window.release === 'function'")
        self.item(7).tap()
        p.evaluate("release()")
        self.item(9).tap()
        p.locator("#weapon-status").wait_for()
        self.assertTrue(p.locator("#weapon-picker").is_visible())
        self.assertEqual(p.evaluate("gear.equipped.id"), 7)
        self.item(3).tap()
        self.assertFalse(p.locator("#weapon-status").is_visible())
        self.assertEqual(p.evaluate("gear.equipped.id"), 3)
        p.locator("#remove-weapon").tap()
        self.assertNotIn("weapon=", p.url)
        self.assertFalse(self.errors)


if __name__ == "__main__":
    unittest.main()
