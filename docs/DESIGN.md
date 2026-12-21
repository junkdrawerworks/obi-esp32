# Cellmate design notes

## How it works

The Makita LXT pack's controller talks over a single open-drain data line using 1-Wire-style timing, but it isn't a standard 1-Wire device: commands follow either a `0x33` (read ROM, then 8 ID bytes) or `0xCC` (skip ROM) prefix, and an **enable** line must be held high before and during a transaction. Cellmate drives:

| Signal | XIAO pad | GPIO | Battery | Notes |
|---|---|---|---|---|
| Data | D1 | 3 | contact 2 | 4.7 kΩ pull-up to 3V3, bit-banged |
| Enable | D2 | 4 | contact 6 | push-pull output, 4.7 kΩ pull-up to 3V3 (keeps it defined during boot) |
| Ground | GND | — | minus terminal | spade in the minus slot |

Contacts are counted from the end of the yellow terminal block nearest the battery's minus terminal. Sources: [rosvall/makita-lxt-protocol](https://github.com/rosvall/makita-lxt-protocol) ("pin 1 is closest to negative", pin 2 data, pin 6 enable) and done.land's LXT interface notes ("2nd from each side", enable next to the missing pin). The upstream schematic draws the same order from the other end.

### Commands (from the official OBI-1 tool)

| Purpose | Prefix | Bytes | Reply |
|---|---|---|---|
| Static info | 0x33 | AA 00 | 8 ROM + 40 |
| Model | 0xCC | DC 0C | 16 (7 ASCII used) |
| Live data | 0xCC | D7 00 00 FF | 29 |
| Test mode | 0x33 | D9 96 A5 | 9 |
| LEDs on / off | 0x33 | DA 31 / DA 34 | 9 |
| Clear errors | 0x33 | DA 04 | 9 |
| F0513 model | bare | CC 99, reset, 31 | 2 |
| F0513 clear | 0xCC | F0 00 | 0 |
| F0513 cells / temp | 0xCC | 31..35 / 52 | 2 each |

### Decoding (raw = bytes after the prefix; official tool indexes raw + 2)

| Field | Raw bytes | Formula |
|---|---|---|
| ROM ID | 0–7 | |
| Manufacturing date | 0, 1, 2 | year (20YY), month, day |
| Battery type | 19 | nibble-swap |
| Capacity | 24 | nibble-swap / 10 Ah |
| Status code | 27 | full byte (meaning undocumented) |
| Locked | 28 | low nibble > 0 |
| Charge count | 34, 35 | (swap(34) << 8 \| swap(35)) & 0x0FFF |
| Pack / cells | live 0–11 | little-endian mV |
| Temperatures | live 14, 16 | little-endian °C × 100 |

obi-esp32 used raw 36/37, 30, 29 and 26 for charge count, lock, status and capacity: two bytes past the official offsets. `firmware/tests/test_decode.cpp` transcribes the official formulas in the official indexing and compares on 20,000 random responses; it also confirms the old offsets disagree.

### Packrat ledger (v2.1)

`ledger.h` keeps the newest good read in flash and `loop()` sends it to the Switchboard ledger (a Google Apps Script web app) over HTTPS, so the page's reply never waits on Google. It only sends when Cellmate is on its home network and the ledger address (`https://script.google.com/…`) and key are saved from the page's Packrat card. Each reading is a put under `<rom hex>-<time>`, so a retry rewrites its own row. When to try and retry is `send_plan.h`, which is plain C++ and PC-tested (30 checks). A newer read replaces one still waiting. The cost is app space: 94% of the default partition, against 84% for v2.0; if a later change outgrows it, the fallback is the Minimal SPIFFS partition scheme.

### Case remix (21 Dec)

The MakerWorld OBI case (2087559) holds the same yellow block in a hood under its floor and a 6.3 mm spade in a 1 mm slot beside it; both were test-fitted on a pack and are kept untouched. It was drawn for an Arduino Nano, so `hardware/make_case.py` changes it for the XIAO: walls 7 mm taller (the spade barrel stands 3 mm above the original rim); a cradle that sets the board 4.9 mm above the floor, clear of the block's side arms (3.0 mm) and the wires under the board, with a backstop and hook behind the board, a lip in front of it, and a strut to the far wall that takes the plug's push; the Nano's USB opening filled and a 10 x 4 mm opening cut at the new socket height with a 0.4 mm recess for the plug body; a lid post on the backstop and a fork over the spade barrel. The script's checks model the XIAO (1.1 mm board, socket 1.8 mm past its edge), the block arms, the under-board wires, the spade barrel and a USB-C plug, and fail the build on any overlap or if pushing, pulling or lifting the board or lifting the spade isn't stopped.



- **Connector: OTOTEC pre-wired battery adapter** (BL1830, 6-pin, 15 cm ribbon), Dec 2026. Its ribbon replaces the blue and yellow wires of the October design, so nothing is soldered at 2.54 mm tails next to battery contacts. The ribbon order is unknown, so the guide finds the contact 2 and 6 wires with a continuity test (step 4.3) and marks them with one and two dots. The four spare wires are cut, staggered and sealed.
- **No bus board.** One module and no shared lines except 3V3, which both pull-ups take straight from the XIAO's pad. Wires go straight to the castellated pads.
- **USB-C backstop.** The XIAO's own USB-C is used through the case's opening, so something must stop the board sliding back when a cable goes in (20 to 40 N). The MakerWorld case was drawn for a Nano; if the XIAO can move, Mark sends the space's three dimensions and gets a cradle with a solid back wall (guide steps 4.1 and 8.1).

- **XIAO ESP32-C3, not a Super Mini.** Mark owns several XIAO C3s; GPIO3/4 are D1/D2 on it, so the pin choice of the original port carries over. The same firmware builds for a Super Mini (pins printed 3 and 4).
- **3.3 V pull-ups, no level shifter.** The upstream ESP32 setup, the obi-esp32 author's working build and done.land's hardware page all use 3.3 V; done.land calls 5 V level shifting unnecessary and risky for 3.3 V parts.
- **Upstream bit timings unchanged.** Only the critical sections are new. Each bit slot (≤ 132 µs) runs with interrupts masked; gaps between slots are left interruptible, which only adds recovery time.
- **One enable cycle per command,** exactly as the official tool drives the upstream firmware (enable high, 400 ms, command, enable low). A single long session would be about a second faster per read, but this sequence is the proven one. A full read is info ×2, model, live ×2: about 2.5 s.
- **Reads are confirmed.** Info must match byte-for-byte across two reads; live data must agree within 20 mV per cell, 60 mV pack, 1.5 °C. Garbled bits can't become a wrong charge count.
- **Presence isn't required.** Like upstream, a read succeeds on data, not on the presence pulse; presence is recorded for diagnostics (T3 uses it to detect swapped wires).
- **History in NVS** (Preferences), 32 fixed slots keyed by ROM ID, oldest replaced when full. Timestamps from NTP when on home Wi-Fi; hotspot reads have no clock.
- **Clear errors guard:** refused without `force` when any cell < 2.5 V, any > 4.25 V, or spread > 100 mV, or when voltages can't be read. After clearing it re-reads and reports the lock state.
- **No JSON library** and no PlatformIO: the sketch opens in the Arduino IDE with nothing to install.
- **Serial:** a byte `0x01` with an empty text buffer starts an OBI bridge packet (upstream format, per-byte 200 ms timeouts); anything else is a text command line.

## Limits and open risks

- Nothing has run on hardware yet (see README Status).
- 14.4 V (4-cell) and 40 V XGT packs are not supported.
- Status code meanings are undocumented; Cellmate shows the byte.
- F0513 packs: diagnostics only, as in the official tool.
- The case (MakerWorld 2087559) couldn't be inspected from the build session; XIAO fit is checked in guide Part 8.
- Hotspot and OTA passwords are fixed in `config.h` (`makita18v`).
