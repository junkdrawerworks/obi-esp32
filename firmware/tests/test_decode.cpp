// PC tests for firmware/cellmate/lxt_decode.h.
// Build and run: firmware/tests/run_tests.sh
//
// The reference functions below are transcribed line by line from the official
// OBI-1 decoder (js/modules/lxt.js), using its own indexing: response[0] is the
// echoed command, response[1] the length, battery bytes start at response[2].
#include "../cellmate/lxt_decode.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static int passed = 0, failed = 0;
#define CHECK(cond, ...) do { if (cond) passed++; else { failed++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// ---- reference, official indexing -------------------------------------------
struct RefInfo { unsigned chargeCount, locked, status, day, month, year, capTenths, type; };
static RefInfo refInfo(const uint8_t *response) {
  RefInfo r;
  unsigned s0 = lxt::nibbleSwap(response[36]), s1 = lxt::nibbleSwap(response[37]);
  r.chargeCount = ((s0 << 8) | s1) & 0x0fff;            // lxt.js: swapped[0] << 8 | swapped[1]
  r.locked = (response[30] & 0x0f) > 0;                 // lockNibble
  r.status = response[29];                              // errorByte
  r.day = response[4]; r.month = response[3]; r.year = response[2];
  r.capTenths = lxt::nibbleSwap(response[26]);          // Capacity
  r.type = lxt::nibbleSwap(response[21]);               // Battery type
  return r;
}
static void refLive(const uint8_t *response, unsigned *pack, unsigned cells[5], unsigned *tCell, unsigned *tFet) {
  *pack = lxt::u16le(response + 2);
  const int offs[5] = {4, 6, 8, 10, 12};
  for (int i = 0; i < 5; i++) cells[i] = lxt::u16le(response + offs[i]);
  *tCell = lxt::u16le(response + 16);
  *tFet = lxt::u16le(response + 18);
}

// The obi-esp32 port's original decoding (msg = raw + 8), kept to show the bug.
static unsigned portChargeCount(const uint8_t *raw) {
  const uint8_t *msg = raw + 8;
  return (((unsigned)lxt::nibbleSwap(msg[29])) | ((unsigned)lxt::nibbleSwap(msg[28]) << 8)) & 0x0FFF;
}

static uint32_t rng = 12345;
static uint8_t rnd() { rng = rng * 1103515245u + 12345u; return (uint8_t)(rng >> 16); }

int main() {
  // 1. Info decoding matches the official decoder on random responses.
  int portDiffers = 0;
  for (int n = 0; n < 20000; n++) {
    uint8_t response[2 + 48];
    response[0] = 0x33; response[1] = 40;
    for (int i = 2; i < 50; i++) response[i] = rnd();
    const uint8_t *raw = response + 2;
    lxt::Info info; lxt::decodeInfo(raw, info);
    RefInfo ref = refInfo(response);
    bool same = info.chargeCount == ref.chargeCount && info.locked == (bool)ref.locked &&
                info.statusCode == ref.status && info.mfgDay == ref.day && info.mfgMonth == ref.month &&
                info.mfgYear == ref.year && info.capacityTenths == ref.capTenths && info.batteryType == ref.type &&
                memcmp(info.romId, raw, 8) == 0 && memcmp(info.msg, raw + 8, 32) == 0;
    if (!same) { CHECK(false, "info mismatch on vector %d", n); break; }
    if (portChargeCount(raw) != ref.chargeCount) portDiffers++;
  }
  CHECK(true, "info decode matches official on 20000 vectors");
  CHECK(portDiffers > 19000, "the old port's offsets disagree with the official decoder (%d of 20000)", portDiffers);

  // 2. A hand-built example: 118 cycles, 5.0 Ah, unlocked, made 2015-06-16.
  {
    uint8_t raw[48]; memset(raw, 0, sizeof raw);
    raw[0] = 15; raw[1] = 6; raw[2] = 16;               // ROM ID: year, month, day
    raw[24] = lxt::nibbleSwap(50);                      // capacity 5.0 Ah
    raw[34] = lxt::nibbleSwap(0x00); raw[35] = lxt::nibbleSwap(118);
    raw[28] = 0x00;                                     // unlocked
    raw[27] = 0x00;
    lxt::Info i; lxt::decodeInfo(raw, i);
    CHECK(i.chargeCount == 118, "charge count %u", i.chargeCount);
    CHECK(i.capacityTenths == 50, "capacity %u", i.capacityTenths);
    CHECK(!i.locked, "locked");
    CHECK(i.mfgYear == 15 && i.mfgMonth == 6 && i.mfgDay == 16, "date");
    raw[28] = 0x01; lxt::decodeInfo(raw, i);
    CHECK(i.locked, "lock nibble 1 should read LOCKED");
    raw[28] = 0x10; lxt::decodeInfo(raw, i);
    CHECK(!i.locked, "only the low nibble of byte 28 is the lock");
  }

  // 3. Live data matches the official decoder.
  for (int n = 0; n < 20000; n++) {
    uint8_t response[2 + 29];
    response[0] = 0xCC; response[1] = 29;
    for (int i = 2; i < 31; i++) response[i] = rnd();
    response[17] &= 0x7F; response[19] &= 0x7F;         // keep temps positive (official reads them unsigned)
    lxt::Live l; lxt::decodeLive(response + 2, l);
    unsigned pack, cells[5], tc, tf; refLive(response, &pack, cells, &tc, &tf);
    bool same = l.packmV == pack && (unsigned)l.tempCellCx100 == tc && (unsigned)l.tempFetCx100 == tf;
    for (int i = 0; i < 5; i++) same = same && l.cellmV[i] == cells[i];
    if (!same) { CHECK(false, "live mismatch on vector %d", n); break; }
  }
  CHECK(true, "live decode matches official on 20000 vectors");

  // 4. Model names.
  {
    char m[16];
    const uint8_t good[16] = {'B','L','1','8','5','0','B',0,0,0,0,0,0,0,0,0};
    CHECK(lxt::decodeModel(good, m, sizeof m) && std::string(m) == "BL1850B", "model %s", m);
    const uint8_t ff[16] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
    CHECK(!lxt::decodeModel(ff, m, sizeof m), "0xFF model must be rejected");
    const uint8_t digits[16] = {'1','2','3','4','5','6','7'};
    CHECK(!lxt::decodeModel(digits, m, sizeof m), "a model needs a letter");
    // F0513: official prints response[2] then response[3]; the firmware stores
    // the first byte read in response[3] and the second in response[2].
    lxt::decodeF0513Model(/*first*/0x30, /*second*/0x18, m, sizeof m);
    CHECK(std::string(m) == "BL1830", "F0513 model %s", m);
    lxt::decodeF0513Model(0x05, 0x14, m, sizeof m);
    CHECK(std::string(m) == "BL145", "F0513 no zero padding, like the official tool: %s", m);
  }

  // 5. Verdicts and the clear guard.
  {
    lxt::Live l{}; uint16_t c[5] = {4100, 4102, 4098, 4101, 4100};
    memcpy(l.cellmV, c, sizeof c); lxt::finishCells(l);
    CHECK(l.diffmV == 4 && lxt::verdict(l) == lxt::V_OK && lxt::clearLooksSafe(l), "balanced pack");
    l.cellmV[2] = 4030; lxt::finishCells(l);
    CHECK(l.diffmV == 72 && lxt::verdict(l) == lxt::V_WATCH && lxt::clearLooksSafe(l), "72 mV is watch, still clearable");
    l.cellmV[2] = 3990; lxt::finishCells(l);
    CHECK(lxt::verdict(l) == lxt::V_BAD && !lxt::clearLooksSafe(l), "112 mV is bad, clear refused");
    uint16_t low[5] = {2400, 2410, 2405, 2400, 2402};
    memcpy(l.cellmV, low, sizeof low); lxt::finishCells(l);
    CHECK(lxt::verdict(l) == lxt::V_BAD && !lxt::clearLooksSafe(l), "deeply discharged pack refused");
    uint8_t cells[5][2] = {{0x04,0x10},{0x05,0x10},{0x04,0x10},{0x04,0x10},{0x04,0x10}}, t[2] = {0x2A, 0x08};
    lxt::decodeLiveF0513(cells, t, l);
    CHECK(l.cellmV[0] == 0x1004 && l.packmV == 0x1004 * 4 + 0x1005 && !l.hasFetTemp && l.tempCellCx100 == 0x082A, "F0513 live");
  }

  // 6. The sample read used in the guide and the demo page decodes to the values they show.
  {
    const uint8_t raw[48] = {0x0F,0x06,0x10,0x0A,0x2B,0x3C,0x4D,0x5E,
      0x52,0x3A,0x00,0x10,0xC3,0x18,0x58,0x00,0x00,0x94,0x94,0x00,0x21,0x01,0x80,0x02,
      0x23,0x43,0xD0,0x00,0x00,0x00,0x00,0x00,0x02,0x02,0x00,0x67,0x00,0x10,0x02,0x73};
    lxt::Info i; lxt::decodeInfo(raw, i);
    CHECK(i.chargeCount == 118 && i.capacityTenths == 50 && !i.locked && i.statusCode == 0 &&
          i.mfgYear == 15 && i.mfgMonth == 6 && i.mfgDay == 16 && i.batteryType == 0, "guide sample bytes");
  }

  // 7. ROM ID text.
  {
    uint8_t rom[8] = {0x15, 0x06, 0x16, 0x0A, 0x2B, 0x3C, 0x4D, 0x5E}; char h[17];
    lxt::romHex(rom, h);
    CHECK(std::string(h) == "1506160A2B3C4D5E", "rom hex %s", h);
  }

  printf("%d checks passed, %d failed\n", passed, failed);
  printf(failed ? "TESTS FAIL\n" : "ALL TESTS PASS\n");
  return failed ? 1 : 0;
}
