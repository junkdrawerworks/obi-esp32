#!/usr/bin/env python3
"""Build guide/build-guide.html from guide/build-guide.src.html: inline the wiring
diagram and refresh the compile-size lines from firmware/build_sizes.txt."""
import base64, pathlib, re
root = pathlib.Path(__file__).resolve().parent.parent
src = (root / "guide/build-guide.src.html").read_text(encoding="utf-8")
png = base64.b64encode((root / "docs/wiring.png").read_bytes()).decode()
sizes = {}
for line in (root / "firmware/build_sizes.txt").read_text().splitlines():
    parts = [p.strip() for p in line.split("|")]
    if len(parts) == 3: sizes[parts[0]] = parts[2]
def fill(m):
    name = m.group(1)
    if name not in sizes: raise SystemExit(f"no size recorded for {name}")
    return f'<pre data-size="{name}">{sizes[name]}</pre>'
out = re.sub(r'<pre data-size="([^"]+)">[^<]*</pre>', fill, src)
out = out.replace("__WIRING_PNG__", png)
out = out.replace("__CASE_PNG__", base64.b64encode((root / "docs/case_layout.png").read_bytes()).decode())
(root / "guide/build-guide.html").write_text(out, encoding="utf-8")
print("guide/build-guide.html:", len(out) // 1024, "KB")
