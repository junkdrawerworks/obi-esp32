// makita_bus.h - the Makita LXT one-wire link (ESP32-C3).
//
// Bit timings are the ones in the upstream ArduinoOBI firmware's OneWire2
// library (mnh-jansson/open-battery-information), which are proven on real
// packs. Two changes from the obi-esp32 port:
//  * Each bit slot runs inside a critical section, so a Wi-Fi interrupt can't
//    stretch a slot and corrupt a bit. (The port had these commented out.)
//    The gaps between slots may still be interrupted; that only adds recovery
//    time, which the bus tolerates.
//  * Every transaction reports whether the battery answered, and readers can
//    ask for a repeat read to catch a corrupted byte.
//
// Register access uses the same GPIO struct calls as the port's
// OneWire_direct_gpio.h for the ESP32-C3.
#pragma once
#include <Arduino.h>
#include <soc/gpio_struct.h>
#include "config.h"

#if !CONFIG_IDF_TARGET_ESP32C3
#error "Cellmate's bus code is written for the ESP32-C3. Pick an ESP32-C3 board (XIAO_ESP32C3)."
#endif

namespace bus {

static bool lastPresence = false;  // presence pulse seen on the most recent reset

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static const uint32_t DATA_MASK = (1UL << PIN_DATA);

static inline __attribute__((always_inline)) int readPin() { return (GPIO.in.val >> PIN_DATA) & 1; }
static inline __attribute__((always_inline)) void driveLow() { GPIO.out_w1tc.val = DATA_MASK; GPIO.enable_w1ts.val = DATA_MASK; }
static inline __attribute__((always_inline)) void driveHigh() { GPIO.out_w1ts.val = DATA_MASK; GPIO.enable_w1ts.val = DATA_MASK; }
static inline __attribute__((always_inline)) void release() { GPIO.enable_w1tc.val = DATA_MASK; }

inline void begin() {
  pinMode(PIN_DATA, INPUT);     // GPIO function, input enabled; the 4.7k pull-up holds it high
  release();
  GPIO.out_w1tc.val = DATA_MASK;
  pinMode(PIN_ENABLE, OUTPUT);
  digitalWrite(PIN_ENABLE, LOW);
}

inline void setEnable(bool on) { digitalWrite(PIN_ENABLE, on ? HIGH : LOW); }

// Idle level of the data line with the bus released (1 = pulled up).
inline int idleLevel() { release(); delayMicroseconds(20); return readPin(); }

// Reset pulse. Returns true when the battery answers with a presence pulse.
inline bool reset() {
  release();
  uint8_t retries = 125;
  do {                                   // wait up to ~250 us for the line to be high
    if (--retries == 0) return false;
    delayMicroseconds(2);
  } while (!readPin());
  driveLow();
  delayMicroseconds(750);                // a longer low (if preempted) is harmless
  bool present;
  portENTER_CRITICAL(&s_mux);
  release();
  delayMicroseconds(70);
  present = !readPin();
  portEXIT_CRITICAL(&s_mux);
  delayMicroseconds(410);
  return present;
}

inline void writeBit(uint8_t v) {
  portENTER_CRITICAL(&s_mux);
  driveLow();
  if (v & 1) { delayMicroseconds(12);  driveHigh(); delayMicroseconds(120); }
  else       { delayMicroseconds(100); driveHigh(); delayMicroseconds(30); }
  portEXIT_CRITICAL(&s_mux);
}

inline uint8_t readBit() {
  uint8_t r;
  portENTER_CRITICAL(&s_mux);
  driveLow();
  delayMicroseconds(10);
  release();
  delayMicroseconds(10);
  r = readPin();
  delayMicroseconds(53);
  portEXIT_CRITICAL(&s_mux);
  return r;
}

inline void writeByte(uint8_t v) {
  delayMicroseconds(90);
  for (uint8_t m = 0x01; m; m <<= 1) writeBit((v & m) ? 1 : 0);
  release();
}

inline uint8_t readByte() {
  uint8_t r = 0;
  delayMicroseconds(90);
  for (uint8_t m = 0x01; m; m <<= 1) if (readBit()) r |= m;
  return r;
}

// ---- Transactions (same shape as upstream cmd_and_read_33 / _cc) -----------

// 0x33: reset, 0x33, read 8-byte ROM ID, write cmd, read rspLen bytes.
// rsp must hold 8 + rspLen bytes. Returns false when everything came back
// 0xFF (no battery, or it didn't answer). Like upstream, a missing presence
// pulse alone doesn't fail the read; lastPresence records it for diagnostics.
inline bool cmd33(const uint8_t *cmd, uint8_t cmdLen, uint8_t *rsp, uint8_t rspLen) {
  lastPresence = reset();
  delayMicroseconds(400);
  writeByte(0x33);
  for (int i = 0; i < 8; i++) { delayMicroseconds(90); rsp[i] = readByte(); }
  for (int i = 0; i < cmdLen; i++) { delayMicroseconds(90); writeByte(cmd[i]); }
  for (int i = 8; i < rspLen + 8; i++) { delayMicroseconds(90); rsp[i] = readByte(); }
  for (int i = 0; i < rspLen + 8; i++) if (rsp[i] != 0xFF) return true;
  return false;
}

// 0xCC: reset, 0xCC, write cmd, read rspLen bytes.
inline bool cmdCC(const uint8_t *cmd, uint8_t cmdLen, uint8_t *rsp, uint8_t rspLen) {
  lastPresence = reset();
  delayMicroseconds(400);
  writeByte(0xCC);
  for (int i = 0; i < cmdLen; i++) { delayMicroseconds(90); writeByte(cmd[i]); }
  for (int i = 0; i < rspLen; i++) { delayMicroseconds(90); rsp[i] = readByte(); }
  if (rspLen == 0) return lastPresence;
  for (int i = 0; i < rspLen; i++) if (rsp[i] != 0xFF) return true;
  return false;
}

// F0513 (older packs) two-byte reads: CC 99 (test mode), wait, then a bare
// 0x31 or 0x32 command. first/second are the bytes in the order they arrive.
inline bool f0513Read(uint8_t command, uint8_t &first, uint8_t &second) {
  reset();
  delayMicroseconds(400);
  writeByte(0xCC);
  delayMicroseconds(90);
  writeByte(0x99);
  delay(400);
  lastPresence = reset();
  delayMicroseconds(400);
  writeByte(command);
  delayMicroseconds(90);
  first = readByte();
  delayMicroseconds(90);
  second = readByte();
  return !(first == 0xFF && second == 0xFF);
}

}  // namespace bus
