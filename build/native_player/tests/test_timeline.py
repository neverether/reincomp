"""Exercise the shared timeline on a phone and desktop without game data."""
import os
from pathlib import Path
import unittest

STATIC = Path(os.environ.get("BUNKER_CHECKOUT", Path(__file__).resolve().parents[4] / "bunker")) / "overlays/python/web/static"

PAGE = """
<!doctype html>
<html data-design="visual" lang="en"><head><meta name="viewport" content="width=device-width, initial-scale=1">
<style>
  *{box-sizing:border-box}
  :root{--ink:#34342c;--paper:#d7d1bc;--surface:#e0dac4;--line:#444;--soft:#7774;
        --brass:#694a20;--mono:monospace;--sans:monospace;--fs-small:13px;--fs-ui:14px;--fs-label:12px}
  main{height:calc(100dvh - 20px);display:flex;flex-direction:column}
</style></head><body><main><div id="test"></div></main>
<script>
window.BunkerView={
  make(tag,cls="",text=""){const e=document.createElement(tag);e.className=cls;e.textContent=text;return e},
  icon(){return document.createElementNS("http://www.w3.org/2000/svg","svg")},count:String
};
</script></body></html>
"""

START = """() => {
  const day=86400000,now=Date.UTC(2022,7,19);
  const events=Array.from({length:24},(_,n)=>({
    key:"test-"+n,kind:n%2?"event":"summon",name:"Run "+n,date:"August 2022",
    start:now-day*(n%4),end:now+day*(n+1),soon:n<7
  }));
  events.push({key:"point",kind:"summon",start:now,end:now,name:"Date only",date:"19 August"});
  events.push({key:"late",kind:"event",start:now+19*day,end:now+20*day,name:"Late",date:"7 September"});
  window.state={};window.saved=0;
  window.chart=window.BunkerTimeline(document.querySelector("#test"),{
    state:window.state,events,hidden:new Set(),now,start:now-170*day,end:now+180*day,
    matches:e=>!window.needle||e.key===window.needle,
    kinds:[["summon","Summons"],["event","Events"]],allowList:true,
    words:{zoom:["2 weeks","6 weeks","3 months"],month:"Month",range:"Time range",prev:"Previous",next:"Next",
      origin:"Today",timeline:"Timeline",list:"List",empty:"Empty",soon:"Ending in 7 days · {n}",all:"All"},
    onHidden:()=>window.saved++,link:e=>{let a=document.createElement("a");a.href="/"+e.key;a.textContent="Open";return a}
  });
}"""


class RunTimeline(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from playwright.sync_api import Error, sync_playwright
        except ImportError:
            raise unittest.SkipTest("requires Playwright")
        driver = sync_playwright().start()
        cls.addClassCleanup(driver.stop)
        try:
            cls.browser = driver.chromium.launch(executable_path=os.environ.get("CHROMIUM"))
        except Error:
            raise unittest.SkipTest("set CHROMIUM to the local browser executable")
        cls.addClassCleanup(cls.browser.close)

    def setUp(self):
        self.page = self.browser.new_page(viewport={"width": 390, "height": 844}, has_touch=True)
        self.addCleanup(self.page.close)
        self.page.set_default_timeout(3000)
        self.errors = []
        self.page.on("pageerror", lambda error: self.errors.append(str(error)))
        self.page.set_content(PAGE)
        self.page.add_style_tag(path=STATIC / "css/run-timeline.css")
        self.page.add_script_tag(path=STATIC / "js/run-timeline.js")
        self.page.evaluate(START)

    def tearDown(self):
        self.assertEqual(self.errors, [])

    def test_zoom_selection_and_filters(self):
        page = self.page
        for n in (14, 42, 92):
            page.click(f'[data-days="{n}"]')
            self.assertEqual(page.evaluate("state.days"), n)
            self.assertEqual(page.locator(".rt-point").count(), 1)
            self.assertTrue(page.is_visible(".rt-now"))
            self.assertGreater(page.locator(".rt-board").evaluate("b=>b.scrollWidth-b.clientWidth"), 30)
        self.assertEqual(page.evaluate("saved"), 0)
        page.click(".rt-soon")
        self.assertEqual(page.locator(".rt-run").count(), 7)
        page.click('[data-kind="summon"].rt-button')
        self.assertEqual(page.locator(".rt-run").count(), 3)
        self.assertEqual(page.evaluate("saved"), 1)
        page.click(".rt-switch")
        self.assertEqual(page.locator(".rt-entry").count(), 3)
        page.click(".rt-switch")
        page.click('[data-kind="event"].rt-button')
        self.assertTrue(page.is_visible(".rt-blank"))
        page.click(".rt-blank button")
        self.assertEqual(page.locator(".rt-run").count(), 7)

    def test_search_result_outside_phone_view_survives_rotation(self):
        page = self.page
        page.evaluate("()=>{window.needle='late';window.chart.refresh(true)}")
        for w, h in ((390, 844), (844, 390), (320, 640)):
            page.set_viewport_size({"width": w, "height": h})
            page.wait_for_function("document.querySelector('#test').classList.contains('rt-phone')===(innerWidth<600)")
            self.assertEqual(page.evaluate("state.active"), "late")
            run = page.locator(".rt-run[aria-pressed=true]")
            self.assertTrue(run.is_visible())
            rect = run.bounding_box()
            self.assertLess(rect["x"], w - 20)
            self.assertGreater(rect["x"] + rect["width"], 20)

    def test_pan_sticky_ruler_rotation_and_keyboard(self):
        page = self.page
        page.locator(".rt-board").evaluate("b=>{b.scrollTop=b.scrollHeight;b.scrollLeft+=60}")
        page.wait_for_function("document.querySelector('.rt-board').scrollTop>100")
        top = page.locator(".rt-board").bounding_box()["y"]
        self.assertLess(abs(page.locator(".rt-axis").bounding_box()["y"] - top), 3)
        self.assertLessEqual(page.evaluate("document.documentElement.scrollWidth"), 390)
        page.set_viewport_size({"width": 1200, "height": 720})
        page.wait_for_function("!document.querySelector('.rt-phone')")
        page.focus(".rt-board")
        page.keyboard.press("Home")
        first = page.evaluate("state.active")
        page.keyboard.press("ArrowDown")
        self.assertNotEqual(page.evaluate("state.active"), first)
        self.assertEqual(page.locator(".rt-open").get_attribute("href"), "/" + page.evaluate("state.active"))
        page.keyboard.press("PageDown")
        self.assertFalse(page.is_visible(".rt-now"))
        page.click(".rt-steps button:last-child")
        self.assertTrue(page.is_visible(".rt-now"))
        self.assertEqual(page.evaluate("saved"), 0)


if __name__ == "__main__":
    unittest.main()
