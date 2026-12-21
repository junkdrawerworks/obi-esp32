# Cellmate

A Makita LXT 18V battery reader on a Seeed XIAO ESP32-C3. It clips onto a pack with a pre-wired OTOTEC battery adapter and a ground spade, and shows the pack on your phone: model, charge count, lock state, capacity, manufacturing date, all five cell voltages, the spread between them, and two temperatures. It remembers every pack it has read by ROM ID, so you can name your batteries and watch their cycle counts and cell balance over time. It can run the pack's LED test and clear its error lock, with a guard that refuses when the cells look unhealthy.

Cellmate is a rework of [appositeit/obi-esp32](https://github.com/appositeit/obi-esp32), itself a port of Martin Jansson's [Open Battery Information](https://github.com/mnh-jansson/open-battery-information). The USB port still speaks the upstream OBI bridge protocol, so the official [OBI-1 web tool](https://openbatteryinformation.github.io/obi.html) works with it too.

**Repo:** https://github.com/junkdrawerworks/obi-esp32 (branch `cellmate`)

**Build guide (14 checkpoints):** https://claude.ai/artifact/DQ4LrXLjCr4XqhgVCseeU5 (a copy is at `guide/build-guide.html` and works offline).

## What this version adds

| Area | obi-esp32 | Cellmate |
|---|---|---|
| Charge count, lock, status, capacity | Read two bytes off the official offsets | Same bytes as the official OBI-1 decoder, PC-tested against it on 20,000 random responses |
| Older F0513 packs | Model digits reversed, clear commands missing | Official order and command sequence |
| Bit timing with Wi-Fi on | Interrupt guards commented out | Each bit slot in a critical section; every read done twice and compared |
| Unplugged pack | Last pack's data returned as a success | Each read starts clean |
| Wi-Fi | Credentials compiled in | Setup hotspot (`Cellmate-XXXX`) with a network picker; falls back to it away from home |
| Battery actions | GET links, always "success", no OTA password | POST from buttons only, real results, health guard on Clear errors, OTA password |
| USB serial | Could hang the web server on a partial packet; buffer overflow on long requests | Per-byte timeouts, sized buffers, plus text commands (`read`, `status`, `fleet`, …) |
| History | None | Up to 32 packs by ROM ID, with your own names |
| Packrat (v2.1) | None | Each good read also goes to the Switchboard ledger, where Packrat keeps every pack's history; only on home Wi-Fi with the ledger address and key saved |
| Health | Absolute voltage colours | Verdict from cell spread and limits (OK ≤ 50 mV, WATCH ≤ 100 mV, BAD above or any cell < 2.5 V / > 4.25 V) |
| Libraries | ArduinoJson, PlatformIO | None beyond the ESP32 core; opens in the Arduino IDE |
| Leftovers | `Makita.h` battery *emulator* shipped but unused | Removed |

## Folder map

```
guide/build-guide.html        The build guide (generated from build-guide.src.html)
docs/DESIGN.md                How it works, decisions, protocol notes, open risks
docs/wiring.png / .svg        Wiring diagram
firmware/cellmate/            The sketch: cellmate.ino, config.h (pins, names, tuning),
                              lxt_decode.h, makita_bus.h, battery.h, fleet.h, ledger.h,
                              send_plan.h, web_page.h
firmware/web/index.html       The phone page (opens in demo mode from disk)
firmware/hw_tests/            T1 board alive, T2 pull-ups, T3 battery link
firmware/tests/               PC tests: the decoder and the Packrat send plan (run_tests.sh)
firmware/build_sizes.txt      Compile sizes recorded by tools/build_all.sh
hardware/                     The case: make_case.py remixes MakerWorld 2087559 (in source/) for the XIAO;
                              cellmate_housing.stl, cellmate_cradle.stl, cellmate_lid.stl
tools/                        build_all.sh, embed_web.py, make_wiring.py, build_guide.py,
                              check_consistency.py, check_guide_page.py, verify_all.sh
```

## Quick start

1. Arduino IDE, board **XIAO_ESP32C3**, ESP32 core 3.x. No libraries to install.
2. Wire it (guide Parts 4–5): the OTOTEC ribbon wires for contact 2 (data) and contact 6 (enable) to D1 and D2, found by continuity, each with 4.7 kΩ to 3V3; GND → spade in the battery's minus slot. Contacts are counted from the end nearest the minus slot.
3. Upload `firmware/cellmate`. Join the `Cellmate-XXXX` hotspot (password `makita18v`), open `http://192.168.4.1`, pick your network.
4. Open the IP it prints (or `http://cellmate.local`) and press **Read battery**.

Edit the page in `firmware/web/index.html`, then run `python3 tools/embed_web.py` to regenerate `web_page.h`.

## Status

Verified here: Cellmate and all three test sketches compile against ESP32 core 3.3.12 for the XIAO ESP32-C3 (main sketch also for the C3 Super Mini); the decoder passes 21 PC checks including two 20,000-vector comparisons with the official decoder, and the Packrat send plan passes 30; firmware v2.1.0 fills 94% of the app partition; the phone page runs in demo mode with no console errors; the guide passes its consistency and browser checks.

**Not verified: nothing has run on real hardware yet.** The one-wire bit timings are unchanged from the upstream firmware; the critical-section wrapping, hotspot, history and guard are new. Contact numbering (2 = data, 6 = enable from the minus end) comes from two independent write-ups that agree; T3 detects swapped wires. The XIAO's fit in the MakerWorld case, and whether it needs a USB-C backstop cradle, are unconfirmed.

## Licence

MIT, as obi-esp32. Upstream Open Battery Information is credited above.
