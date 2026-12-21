#!/usr/bin/env python3
"""Draw Cellmate's wiring diagram: docs/wiring.svg and docs/wiring.png.
Run: python3 tools/make_wiring.py   (the PNG needs Playwright + Chromium)"""
import pathlib, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
W, H = 1000, 660
BLUE, YEL, BLK, RES = "#1f6fd1", "#d9a400", "#222", "#8a5a2b"
o = []
a = o.append
a(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" font-family="DejaVu Sans, Arial, sans-serif">')
a(f'<rect width="{W}" height="{H}" fill="#ffffff"/>')
a('<text x="30" y="36" font-size="22" font-weight="700" fill="#111">Cellmate wiring</text>')
a('<text x="30" y="58" font-size="13" fill="#444">XIAO ESP32-C3 seen from the top (metal shield up), USB-C pointing up.</text>')
a('<text x="30" y="76" font-size="13" fill="#444">Yellow block contacts are counted from the end nearest the battery\'s minus slot.</text>')

# ---- battery side ----------------------------------------------------------------
bx = 60
a(f'<rect x="{bx-20}" y="104" width="300" height="486" rx="14" fill="#f2f2f0" stroke="#999"/>')
a(f'<text x="{bx}" y="580" font-size="14" font-weight="700" fill="#333">Makita LXT battery (top)</text>')
# minus slot
a(f'<rect x="{bx+10}" y="128" width="120" height="26" rx="4" fill="#ddd" stroke="#555"/>')
a(f'<text x="{bx+140}" y="146" font-size="13" fill="#222">minus (−) slot</text>')
# spade
a(f'<rect x="{bx+55}" y="120" width="30" height="40" fill="#c8c8c8" stroke="#333"/>')
a(f'<text x="{bx+56}" y="176" font-size="11" fill="#333">spade</text>')
# connector contacts
cy0, step = 200, 44
contacts = {}
a(f'<rect x="{bx+150}" y="{cy0-22}" width="100" height="{step*7}" rx="6" fill="#f6b26b" stroke="#a0622a"/>')
a(f'<text x="{bx+150}" y="{cy0-30}" font-size="12" fill="#333">OTOTEC yellow block</text>')
for i in range(1, 8):
    y = cy0 + (i - 1) * step
    contacts[i] = (bx + 250, y)
    used = i in (2, 6)
    fill = "#fff" if used else "#eee"
    a(f'<rect x="{bx+238}" y="{y-8}" width="16" height="16" fill="{fill}" stroke="#333"/>')
    note = {2: "2  DATA", 6: "6  ENABLE"}.get(i, str(i))
    a(f'<text x="{bx+160}" y="{y+5}" font-size="13" font-weight="{700 if used else 400}" fill="{"#111" if used else "#888"}">{note}</text>')
a(f'<rect x="{bx+10}" y="{cy0 + 7*step + 22}" width="120" height="26" rx="4" fill="#ddd" stroke="#555"/>')
a(f'<text x="{bx+140}" y="{cy0 + 7*step + 33}" font-size="12" fill="#222">plus (+) slot:</text>')
a(f'<text x="{bx+140}" y="{cy0 + 7*step + 48}" font-size="12" fill="#222">nothing here</text>')
a(f'<text x="{bx+150}" y="{cy0 + 7*step + 6}" font-size="11" fill="#555">7 is often missing</text>')

# ---- XIAO --------------------------------------------------------------------
xl, xr, yt = 580, 840, 150
rows = [yt + 30 + r * 40 for r in range(7)]
left = ["D0", "D1", "D2", "D3", "D4", "D5", "D6"]
right = ["5V", "GND", "3V3", "D10", "D9", "D8", "D7"]
a(f'<rect x="{xl}" y="{yt}" width="{xr-xl}" height="{rows[-1]-yt+30}" rx="10" fill="#2b5c3a" stroke="#123"/>')
a(f'<rect x="{(xl+xr)//2-28}" y="{yt-18}" width="56" height="26" rx="6" fill="#bbb" stroke="#555"/>')
a(f'<text x="{(xl+xr)//2}" y="{yt-24}" font-size="12" text-anchor="middle" fill="#333">USB-C</text>')
a(f'<rect x="{(xl+xr)//2-60}" y="{rows[3]+12}" width="120" height="96" rx="4" fill="#9aa3a0" stroke="#555"/>')
a(f'<text x="{(xl+xr)//2}" y="{rows[4]+26}" font-size="12" text-anchor="middle" fill="#222">shield</text>')
a(f'<text x="{(xl+xr)//2}" y="{rows[-1]+52}" font-size="13" text-anchor="middle" fill="#222" font-weight="700">XIAO ESP32-C3</text>')
pins = {}
for r, name in enumerate(left):
    pins[name] = (xl, rows[r])
for r, name in enumerate(right):
    pins[name] = (xr, rows[r])
used = {"D1", "D2", "3V3", "GND"}
for name, (x, y) in pins.items():
    u = name in used
    a(f'<rect x="{x-9}" y="{y-9}" width="18" height="18" fill="{"#f4d03f" if u else "#c9b458"}" stroke="#333"/>')
    tx = x + 16 if x == xl else x - 16
    anchor = "start" if x == xl else "end"
    a(f'<text x="{tx}" y="{y+5}" font-size="13" text-anchor="{anchor}" fill="#fff" font-weight="{700 if u else 400}">{name}</text>')

def res(path, box, label):
    a(f'<polyline points="{path}" fill="none" stroke="{RES}" stroke-width="3"/>')
    x, y = box
    a(f'<rect x="{x-34}" y="{y-11}" width="68" height="22" rx="6" fill="#e9d3a9" stroke="{RES}" stroke-width="2"/>')
    a(f'<text x="{x}" y="{y+5}" font-size="12" text-anchor="middle" fill="#3a2a10" font-weight="700">{label}</text>')

d1, d2, v3 = pins["D1"], pins["D2"], pins["3V3"]
res(f"{d1[0]},{d1[1]+9} {d1[0]},{d1[1]+20} {v3[0]},{d1[1]+20} {v3[0]},{v3[1]-9}", ((xl+xr)//2, d1[1]+20), "R1 4.7k")
res(f"{d2[0]},{d2[1]+9} {d2[0]},{d2[1]+20} {v3[0]},{d2[1]+20} {v3[0]},{v3[1]+9}", ((xl+xr)//2, d2[1]+20), "R2 4.7k")

def wire(points, color, label, lx, ly):
    a(f'<polyline points="{points}" fill="none" stroke="{color}" stroke-width="4" stroke-linejoin="round"/>')
    a(f'<text x="{lx}" y="{ly}" font-size="13" fill="{color}" font-weight="700">{label}</text>')

c2, c6 = contacts[2], contacts[6]
wire(f"{d1[0]},{d1[1]} 545,{d1[1]} 545,{c2[1]} {c2[0]},{c2[1]}", BLUE, "ribbon, 1 dot → D1", 316, c2[1]-10)
wire(f"{d2[0]},{d2[1]} 520,{d2[1]} 520,{c6[1]} {c6[0]},{c6[1]}", YEL, "ribbon, 2 dots → D2", 316, c6[1]-10)
g = pins["GND"]
wire(f"{g[0]},{g[1]} 900,{g[1]} 900,96 {bx+70},96 {bx+70},120", BLK, "black: GND → spade in the minus slot", 420, 90)

a(f'<text x="30" y="{H-34}" font-size="13" fill="#444">Each pad is a square with one wire on it, drawn in its real position: count XIAO pads from the USB end.</text>')
a(f'<text x="30" y="{H-14}" font-size="13" fill="#444">No lines cross. The ribbon wires are all white: blue and yellow here only tell them apart. Both resistors end on the one 3V3 pad.</text>')
a('</svg>')
svg = "\n".join(o)
(ROOT / "docs").mkdir(exist_ok=True)
(ROOT / "docs/wiring.svg").write_text(svg)
print("docs/wiring.svg written")

try:
    from playwright.sync_api import sync_playwright
except ImportError:
    sys.exit("Playwright missing: only the SVG was written")
import os
exe = "/opt/pw-browsers/chromium-1243/chrome-linux/chrome"
with sync_playwright() as p:
    kw = {"executable_path": exe} if os.path.exists(exe) else {}
    b = p.chromium.launch(**kw)
    pg = b.new_page(viewport={"width": W, "height": H}, device_scale_factor=2)
    pg.set_content(f'<html><body style="margin:0">{svg}</body></html>')
    tmp = ROOT / "docs/wiring.png.tmp"
    pg.screenshot(path=str(tmp), clip={"x": 0, "y": 0, "width": W, "height": H}, type="png")
    b.close()
    tmp.replace(ROOT / "docs/wiring.png")
print("docs/wiring.png written")
