#!/usr/bin/env python3
"""Check guide/build-guide.html in Chromium (Playwright): layout, behaviour, and the
synced-marks and Comment code against a mocked claude.ai runtime.
Screenshots go to guide/shots/."""
import os, pathlib, sys, json
from playwright.sync_api import sync_playwright

ROOT = pathlib.Path(__file__).resolve().parent.parent
PAGE = (ROOT / "guide/build-guide.html").read_text(encoding="utf-8")
SKELETON = ('<!doctype html><html><head><meta charset=utf8><meta name=viewport content="width=device-width,initial-scale=1,viewport-fit=cover">'
            '<style>:root{color-scheme:light;box-sizing:border-box}body{margin:0;font:14px sans-serif}img{max-width:100%}[hidden]{display:none!important}</style></head><body>'
            + PAGE + '</body></html>')
SHOTS = ROOT / "guide/shots"; SHOTS.mkdir(exist_ok=True)
EXE = next((p for p in ["/opt/pw-browsers/chromium-1243/chrome-linux64/chrome", "/opt/pw-browsers/chromium/chrome-linux64/chrome"] if os.path.exists(p)), None)
errors = []

MOCK = """
window.__writes = []; window.__composer = [];
(function(){
  var listeners = [];
  var stored = {steps:{s01:true}, cps:{'1':'pass','3':'fail'}, updatedAt:'x'};
  var ref = {
    set: function(d){ window.__writes.push(JSON.parse(JSON.stringify(d))); return Promise.resolve(); },
    onSnapshot: function(fn){ listeners.push(fn); setTimeout(function(){ fn({exists:true, data:function(){return stored;}}); }, 30); return function(){}; }
  };
  var ns = {
    db: {doc: function(p){ window.__docPath = p; return ref; }},
    user: {id: function(){ return Promise.resolve('u_test'); }},
    comments: {openComposer: function(o){ window.__composer.push(o.element && o.element.id); return Promise.resolve(); }}
  };
  window.claude = {use: function(n){ return new Promise(function(r){ setTimeout(function(){ r(ns[n] || null); }, 10); }); }};
})();
"""

with sync_playwright() as p:
    b = p.chromium.launch(executable_path=EXE) if EXE else p.chromium.launch()

    def page(width, scheme, wrapped, mock=False):
        ctx = b.new_context(viewport={"width": width, "height": 900}, color_scheme=scheme)
        if mock: ctx.add_init_script(MOCK)
        pg = ctx.new_page()
        errs = []
        pg.on("pageerror", lambda e: errs.append(str(e)))
        pg.on("console", lambda m: errs.append(m.text) if m.type == "error" and "fonts.g" not in m.text else None)
        if wrapped:
            pg.set_content(SKELETON, wait_until="load")
        else:
            pg.goto((ROOT / "guide/build-guide.html").as_uri())
        pg.wait_for_timeout(300)
        return ctx, pg, errs

    # layout at two widths, both themes, all fail panels open
    for wrapped in (False, True):
        for width in (1100, 390):
            for scheme in ("light", "dark"):
                ctx, pg, errs = page(width, scheme, wrapped)
                pg.evaluate("document.querySelectorAll('details').forEach(d=>d.open=true)")
                pg.wait_for_timeout(100)
                sw = pg.evaluate("document.documentElement.scrollWidth")
                if sw > width: errors.append(f"horizontal scroll {sw}px at {width} {scheme} wrapped={wrapped}")
                broken = pg.evaluate("[...document.images].filter(i=>!i.complete||i.naturalWidth===0).length")
                if broken: errors.append(f"{broken} image(s) failed to load")
                hidden = pg.evaluate("[...document.querySelectorAll('.b-stuck')].every(b=>b.hidden)")
                if not hidden: errors.append("Comment buttons visible without a runtime")
                if errs: errors.append(f"console errors ({width} {scheme}): {errs}")
                if width == 390 and scheme == "light" and not wrapped:
                    pg.locator("#cp8").scroll_into_view_if_needed()
                    pg.screenshot(path=str(SHOTS / "phone-cp8.png"))
                    pg.locator("#p4").scroll_into_view_if_needed()
                    pg.screenshot(path=str(SHOTS / "phone-part4.png"))
                if width == 1100 and scheme == "dark" and not wrapped:
                    pg.locator("#cp10").scroll_into_view_if_needed()
                    pg.screenshot(path=str(SHOTS / "desktop-dark-cp10.png"))
                    pg.locator("#need-diagram").scroll_into_view_if_needed()
                    pg.screenshot(path=str(SHOTS / "desktop-dark-wiring.png"))
                ctx.close()

    # behaviour without a runtime
    ctx, pg, errs = page(1100, "light", False)
    pg.click("#cp4-fail")
    if not pg.evaluate("document.getElementById('cp4-help').open"): errors.append("Fail didn't open the help panel")
    if "1 failed" not in pg.text_content("#count"): errors.append("count didn't show the failure")
    pg.click("#cp4-pass")
    if pg.evaluate("document.getElementById('cp4-help').open"): errors.append("Pass didn't close the help panel")
    if pg.get_attribute(".lamp[data-lamp='4']", "class").find("pass") < 0: errors.append("lamp didn't turn green")
    pg.check("#chk-s41")
    if "done" not in pg.get_attribute("#s41", "class"): errors.append("ticking a step didn't dim it")
    if pg.text_content("[data-tick-count='pt']") != "0 of 11 parts in the project box": errors.append("parts count wrong at start: " + pg.text_content("[data-tick-count='pt']"))
    pg.check("#chk-pt-xiao"); pg.check("#chk-pt-spade")
    if pg.text_content("[data-tick-count='pt']") != "2 of 11 parts in the project box": errors.append("parts count didn't follow ticks")
    if "done" not in (pg.get_attribute("#need-xiao", "class") or ""): errors.append("ticked part row didn't fade")
    pg.check("#chk-pr-case")
    if pg.text_content("[data-tick-count='pr']") != "1 of 3 prints done": errors.append("print count didn't follow ticks")
    ctx.close()

    # mocked runtime: stored marks load, two quick clicks make one write, Comment opens the composer
    ctx, pg, errs = page(1100, "light", True, mock=True)
    pg.wait_for_timeout(400)
    if "pass" not in (pg.get_attribute("#cp1", "class") or ""): errors.append("stored marks didn't load (cp1)")
    if "fail" not in (pg.get_attribute("#cp3", "class") or ""): errors.append("stored marks didn't load (cp3)")
    if pg.evaluate("window.__docPath") != "data/users/u_test/marks": errors.append("marks doc path wrong")
    pg.click("#cp5-pass"); pg.click("#cp6-pass")
    pg.wait_for_timeout(1200)
    writes = pg.evaluate("window.__writes")
    if len(writes) != 1: errors.append(f"expected 1 write after two quick clicks, got {len(writes)}")
    elif writes[0]["cps"].get("6") != "pass" or writes[0]["cps"].get("1") != "pass":
        errors.append(f"write content wrong: {writes[0]}")
    vis = pg.evaluate("[...document.querySelectorAll('.b-stuck')].filter(b=>!b.hidden).length")
    if vis != 14: errors.append(f"expected 14 Comment buttons with the runtime, got {vis}")
    pg.click("button.b-stuck[data-for='cp8']")
    pg.wait_for_timeout(100)
    if pg.evaluate("window.__composer") != ["cp8"]: errors.append(f"composer opened on {pg.evaluate('window.__composer')}")
    if errs: errors.append(f"console errors with runtime: {errs}")
    ctx.close()
    b.close()

if errors:
    print("\n".join("FAIL " + e for e in errors)); sys.exit(1)
print("guide page OK: no sideways scroll at 1100/390 px in light and dark (disk and wrapped), "
      "fail/pass/tick behaviour, synced marks (load, one write per burst), Comment opens on the right checkpoint")
