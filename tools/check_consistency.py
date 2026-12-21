#!/usr/bin/env python3
"""Check the build guide against the firmware and the build folder.

* Every line of serial output the guide shows (pre[data-out]) matches a string
  the named sketch can print (printf specifiers act as wildcards).
* Every compile-size line (pre[data-size]) matches firmware/build_sizes.txt.
* Every file or sketch path the guide names exists.
* Every "step N.M" and "checkpoint N" reference points at something that exists,
  in the guide and in the test sketches' FAIL messages.
* Pins, passwords and the version in the guide match config.h.
"""
import html, pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
guide = (ROOT / "guide/build-guide.html").read_text(encoding="utf-8")
errors = []

SOURCES = {
    "tests": ["firmware/tests/test_decode.cpp", "firmware/tests/test_send_plan.cpp"],
    "T1_board_alive": ["firmware/hw_tests/T1_board_alive/T1_board_alive.ino"],
    "T2_pullups": ["firmware/hw_tests/T2_pullups/T2_pullups.ino"],
    "T3_battery_link": ["firmware/hw_tests/T3_battery_link/T3_battery_link.ino"],
    "cellmate": ["firmware/cellmate/cellmate.ino"],
}
# Lines built from several print calls in a loop
COMPOSITE = {"T3_battery_link": [r"Message:( [0-9A-F]{2}){32}"]}

def literals(path):
    text = (ROOT / path).read_text()
    out = []
    for m in re.finditer(r'(?:printf|println|print)\(\s*"((?:[^"\\]|\\.)*)"', text):
        s = m.group(1).replace('\\"', '"').replace("\\n", "\n")
        for piece in s.split("\n"):
            if piece.strip():
                out.append(piece)
    # ternary string pieces used inside printf arguments
    for m in re.finditer(r'\?\s*"((?:[^"\\]|\\.)*)"\s*:\s*"((?:[^"\\]|\\.)*)"', text):
        out += [g.replace("\\n", "").strip() for g in (m.group(1), m.group(2))]
    return out

def to_regex(fmt):
    parts = re.split(r'(%[-+ 0#]*\d*(?:\.\d+)?(?:l|ll|h)?[sdufXxcp%])', fmt)
    rx = ""
    for p in parts:
        if re.fullmatch(r'%[-+ 0#]*\d*(?:\.\d+)?(?:l|ll|h)?[sdufXxcp%]', p or "x"):
            rx += r"\s*.+?" if p != "%%" else "%"
        else:
            rx += re.escape(p)
    return rx

def line_ok(line, src):
    pats = []
    for f in SOURCES[src]:
        lits = literals(f)
        pats += [to_regex(l) for l in lits]
        # a %s filled by another literal (e.g. the HIGH/LOW ternaries)
        for l in lits:
            if "%s" in l:
                for fill in lits:
                    if "%" not in fill:
                        pats.append(to_regex(l.replace("%s", fill.replace("%", "%%"), 1)))
    pats += COMPOSITE.get(src, [])
    return any(re.fullmatch(p, line.strip()) for p in pats)

# 1. serial output
for m in re.finditer(r'<pre data-out data-src="([^"]+)">(.*?)</pre>', guide, re.S):
    src, body = m.group(1), html.unescape(m.group(2))
    if src not in SOURCES:
        errors.append(f"unknown data-src {src}")
        continue
    for line in body.splitlines():
        if line.strip() and not line_ok(line, src):
            errors.append(f"[{src}] guide line not printed by firmware: {line!r}")

# 2. sizes
sizes = {}
for line in (ROOT / "firmware/build_sizes.txt").read_text().splitlines():
    p = [x.strip() for x in line.split("|")]
    if len(p) == 3: sizes[p[0]] = p[2]
for m in re.finditer(r'<pre data-size="([^"]+)">([^<]*)</pre>', guide):
    if sizes.get(m.group(1)) != m.group(2):
        errors.append(f"size line for {m.group(1)} doesn't match build_sizes.txt")

# 3. paths
for m in re.finditer(r'<code>((?:firmware|cellmate)\\[^<]+)</code>', guide):
    rel = m.group(1).replace("\\", "/")
    if rel.startswith("cellmate/"): rel = rel[len("cellmate/"):]
    if rel == "cellmate": continue
    if not (ROOT / rel).exists():
        errors.append(f"path in guide doesn't exist: {m.group(1)}")
for m in re.finditer(r'<code>(firmware/[^<]+\.sh)</code>', guide):
    if not (ROOT / m.group(1)).exists():
        errors.append(f"script in guide doesn't exist: {m.group(1)}")
for name in ["cellmate.ino", "config.h", "lxt_decode.h", "makita_bus.h", "battery.h", "fleet.h", "ledger.h", "send_plan.h", "web_page.h"]:
    if not (ROOT / "firmware/cellmate" / name).exists():
        errors.append(f"sketch file missing: {name}")
listed = re.search(r"holds (\w+) files", guide)
words = {"nine": 9, "eight": 8, "seven": 7, "six": 6, "five": 5}
if listed and words.get(listed.group(1)) != len(list((ROOT / "firmware/cellmate").glob("*.[hi]*"))):
    errors.append("the guide's sketch file count is wrong")

# 4. references
step_ids = set(re.findall(r'<li id="s(\d\d)"', guide))
cp_ids = set(re.findall(r'data-cp="(\d+)"', guide))
def check_refs(text, where):
    for a, b in re.findall(r'steps? (\d)\.(\d)', text):
        if a + b not in step_ids: errors.append(f"{where}: step {a}.{b} doesn't exist")
    for a, b, c, d in re.findall(r'steps (\d)\.(\d)(?: to |-| and )(\d)\.(\d)', text):
        for x in (a + b, c + d):
            if x not in step_ids: errors.append(f"{where}: step {x[0]}.{x[1]} doesn't exist")
    for n in re.findall(r'[Cc]heckpoint (\d+)', text):
        if n not in cp_ids: errors.append(f"{where}: checkpoint {n} doesn't exist")
check_refs(re.sub(r'<[^>]+>', ' ', guide), "guide")
for f in ["T1_board_alive/T1_board_alive.ino", "T2_pullups/T2_pullups.ino", "T3_battery_link/T3_battery_link.ino"]:
    check_refs((ROOT / "firmware/hw_tests" / f).read_text(), f)
ids = re.findall(r'\bid="([^"]+)"', guide)
dups = {i for i in ids if ids.count(i) > 1}
if dups: errors.append(f"duplicate ids: {sorted(dups)}")
for m in re.finditer(r'<(?:li|tr|figure|div)\b([^>]*)data-comment-target', guide):
    if 'id="' not in m.group(1): errors.append("a data-comment-target without an id")

# 5. config facts
cfg = (ROOT / "firmware/cellmate/config.h").read_text()
def define(name):
    m = re.search(r'#define\s+%s\s+"?([^"\s]+)"?' % name, cfg); return m.group(1)
facts = {
    f"D1 (GPIO{define('PIN_DATA')})": "data pin",
    f"D2 (GPIO{define('PIN_ENABLE')})": "enable pin",
    define("AP_PASSWORD"): "hotspot password",
    f"firmware v{define('CELLMATE_VERSION_STR')}": "version in the eyebrow",
}
for text, what in facts.items():
    if text not in guide: errors.append(f"guide is missing the {what}: {text}")
if define("OTA_PASSWORD") not in guide: errors.append("OTA password not in guide")
for i in range(1, len(cp_ids) + 1):
    if f'href="#cp{i}"' not in guide: errors.append(f"rail lamp missing for checkpoint {i}")
if f"0 of {len(cp_ids)} checkpoints" not in guide: errors.append("rail count text is wrong")

# case files named in the guide exist
for m in re.finditer(r'<code>hardware\\([^<]+)</code>', guide):
    if not (ROOT / "hardware" / m.group(1)).exists():
        errors.append(f"hardware file in guide doesn't exist: {m.group(1)}")
# tick lists: each counter's starting text matches the number of boxes it counts
for m in re.finditer(r'data-tick-count="(\w+)" data-label="([^"]+)">(\d+) of (\d+) ', guide):
    n = len(re.findall(r'data-step="%s-' % m.group(1), guide))
    if int(m.group(4)) != n or m.group(3) != "0":
        errors.append(f"tick counter {m.group(1)} says {m.group(3)} of {m.group(4)}, but there are {n} boxes")
# every assembly step opens with a You need line
for sid in ["s21", "s22", "s31", "s41", "s43", "s44", "s45", "s51", "s52", "s53", "s54", "s55", "s81", "s83"]:
    m = re.search(r'<li id="%s".*?</h4>\s*<p class="you-need">' % sid, guide, re.S)
    nxt = re.search(r'<li id="%s".*?</li>' % sid, guide, re.S)
    if not m or not nxt or m.end() > nxt.end():
        errors.append(f"step {sid} has no You need line after its heading")
if errors:
    print("\n".join("FAIL " + e for e in errors))
    sys.exit(1)
print(f"consistency OK: {len(cp_ids)} checkpoints, {len(step_ids)} steps, {len(ids)} ids, "
      f"{len(re.findall('data-out', guide))} output boxes, {len(re.findall('data-size=', guide))} size lines")
