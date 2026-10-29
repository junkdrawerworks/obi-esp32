// lxt_decode.h - turns raw Makita LXT battery responses into numbers.
//
// Pure C++ (no Arduino calls) so the PC tests in firmware/tests can check it.
//
// Byte offsets follow the official OBI-1 decoder (js/modules/lxt.js in
// OpenBatteryInformation/openbatteryinformation.github.io) and the original
// Python app (modules/makita_lxt.py, open-battery-information v0.2.3).
// Those tools index a serial response that carries a 2-byte header
// ([cmd][len]) in front of the battery's bytes, so their response[i] is our
// raw[i - 2]. The obi-esp32 port this build started from got that wrong by
// two bytes for charge count, lock, status and capacity.
#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>

namespace lxt {

// ---- Commands (data bytes sent after the 0x33 / 0xCC ROM command) ----------
static const uint8_t CMD_READ_MSG[]   = {0xAA, 0x00};             // 0x33 path, 40 bytes back
static const uint8_t CMD_MODEL[]      = {0xDC, 0x0C};             // 0xCC path, 16 bytes back
static const uint8_t CMD_READ_DATA[]  = {0xD7, 0x00, 0x00, 0xFF}; // 0xCC path, 29 bytes back
static const uint8_t CMD_TESTMODE[]   = {0xD9, 0x96, 0xA5};       // 0x33 path, 9 bytes back
static const uint8_t CMD_LEDS_ON[]    = {0xDA, 0x31};             // 0x33 path, 9 bytes back
static const uint8_t CMD_LEDS_OFF[]   = {0xDA, 0x34};             // 0x33 path, 9 bytes back
static const uint8_t CMD_RESET_ERR[]  = {0xDA, 0x04};             // 0x33 path, 9 bytes back
static const uint8_t CMD_F0513_CLEAR[]= {0xF0, 0x00};             // 0xCC path, nothing back
static const uint8_t READ_MSG_LEN  = 40;  // as the official tool asks
static const uint8_t MODEL_LEN     = 16;
static const uint8_t DATA_LEN      = 29;
static const uint8_t SHORT_RSP_LEN = 9;

inline uint8_t nibbleSwap(uint8_t b) { return (uint8_t)(((b & 0xF0) >> 4) | ((b & 0x0F) << 4)); }
inline uint16_t u16le(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

inline bool allFF(const uint8_t *p, size_t n) {
  for (size_t i = 0; i < n; i++) if (p[i] != 0xFF) return false;
  return true;
}

// ---- Static info: the 0x33 AA 00 read ------------------------------------
// raw[0..7] is the 8-byte ROM ID, raw[8..39] the 32-byte battery message.
struct Info {
  uint8_t  romId[8];
  uint8_t  msg[32];
  uint16_t chargeCount;   // 12 bits
  bool     locked;
  uint8_t  statusCode;    // full byte, shown as hex; meaning not documented
  uint8_t  mfgYear, mfgMonth, mfgDay;  // year is 2-digit (20YY)
  uint8_t  capacityTenths;             // 50 = 5.0 Ah
  uint8_t  batteryType;
};

inline void decodeInfo(const uint8_t *raw, Info &o) {
  memcpy(o.romId, raw, 8);
  memcpy(o.msg, raw + 8, 32);
  // official: nibbleSwap(response[36]) << 8 | nibbleSwap(response[37]), & 0x0FFF
  o.chargeCount = (uint16_t)(((nibbleSwap(raw[34]) << 8) | nibbleSwap(raw[35])) & 0x0FFF);
  o.locked      = (raw[28] & 0x0F) > 0;      // official response[30]
  o.statusCode  = raw[27];                   // official response[29]
  o.mfgYear     = raw[0];                    // official response[2]
  o.mfgMonth    = raw[1];                    // official response[3]
  o.mfgDay      = raw[2];                    // official response[4]
  o.capacityTenths = nibbleSwap(raw[24]);    // official response[26]
  o.batteryType = nibbleSwap(raw[19]);       // official response[21]
}

// ---- Model: 0xCC DC 0C ------------------------------------------------------
// Returns true when the 7 characters look like a model name (printable ASCII,
// at least one letter). Newer packs answer "BL1850B" and similar.
inline bool decodeModel(const uint8_t *raw, char *out, size_t outLen) {
  if (outLen < 8) return false;
  bool letter = false;
  for (int i = 0; i < 7; i++) {
    uint8_t c = raw[i];
    if (c < 0x20 || c > 0x7E) return false;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) letter = true;
  }
  if (!letter) return false;
  memcpy(out, raw, 7);
  out[7] = 0;
  // trim trailing spaces
  for (int i = 6; i >= 0 && out[i] == ' '; i--) out[i] = 0;
  return true;
}

// Older F0513-chip packs: the 0x31 command returns two bytes. The official tool
// prints "BL" + hex(second byte) + hex(first byte), each without zero padding.
inline void decodeF0513Model(uint8_t firstByte, uint8_t secondByte, char *out, size_t outLen) {
  snprintf(out, outLen, "BL%X%X", secondByte, firstByte);
}

// ---- Live data: 0xCC D7 00 00 FF -------------------------------------------
struct Live {
  uint16_t packmV;
  uint16_t cellmV[5];
  uint16_t diffmV;        // max - min across the five cells
  int16_t  tempCellCx100; // °C x 100
  int16_t  tempFetCx100;  // °C x 100, INT16_MIN when the pack has no second sensor
  bool     hasFetTemp;
};

inline void finishCells(Live &o) {
  uint16_t mn = 0xFFFF, mx = 0;
  for (int i = 0; i < 5; i++) {
    if (o.cellmV[i] < mn) mn = o.cellmV[i];
    if (o.cellmV[i] > mx) mx = o.cellmV[i];
  }
  o.diffmV = (uint16_t)(mx - mn);
}

inline void decodeLive(const uint8_t *raw, Live &o) {
  o.packmV = u16le(raw + 0);
  for (int i = 0; i < 5; i++) o.cellmV[i] = u16le(raw + 2 + 2 * i);
  o.tempCellCx100 = (int16_t)u16le(raw + 14);  // official response[16]
  o.tempFetCx100  = (int16_t)u16le(raw + 16);  // official response[18]
  o.hasFetTemp = true;
  finishCells(o);
}

// F0513 packs: five 2-byte cell reads (0xCC 31..35) and one temperature (0xCC 52).
inline void decodeLiveF0513(const uint8_t cells[5][2], const uint8_t temp[2], Live &o) {
  uint32_t sum = 0;
  for (int i = 0; i < 5; i++) { o.cellmV[i] = u16le(cells[i]); sum += o.cellmV[i]; }
  o.packmV = (uint16_t)(sum > 0xFFFF ? 0xFFFF : sum);
  o.tempCellCx100 = (int16_t)u16le(temp);
  o.tempFetCx100 = INT16_MIN;
  o.hasFetTemp = false;
  finishCells(o);
}

// ---- Health verdict -----------------------------------------------------------
// Imbalance (spread between cells) is the useful health signal; the absolute
// voltage mostly tells you the state of charge.
enum Verdict : uint8_t { V_OK = 0, V_WATCH = 1, V_BAD = 2 };
static const uint16_t DIFF_WATCH_MV = 50;
static const uint16_t DIFF_BAD_MV   = 100;
static const uint16_t CELL_LOW_MV   = 2500;  // below this a cell is deeply discharged
static const uint16_t CELL_HIGH_MV  = 4250;  // above this something is wrong

inline uint16_t minCell(const Live &l) { uint16_t m = 0xFFFF; for (int i = 0; i < 5; i++) if (l.cellmV[i] < m) m = l.cellmV[i]; return m; }
inline uint16_t maxCell(const Live &l) { uint16_t m = 0; for (int i = 0; i < 5; i++) if (l.cellmV[i] > m) m = l.cellmV[i]; return m; }

inline Verdict verdict(const Live &l) {
  if (minCell(l) < CELL_LOW_MV || maxCell(l) > CELL_HIGH_MV) return V_BAD;
  if (l.diffmV > DIFF_BAD_MV) return V_BAD;
  if (l.diffmV > DIFF_WATCH_MV) return V_WATCH;
  return V_OK;
}

inline const char *verdictName(Verdict v) {
  return v == V_OK ? "ok" : (v == V_WATCH ? "watch" : "bad");
}

// Clearing a lock is refused (without force) when the cells say the lock may
// be real: a deeply discharged cell or a large imbalance.
inline bool clearLooksSafe(const Live &l) {
  return minCell(l) >= CELL_LOW_MV && maxCell(l) <= CELL_HIGH_MV && l.diffmV <= DIFF_BAD_MV;
}

inline void romHex(const uint8_t *rom, char *out /* >= 17 */) {
  static const char *h = "0123456789ABCDEF";
  for (int i = 0; i < 8; i++) { out[2 * i] = h[rom[i] >> 4]; out[2 * i + 1] = h[rom[i] & 15]; }
  out[16] = 0;
}

}  // namespace lxt
