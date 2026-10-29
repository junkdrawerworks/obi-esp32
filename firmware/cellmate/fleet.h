// fleet.h - remembers every battery Cellmate has read, keyed by ROM ID.
// Stored in flash (Preferences / NVS), so it survives power-off and updates.
#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <time.h>
#include "config.h"
#include "battery.h"

namespace fleet {

struct Entry {             // stored as a blob; bump MAGIC if this layout changes
  uint32_t magic;
  uint8_t  romId[8];
  char     model[12];
  char     label[24];      // your own name for the pack, set from the web page
  uint16_t firstCount;     // charge count the first time it was read
  uint16_t lastCount;
  uint8_t  capacityTenths;
  uint8_t  statusCode;
  uint8_t  locked;
  uint8_t  verdict;        // lxt::Verdict, 255 = voltages not read
  uint16_t packmV;
  uint16_t minCellmV;
  uint16_t maxCellmV;
  uint16_t diffmV;
  uint32_t firstSeen;      // Unix time, 0 = clock not set (hotspot mode)
  uint32_t lastSeen;
  uint32_t readCount;
  uint32_t seq;            // order of last read, for "replace the oldest"
};
static const uint32_t MAGIC = 0xCE11A7E1;

static Preferences prefs;
static bool opened = false;

inline void begin() { if (!opened) opened = prefs.begin("fleet", false); }

inline void slotKey(int i, char *k) { snprintf(k, 8, "s%d", i); }

inline bool load(int i, Entry &e) {
  char k[8]; slotKey(i, k);
  if (prefs.getBytesLength(k) != sizeof(Entry)) return false;
  prefs.getBytes(k, &e, sizeof(Entry));
  return e.magic == MAGIC;
}

inline void save(int i, const Entry &e) { char k[8]; slotKey(i, k); prefs.putBytes(k, &e, sizeof(Entry)); }

inline int find(const uint8_t *rom) {
  Entry e;
  for (int i = 0; i < FLEET_SLOTS; i++) if (load(i, e) && memcmp(e.romId, rom, 8) == 0) return i;
  return -1;
}

inline uint32_t nowUnix() {
  time_t t = time(nullptr);
  return t > 1700000000 ? (uint32_t)t : 0;   // before 2023 means the clock isn't set
}

// Record a reading. Returns the slot used.
inline int record(const Reading &r) {
  begin();
  if (!r.ok) return -1;
  uint32_t maxSeq = 0; int oldest = 0; uint32_t oldestSeq = UINT32_MAX; int freeSlot = -1;
  Entry e;
  for (int i = 0; i < FLEET_SLOTS; i++) {
    if (load(i, e)) {
      if (e.seq > maxSeq) maxSeq = e.seq;
      if (e.seq < oldestSeq) { oldestSeq = e.seq; oldest = i; }
    } else if (freeSlot < 0) freeSlot = i;
  }
  int slot = find(r.info.romId);
  bool fresh = slot < 0;
  if (fresh) slot = freeSlot >= 0 ? freeSlot : oldest;
  if (fresh || !load(slot, e)) {
    memset(&e, 0, sizeof e);
    e.magic = MAGIC;
    memcpy(e.romId, r.info.romId, 8);
    e.firstCount = r.info.chargeCount;
    e.firstSeen = nowUnix();
  }
  strncpy(e.model, r.model, sizeof e.model - 1);
  e.lastCount = r.info.chargeCount;
  e.capacityTenths = r.info.capacityTenths;
  e.statusCode = r.info.statusCode;
  e.locked = r.info.locked;
  if (r.liveOk) {
    e.verdict = r.verdict;
    e.packmV = r.live.packmV;
    e.minCellmV = lxt::minCell(r.live);
    e.maxCellmV = lxt::maxCell(r.live);
    e.diffmV = r.live.diffmV;
  } else {
    e.verdict = 255;
  }
  uint32_t now = nowUnix();
  if (now) { e.lastSeen = now; if (!e.firstSeen) e.firstSeen = now; }
  e.readCount++;
  e.seq = maxSeq + 1;
  save(slot, e);
  return slot;
}

inline bool setLabel(const uint8_t *rom, const char *label) {
  begin();
  int i = find(rom); if (i < 0) return false;
  Entry e; load(i, e);
  memset(e.label, 0, sizeof e.label);
  strncpy(e.label, label, sizeof e.label - 1);
  save(i, e);
  return true;
}

inline bool forget(const uint8_t *rom) {
  begin();
  int i = find(rom); if (i < 0) return false;
  char k[8]; slotKey(i, k);
  prefs.remove(k);
  return true;
}

inline bool labelFor(const uint8_t *rom, char *out, size_t n) {
  begin();
  int i = find(rom); if (i < 0) { out[0] = 0; return false; }
  Entry e; load(i, e);
  strncpy(out, e.label, n - 1); out[n - 1] = 0;
  return true;
}

inline int count() {
  begin();
  Entry e; int n = 0;
  for (int i = 0; i < FLEET_SLOTS; i++) if (load(i, e)) n++;
  return n;
}

}  // namespace fleet
