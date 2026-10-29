// battery.h - high-level battery operations built on makita_bus.h.
//
// Every command runs in its own enable cycle (enable high, wait 400 ms,
// command, enable low), exactly as the official OBI-1 tool drives the upstream
// firmware. That is slower than one long session but matches the sequence that
// is proven on real packs.
#pragma once
#include <Arduino.h>
#include "config.h"
#include "makita_bus.h"
#include "lxt_decode.h"

struct Reading {
  bool ok = false;              // battery answered and the info read is trustworthy
  char error[96] = "";
  lxt::Info info{};
  char model[16] = "";
  bool f0513 = false;           // older pack: diagnostics only (no LED test, no clear)
  bool liveOk = false;
  lxt::Live live{};
  lxt::Verdict verdict = lxt::V_OK;
  bool presence = false;        // presence pulse seen on the first reset
  uint32_t tookMs = 0;
};

namespace battery {

// One command in its own enable cycle.
inline bool run33(const uint8_t *cmd, uint8_t cmdLen, uint8_t *rsp, uint8_t rspLen) {
  bus::setEnable(true);
  delay(ENABLE_SETTLE_MS);
  bool ok = bus::cmd33(cmd, cmdLen, rsp, rspLen);
  bus::setEnable(false);
  delay(50);
  return ok;
}

inline bool runCC(const uint8_t *cmd, uint8_t cmdLen, uint8_t *rsp, uint8_t rspLen) {
  bus::setEnable(true);
  delay(ENABLE_SETTLE_MS);
  bool ok = bus::cmdCC(cmd, cmdLen, rsp, rspLen);
  bus::setEnable(false);
  delay(50);
  return ok;
}

inline bool runF0513(uint8_t command, uint8_t &first, uint8_t &second) {
  bus::setEnable(true);
  delay(ENABLE_SETTLE_MS);
  bool ok = bus::f0513Read(command, first, second);
  bus::setEnable(false);
  delay(50);
  return ok;
}

// Two live readings agree when every value is within a small tolerance
// (voltages drift by a few mV between reads).
inline bool liveAgrees(const lxt::Live &a, const lxt::Live &b) {
  auto near = [](int x, int y, int tol) { return abs(x - y) <= tol; };
  if (!near(a.packmV, b.packmV, 60)) return false;
  for (int i = 0; i < 5; i++) if (!near(a.cellmV[i], b.cellmV[i], 20)) return false;
  if (!near(a.tempCellCx100, b.tempCellCx100, 150)) return false;
  return true;
}

inline bool plausibleLive(const lxt::Live &l) {
  for (int i = 0; i < 5; i++) if (l.cellmV[i] > 5000) return false;  // not a Li-ion cell voltage
  return true;
}

inline bool readInfo(Reading &r) {
  uint8_t a[8 + lxt::READ_MSG_LEN], b[8 + lxt::READ_MSG_LEN];
  for (int attempt = 0; attempt < READ_ATTEMPTS; attempt++) {
    bool okA = run33(lxt::CMD_READ_MSG, sizeof lxt::CMD_READ_MSG, a, lxt::READ_MSG_LEN);
    if (attempt == 0) r.presence = bus::lastPresence;
    if (!okA) continue;
    bool okB = run33(lxt::CMD_READ_MSG, sizeof lxt::CMD_READ_MSG, b, lxt::READ_MSG_LEN);
    if (okB && memcmp(a, b, 8 + 32) == 0) {   // ROM ID + the 32 message bytes we use
      lxt::decodeInfo(a, r.info);
      return true;
    }
  }
  return false;
}

inline bool readModel(Reading &r) {
  uint8_t rsp[lxt::MODEL_LEN];
  for (int attempt = 0; attempt < 2; attempt++) {
    if (runCC(lxt::CMD_MODEL, sizeof lxt::CMD_MODEL, rsp, lxt::MODEL_LEN) &&
        lxt::decodeModel(rsp, r.model, sizeof r.model)) {
      r.f0513 = false;
      return true;
    }
  }
  // Older F0513 packs
  uint8_t first, second;
  if (runF0513(0x31, first, second)) {
    lxt::decodeF0513Model(first, second, r.model, sizeof r.model);
    runCC(lxt::CMD_F0513_CLEAR, sizeof lxt::CMD_F0513_CLEAR, nullptr, 0);
    r.f0513 = true;
    return true;
  }
  strcpy(r.model, "unknown");
  return false;
}

inline bool readLiveOnce(Reading &r, lxt::Live &out) {
  if (!r.f0513) {
    uint8_t rsp[lxt::DATA_LEN];
    if (!runCC(lxt::CMD_READ_DATA, sizeof lxt::CMD_READ_DATA, rsp, lxt::DATA_LEN)) return false;
    lxt::decodeLive(rsp, out);
    return plausibleLive(out);
  }
  // F0513: clear twice, then each cell and the temperature (official sequence)
  runCC(lxt::CMD_F0513_CLEAR, sizeof lxt::CMD_F0513_CLEAR, nullptr, 0);
  runCC(lxt::CMD_F0513_CLEAR, sizeof lxt::CMD_F0513_CLEAR, nullptr, 0);
  uint8_t cells[5][2], temp[2];
  for (int i = 0; i < 5; i++) {
    uint8_t c = 0x31 + i;
    if (!runCC(&c, 1, cells[i], 2)) return false;
  }
  uint8_t t = 0x52;
  if (!runCC(&t, 1, temp, 2)) return false;
  lxt::decodeLiveF0513(cells, temp, out);
  return plausibleLive(out);
}

inline bool readLive(Reading &r) {
  lxt::Live a{}, b{};
  for (int attempt = 0; attempt < READ_ATTEMPTS; attempt++) {
    if (!readLiveOnce(r, a)) continue;
    if (readLiveOnce(r, b) && liveAgrees(a, b)) { r.live = b; return true; }
  }
  return false;
}

// Full read: info, model, live data. Fills r.error on failure.
inline void read(Reading &r) {
  uint32_t t0 = millis();
  r = Reading();
  if (!readInfo(r)) {
    if (bus::idleLevel() == 0)
      strcpy(r.error, "Data line is stuck low: check the data wire and its pull-up resistor");
    else
      strcpy(r.error, "No battery answering: check it is seated and the wiring");
    r.tookMs = millis() - t0;
    return;
  }
  r.ok = true;
  readModel(r);
  r.liveOk = readLive(r);
  if (!r.liveOk) strcpy(r.error, "Info read, but voltages did not read cleanly twice in a row");
  else r.verdict = lxt::verdict(r.live);
  r.tookMs = millis() - t0;
}

// LED test and clear-errors: test mode first, then the command, each in its
// own enable cycle (official sequence). Not supported on F0513 packs.
inline bool ledTest(bool on) {
  uint8_t rsp[8 + lxt::SHORT_RSP_LEN];
  bool a = run33(lxt::CMD_TESTMODE, sizeof lxt::CMD_TESTMODE, rsp, lxt::SHORT_RSP_LEN);
  bool b = run33(on ? lxt::CMD_LEDS_ON : lxt::CMD_LEDS_OFF, 2, rsp, lxt::SHORT_RSP_LEN);
  return a && b;
}

inline bool clearErrors() {
  uint8_t rsp[8 + lxt::SHORT_RSP_LEN];
  bool a = run33(lxt::CMD_TESTMODE, sizeof lxt::CMD_TESTMODE, rsp, lxt::SHORT_RSP_LEN);
  bool b = run33(lxt::CMD_RESET_ERR, sizeof lxt::CMD_RESET_ERR, rsp, lxt::SHORT_RSP_LEN);
  return a && b;
}

}  // namespace battery
